// Core Audio's output unit: the default output on macOS, RemoteIO on iOS and
// tvOS (through the shared audio session, session.mm). Its thread asks for each
// buffer as the device needs it, and the engine mixes it there and then, at the
// device's own rate: nothing is queued ahead.
//
// The system may give the unit another device, or the device another rate, at
// any time (headphones, AirPods, a call). Then the unit is set up again for
// what's there, on a queue of its own so neither the game nor the device's
// thread waits; the engine mixes on, silently, meanwhile. A Mac without any
// output gets one as soon as there is a default device.
//
// For 5.1 the unit gets as many channels as the device has, in the device's own
// order, and each speaker's sound is copied to its channel (speakers.h).

#include "output.h"

#include <AudioToolbox/AudioToolbox.h>
#include <TargetConditionals.h>
#include <dispatch/dispatch.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine.h"
#include "frontline/platform.h"
#if TARGET_OS_OSX
#include <CoreAudio/CoreAudio.h>
#else
#include "session.h"
#endif

namespace {

constexpr UInt32 kMostFrames = 4096;

bool g_enabled = true;
bool g_opened;  // the engine runs (game threads only)
std::atomic<bool> g_surround;  // the game's setting
bool g_silent;  // FRONTLINE_AUDIO=silent: everything runs, but nothing is heard (checks)

// On the queue only.
AudioComponentInstance g_unit;
frontline::sound::Output g_open;

dispatch_queue_t Queue() {
    static dispatch_queue_t queue =
        dispatch_queue_create("frontline sound output", dispatch_queue_attr_make_with_qos_class(
                                                            DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    return queue;
}

OSStatus Render(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 frames,
                AudioBufferList* buffers) {
    using namespace frontline::sound;
    float* channels[kMostChannels];
    const int numChannels = (int)buffers->mNumberBuffers;
    for (int c = 0; c < numChannels; c++) {
        channels[c] = static_cast<float*>(buffers->mBuffers[c].mData);
    }
    if (!g_open.surround) {
        frontline::sound::Render(channels, (int)frames);
    } else {
        static float speakers[NATIVE_SPEAKERS][kMostFrames];
        float* p[NATIVE_SPEAKERS];
        for (int i = 0; i < NATIVE_SPEAKERS; i++) {
            p[i] = speakers[i];
        }
        frontline::sound::Render(p, (int)frames);
        for (int c = 0; c < numChannels; c++) {
            if (g_open.speaker[c] >= 0) {
                std::memcpy(channels[c], speakers[g_open.speaker[c]], frames * sizeof(float));
            } else {
                std::memset(channels[c], 0, frames * sizeof(float));
            }
        }
    }
    if (g_silent) {
        for (int c = 0; c < numChannels; c++) {
            std::memset(channels[c], 0, frames * sizeof(float));
        }
    }
    return noErr;
}

void Close() {
    if (g_unit != nullptr) {
        AudioOutputUnitStop(g_unit);
        AudioUnitUninitialize(g_unit);
        AudioComponentInstanceDispose(g_unit);
        g_unit = nullptr;
    }
}

bool Failed(const char* what, OSStatus status) {
    if (status == noErr) {
        return false;
    }
    std::fprintf(stderr, "frontline: sound output: %s failed (%d); no sound until the output changes\n", what,
                 (int)status);
    Close();
    return true;
}

// What each of the device's channels is, as far as the system knows. Returns
// how many there are, 0 if it doesn't say.
int DeviceLabels(uint32_t* labels) {
#if TARGET_OS_OSX
    AudioDeviceID device = kAudioObjectUnknown;
    UInt32 size = sizeof(device);
    if (AudioUnitGetProperty(g_unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &device,
                             &size) != noErr) {
        return 0;
    }
    static const AudioObjectPropertyAddress kLayout = {kAudioDevicePropertyPreferredChannelLayout,
                                                       kAudioObjectPropertyScopeOutput,
                                                       kAudioObjectPropertyElementMain};
    alignas(AudioChannelLayout) char given[4096], full[4096];
    size = sizeof(given);
    if (AudioObjectGetPropertyData(device, &kLayout, 0, nullptr, &size, given) != noErr) {
        return 0;
    }
    const AudioChannelLayout* layout = reinterpret_cast<AudioChannelLayout*>(given);
    if (layout->mChannelLayoutTag != kAudioChannelLayoutTag_UseChannelDescriptions) {
        // By a tag or a bitmap: spelled out.
        const bool bitmap = layout->mChannelLayoutTag == kAudioChannelLayoutTag_UseChannelBitmap;
        const void* which = bitmap ? (const void*)&layout->mChannelBitmap : (const void*)&layout->mChannelLayoutTag;
        size = sizeof(full);
        if (AudioFormatGetProperty(bitmap ? kAudioFormatProperty_ChannelLayoutForBitmap
                                          : kAudioFormatProperty_ChannelLayoutForTag,
                                   sizeof(UInt32), which, &size, full) != noErr) {
            return 0;
        }
        layout = reinterpret_cast<AudioChannelLayout*>(full);
    }
    int n = 0;
    for (; n < (int)layout->mNumberChannelDescriptions && n < frontline::sound::kMostChannels; n++) {
        labels[n] = layout->mChannelDescriptions[n].mChannelLabel;
    }
    return n;
#else
    return frontline::sound::SessionLabels(labels, frontline::sound::kMostChannels, g_surround.load());
#endif
}

// The output for the device as it is now.
frontline::sound::Output Wanted() {
    AudioStreamBasicDescription device = {};
    UInt32 size = sizeof(device);
    uint32_t labels[frontline::sound::kMostChannels] = {};
    int labelled = DeviceLabels(labels);
    if (AudioUnitGetProperty(g_unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &device, &size) !=
            noErr ||
        device.mSampleRate < 8000.0) {
        return {};
    }
    if (labelled != (int)device.mChannelsPerFrame) {
        labelled = 0;
    }
    const double rate = device.mSampleRate < 192000.0 ? device.mSampleRate : 192000.0;  // (Core Audio converts beyond)
    return frontline::sound::PlanOutput(rate, labels, labelled, g_surround.load());
}

void Reopen(void*);

void DeviceChanged(void*, AudioUnit, AudioUnitPropertyID, AudioUnitScope scope, AudioUnitElement) {
    if (scope == kAudioUnitScope_Output) {
        dispatch_async_f(Queue(), nullptr, Reopen);
    }
}

void Open() {
    AudioComponentDescription desc = {};
    desc.componentType = kAudioUnitType_Output;
#if TARGET_OS_OSX
    desc.componentSubType = kAudioUnitSubType_DefaultOutput;
#else
    desc.componentSubType = kAudioUnitSubType_RemoteIO;
#endif
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;
    AudioComponent component = AudioComponentFindNext(nullptr, &desc);
    if (Failed("opening the default output", component != nullptr ? AudioComponentInstanceNew(component, &g_unit) : -1)) {
        return;
    }
    g_open = Wanted();
    frontline::sound::SetOutput(g_open);
    AudioStreamBasicDescription format = {};
    format.mSampleRate = g_open.rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
    format.mChannelsPerFrame = (UInt32)g_open.channels;
    format.mBitsPerChannel = 32;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = 4;
    format.mBytesPerPacket = 4;
    AURenderCallbackStruct callback = {Render, nullptr};
    if (Failed("setting the stream format", AudioUnitSetProperty(g_unit, kAudioUnitProperty_StreamFormat,
                                                                 kAudioUnitScope_Input, 0, &format, sizeof(format))) ||
        Failed("setting the longest buffer",
               AudioUnitSetProperty(g_unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0,
                                    &kMostFrames, sizeof(kMostFrames))) ||
        Failed("setting the render callback",
               AudioUnitSetProperty(g_unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback,
                                    sizeof(callback))) ||
        Failed("initializing", AudioUnitInitialize(g_unit))) {
        return;
    }
    AudioUnitAddPropertyListener(g_unit, kAudioUnitProperty_StreamFormat, DeviceChanged, nullptr);
    if (Failed("starting", AudioOutputUnitStart(g_unit))) {
        return;
    }
    if (std::getenv("FRONTLINE_AUDIO_LOG") != nullptr) {
        std::fprintf(stderr, "[audio] output open at %.0f Hz, %s\n", g_open.rate,
                     !g_open.surround ? "stereo" : g_open.center ? "5.1" : "surround without a center");
    }
}

// The device, its rate or the setting changed (each change is told several times over).
void Reopen(void*) {
    if (g_unit != nullptr && Wanted() == g_open) {
        return;
    }
    Close();
    Open();
}

#if TARGET_OS_OSX
// Only matters while there's no unit: an open one moves to the new default itself.
OSStatus DefaultChanged(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void*) {
    dispatch_async_f(Queue(), nullptr, Reopen);
    return noErr;
}
#else
// The audio session's events, from its notifications' threads.
void SessionStop() {
    dispatch_async_f(Queue(), nullptr, [](void*) {
        if (g_unit != nullptr) {
            AudioOutputUnitStop(g_unit);
        }
    });
}

void SessionRestart() {
    dispatch_async_f(Queue(), nullptr, [](void*) {
        Close();
        Open();
    });
}
#endif

}  // namespace

void frontline::SetAudioOutput(bool enabled) { g_enabled = enabled; }

bool frontline::sound::OutputWanted() { return g_enabled && std::getenv("FRONTLINE_NO_AUDIO") == nullptr; }

void frontline::sound::OpenOutput() {
    g_opened = true;
    const char* audio = std::getenv("FRONTLINE_AUDIO");
    g_silent = audio != nullptr && std::strcmp(audio, "silent") == 0;
#if TARGET_OS_OSX
    static const AudioObjectPropertyAddress kDefault = {kAudioHardwarePropertyDefaultOutputDevice,
                                                        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &kDefault, DefaultChanged, nullptr);
#else
    if (!BeginSession({SessionStop, SessionRestart, SessionRestart})) {
        std::fprintf(stderr, "frontline: sound output: no audio session; continuing without sound\n");
        return;
    }
#endif
    dispatch_async_f(Queue(), nullptr, [](void*) { Open(); });
}

// (-1: as asked before, now that the engine runs.) 1999 mode is always in stereo.
extern "C" void NativeSoundSurround(int on) {
    if (on > 0 && frontline::Mode1999()) {
        on = 0;
    }
    if (on >= 0 && g_surround.exchange(on != 0) == (on != 0)) {
        return;
    }
    if (frontline::sound::OutputWanted()) {
        if (g_opened) {
            dispatch_async_f(Queue(), nullptr, Reopen);
        }
    } else if (g_opened || on < 0) {
        // Headless: FRONTLINE_SPEAKERS says what the output would have.
        g_opened = true;
        const char* speakers = std::getenv("FRONTLINE_SPEAKERS");
        static const uint32_t kLabels[NATIVE_SPEAKERS] = {
            kAudioChannelLabel_Left,      kAudioChannelLabel_Right,        kAudioChannelLabel_Center,
            kAudioChannelLabel_LFEScreen, kAudioChannelLabel_LeftSurround, kAudioChannelLabel_RightSurround};
        const int n = speakers != nullptr && std::atoi(speakers) == NATIVE_SPEAKERS ? NATIVE_SPEAKERS : 0;
        frontline::sound::SetOutput(frontline::sound::PlanOutput(48000.0, kLabels, n, g_surround.load()));
    }
}
