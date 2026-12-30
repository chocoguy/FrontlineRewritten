#include "mixer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace frontline::sound {

namespace {

constexpr int kPauseRamp = 160;  // 5 ms

int64_t Nanoseconds() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

Mixer::Mixer(double rate, Resampling resampling) : m_rate(rate), m_resampling(resampling) {
    BuildResampler();
    BuildCrunch();
    m_reverb.SetRate(rate);
    Reset();
}

void Mixer::Reset() {
    for (int i = 0; i < kVoices; i++) {
        m_voices[i] = {};
        m_serial[i] = 0;
        m_state[i].store(kEndedBit, std::memory_order_relaxed);
        m_ringWritten[i].store(0, std::memory_order_relaxed);
        m_ringRead[i].store(0, std::memory_order_relaxed);
    }
    m_read.store(0, std::memory_order_relaxed);
    m_written.store(0, std::memory_order_release);
    m_lost = 0;
    m_waits = {};
    m_reverb.Reset();
}

// The game's side ---------------------------------------------------------------

void Mixer::Push(const Command& command) {
    const uint32_t written = m_written.load(std::memory_order_relaxed);
    if (written - m_read.load(std::memory_order_acquire) == kQueue) {
        m_lost++;
        return;
    }
    m_queue[written % kQueue] = command;
    m_written.store(written + 1, std::memory_order_release);
}

void Mixer::Start(int voice, const NativeSound& sound) {
    Command c = {};
    c.kind = Command::kStart;
    c.voice = (uint8_t)voice;
    c.serial = ++m_serial[voice];
    c.ringRead = m_ringWritten[voice].load(std::memory_order_relaxed);
    c.sound = sound;
    c.asked = Nanoseconds();
    Push(c);
}

void Mixer::Stop(int voice, int ramp) {
    Command c = {};
    c.kind = Command::kStop;
    c.voice = (uint8_t)voice;
    c.ramp = ramp;
    Push(c);
}

void Mixer::Volume(int voice, float volume, int ramp) {
    Command c = {};
    c.kind = Command::kVolume;
    c.voice = (uint8_t)voice;
    c.ramp = ramp;
    c.volume = volume;
    Push(c);
}

void Mixer::Pan(int voice, const float* pan, int ramp) {
    Command c = {};
    c.kind = Command::kPan;
    c.voice = (uint8_t)voice;
    c.ramp = ramp;
    std::memcpy(c.pan, pan, sizeof(c.pan));
    Push(c);
}

void Mixer::Rate(int voice, double rate) {
    Command c = {};
    c.kind = Command::kRate;
    c.voice = (uint8_t)voice;
    c.rate = rate;
    Push(c);
}

void Mixer::Tone(int voice, float cutoff, int ramp) {
    Command c = {};
    c.kind = Command::kTone;
    c.voice = (uint8_t)voice;
    c.ramp = ramp;
    c.cutoff = cutoff;
    Push(c);
}

void Mixer::Send(int voice, float send, int ramp) {
    Command c = {};
    c.kind = Command::kSend;
    c.voice = (uint8_t)voice;
    c.ramp = ramp;
    c.send = send;
    Push(c);
}

void Mixer::Room(const NativeRoom& room) {
    Command c = {};
    c.kind = Command::kRoom;
    c.room = room;
    Push(c);
}

// The ring still holds what an earlier sound of the voice left until its Start
// is carried out, so there may be less room than there will be.
int Mixer::Space(int voice) const {
    return (int)(kRing - (m_ringWritten[voice].load(std::memory_order_relaxed) -
                          m_ringRead[voice].load(std::memory_order_acquire)));
}

int Mixer::Feed(int voice, const float* samples, int count) {
    count = std::min(count, Space(voice));
    const uint32_t written = m_ringWritten[voice].load(std::memory_order_relaxed);
    for (int i = 0; i < count; i++) {  // (not memcpy, which hides it from the Thread Sanitizer)
        m_ring[voice][(written + i) % kRing] = samples[i];
    }
    m_ringWritten[voice].store(written + count, std::memory_order_release);
    return count;
}

bool Mixer::Ended(int voice) const {
    const uint64_t state = m_state[voice].load(std::memory_order_acquire);
    return (uint32_t)(state >> 32) == m_serial[voice] && (state & kEndedBit) != 0;
}

int Mixer::Position(int voice) const {
    const uint64_t state = m_state[voice].load(std::memory_order_acquire);
    return (uint32_t)(state >> 32) == m_serial[voice] ? (int)(state & (kEndedBit - 1)) : 0;
}

// The mixing side ---------------------------------------------------------------

// The first frame after Set has moved one step; the last has arrived.
void Mixer::Ramp::Set(float to, int frames) {
    target = to;
    left = frames;
    if (frames <= 0) {
        now = to;
        left = 0;
        step = 0.0f;
    } else {
        step = (to - now) / (float)frames;
    }
}

void Mixer::Ramp::Skip(int frames) {
    if (left > frames) {
        left -= frames;
        now += step * (float)frames;
    } else {
        now = target;
        left = 0;
    }
}

void Mixer::ToneFilter::Tune(double rate) {
    const double cutoff = std::min(NATIVE_SOUND_OPEN * std::exp2(-(double)down.now), rate * 0.45);
    const double g = std::tan(M_PI * cutoff / rate), k = M_SQRT2;
    a1 = (float)(1.0 / (1.0 + g * (g + k)));
    a2 = (float)(g * a1);
    a3 = (float)(g * a2);
}

// The cutoff moves once a block, `frames` long.
void Mixer::ToneFilter::Process(float* x, int frames, double rate, bool moved) {
    if (!on) {
        // As if it had been hearing the first sample all along.
        on = true;
        s1 = 0.0f;
        s2 = x[0];
        moved = true;
    }
    if (down.left > 0) {
        down.Skip(frames);
        moved = true;
    }
    if (moved) {
        Tune(rate);
    }
    for (int i = 0; i < frames; i++) {
        const float v3 = x[i] - s2;
        const float v1 = a1 * s1 + a2 * v3;
        const float v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        x[i] = v2;
    }
    if (down.left == 0 && down.now <= 0.0f) {
        on = false;  // all the way open again
    }
}

int Mixer::Frames(int ramp) const { return (int)std::lround(ramp * m_rate / kRampRate); }

uint64_t Mixer::Step(const Voice& v) const {
    const double to = Low(v) > 0.0 ? Low(v) : m_rate;
    return (uint64_t)(std::clamp(v.rate / to, 0.0, (double)kMaxStep) * 0x1p32);
}

void Mixer::Do(const Command& c) {
    Voice& v = m_voices[c.voice];
    switch (c.kind) {
    case Command::kStart: {
        const NativeSound& s = c.sound;
        v.format = s.format;
        v.serial = c.serial;
        v.samples = s.samples;
        v.loopStart = s.loopStart;
        v.loopEnd = s.format == NATIVE_SOUND_ADPCM && s.loopStart >= 0 && s.loopStart <= s.loopEnd ? s.loopEnd : -1;
        v.position = std::min(s.start, 0);
        v.lead = -v.position;
        v.phase = 0;
        v.rate = s.rate;
        v.step = Step(v);
        v.crunch.Reset();
        v.last = 0.0f;
        std::memset(v.buffer, 0, sizeof(float) * kBefore);
        v.have = kBefore;
        v.volume.Set(0.0f, 0);
        v.send.Set(0.0f, 0);
        v.moving.Set(s.rate > 0.0 ? 1.0f : 0.0f, 0);
        for (Ramp& r : v.pan) {
            r.Set(0.0f, 0);
        }
        v.tone = {};
        v.retune = false;
        if (s.format == NATIVE_SOUND_ADPCM) {
            v.adpcm.Start(s);
        } else if (s.format == NATIVE_SOUND_XA) {
            v.xa.Start(s);
        } else {
            v.position = 0;
            v.silent = v.have;
            m_ringRead[c.voice].store(c.ringRead, std::memory_order_release);
        }
        v.on = true;
        Publish(v, c.voice, false);
        const double waited = (double)(Nanoseconds() - c.asked) * 1e-6;
        m_waits.count++;
        m_waits.sum += waited;
        m_waits.most = std::max(m_waits.most, waited);
        break;
    }
    case Command::kStop:
        if (v.on) {
            const int fade = Frames(c.ramp);
            // On top of what an earlier stop still leaves.
            const float left = v.tailLeft > 0 ? (float)v.tailLeft / (float)v.tailLength : 0.0f;
            for (int s = 0; s < kSpeakers; s++) {
                v.tail[s] = v.tail[s] * left + v.last * v.volume.now * v.pan[s].now;
            }
            v.tailSend = v.tailSend * left + v.last * v.volume.now * v.send.now;
            v.tailLeft = v.tailLength = fade;
            v.on = false;
            Publish(v, c.voice, true);
        }
        break;
    case Command::kVolume:
        v.volume.Set(c.volume, Frames(c.ramp));
        break;
    case Command::kPan:
        for (int s = 0; s < kSpeakers; s++) {
            v.pan[s].Set(c.pan[s], Frames(c.ramp));
        }
        break;
    case Command::kRate:
        if ((c.rate > 0.0) != (v.rate > 0.0)) {
            v.moving.Set(c.rate > 0.0 ? 1.0f : 0.0f, Frames(kPauseRamp));
        }
        v.rate = c.rate;
        v.step = Step(v);
        break;
    case Command::kTone: {
        const float cutoff = std::clamp(c.cutoff, 20.0f, NATIVE_SOUND_OPEN);
        v.tone.down.Set(std::log2(NATIVE_SOUND_OPEN / cutoff), Frames(c.ramp));
        v.retune = true;
        break;
    }
    case Command::kSend:
        v.send.Set(c.send, Frames(c.ramp));
        break;
    case Command::kRoom:
        m_reverb.Set(c.room);
        break;
    }
}

void Mixer::SetRate(double rate) {
    m_rate = rate;
    m_reverb.SetRate(rate);
    for (Voice& v : m_voices) {
        v.step = Step(v);
        v.retune = true;
    }
}

void Mixer::SetCrunch(double sounds, double streams) {
    m_crunchSounds = sounds;
    m_crunchStreams = streams;
    for (Voice& v : m_voices) {
        v.step = Step(v);
        v.crunch.Reset();
    }
}

int Mixer::Playing() const {
    int n = 0;
    for (const Voice& v : m_voices) {
        n += v.on;
    }
    return n;
}

Mixer::Waits Mixer::TakeWaits() {
    const Waits waits = m_waits;
    m_waits = {};
    return waits;
}

void Mixer::Commands() {
    uint32_t read = m_read.load(std::memory_order_relaxed);
    const uint32_t written = m_written.load(std::memory_order_acquire);
    for (; read != written; read++) {
        Do(m_queue[read % kQueue]);
    }
    m_read.store(read, std::memory_order_release);
}

void Mixer::Publish(Voice& v, int index, bool ended) {
    const uint32_t position =
        v.format == NATIVE_SOUND_STREAM ? (uint32_t)v.position & (uint32_t)(kEndedBit - 1) : (uint32_t)std::max(v.position, 0);
    m_state[index].store((uint64_t)v.serial << 32 | (ended ? kEndedBit : 0) | position, std::memory_order_release);
}

// Decodes until the buffer has `need` samples; silence after a sound's end, or
// where a stream has nothing.
void Mixer::Fill(Voice& v, int index, int need) {
    if (v.have < need && v.lead > 0) {
        const int n = std::min(v.lead, need - v.have);
        std::memset(v.buffer + v.have, 0, n * sizeof(float));
        v.lead -= n;
        v.have += n;
    }
    int want = need - v.have;
    if (want <= 0) {
        return;
    }
    float* out = v.buffer + v.have;
    int got = 0;
    if (v.format == NATIVE_SOUND_ADPCM) {
        got = v.adpcm.Read(out, want);
    } else if (v.format == NATIVE_SOUND_XA) {
        got = v.xa.Read(out, want);
    } else {
        const uint32_t read = m_ringRead[index].load(std::memory_order_relaxed);
        got = (int)std::min<uint32_t>(want, m_ringWritten[index].load(std::memory_order_acquire) - read);
        for (int i = 0; i < got; i++) {
            out[i] = m_ring[index][(read + i) % kRing];
        }
        m_ringRead[index].store(read + got, std::memory_order_release);
        v.position += got;
    }
    std::memset(out + got, 0, (want - got) * sizeof(float));
    v.silent = got > 0 ? want - got : v.silent + want;
    v.have = need;
}

// The sound's next `count` samples at its step, and its position with them.
void Mixer::Read(Voice& v, int index, float* out, int count) {
    const uint64_t end = v.phase + v.step * (uint64_t)count;
    const int lastRead = (int)((v.phase + v.step * (uint64_t)(count - 1)) >> 32);
    const int moved = (int)(end >> 32);
    // (Linear reads no further than it must: with both mixers running, a packet
    // comes only when the old one needs it.)
    const int after = m_resampling == Resampling::kLinear ? 1 : kAfter;
    Fill(v, index, kBefore + std::max(lastRead + after + 1, moved));
    Resample(m_resampling, v.buffer + kBefore, v.phase, v.step, out, count);
    v.phase = end & 0xFFFFFFFFu;
    v.have -= moved;
    std::memmove(v.buffer, v.buffer + moved, v.have * sizeof(float));
    if (v.format != NATIVE_SOUND_STREAM) {
        v.position += moved;
        if (v.loopEnd >= 0 && v.position > v.loopEnd) {
            v.position = v.loopStart + (v.position - v.loopStart) % (v.loopEnd + 1 - v.loopStart);
        }
    }
}

// The same by way of crunch.h. It reads the sound a block ahead, 2.5 ms at most.
void Mixer::Crunched(Voice& v, int index, float* out, int frames) {
    const uint64_t step = (uint64_t)(Low(v) / m_rate * 0x1p32);
    for (int at = 0; at < frames;) {
        const int n = v.crunch.Ready(step, frames - at);
        if (n > 0) {
            v.crunch.Take(step, out + at, n);
            at += n;
        } else {
            float low[kCrunchBlock];
            Read(v, index, low, kCrunchBlock);
            v.crunch.Put(low);
        }
    }
}

void Mixer::Mix(Voice& v, int index, float* const* speakers, int offset, int frames) {
    if (v.step == 0 && v.moving.left == 0 && v.moving.now == 0.0f) {  // paused
        v.last = 0.0f;
        v.tone.down.Skip(frames);
        v.volume.Skip(frames);
        v.send.Skip(frames);
        for (Ramp& r : v.pan) {
            r.Skip(frames);
        }
        return;
    }
    const bool crunched = Low(v) > 0.0;
    // A stream with nothing left to hear waits, and begins with its next sample
    // rather than after the silence read ahead.
    if (v.format == NATIVE_SOUND_STREAM && v.silent >= v.have && (!crunched || v.crunch.Silent()) &&
        m_ringWritten[index].load(std::memory_order_acquire) == m_ringRead[index].load(std::memory_order_relaxed)) {
        v.have = v.silent = kBefore;
        std::memset(v.buffer, 0, sizeof(float) * kBefore);
        v.phase = 0;
        v.crunch.Reset();
        v.last = 0.0f;
        v.tone.on = false;
        v.tone.down.Skip(frames);
        v.volume.Skip(frames);
        v.send.Skip(frames);
        for (Ramp& r : v.pan) {
            r.Skip(frames);
        }
        return;
    }
    float mono[kBlock];
    if (crunched) {
        Crunched(v, index, mono, frames);
    } else {
        Read(v, index, mono, frames);
    }
    if (v.tone.on || v.tone.down.left > 0 || v.tone.down.now > 0.0f) {
        v.tone.Process(mono, frames, m_rate, v.retune);
        v.retune = false;
    }
    if (v.moving.left > 0) {
        for (int i = 0; i < frames; i++) {
            v.moving.Skip(1);
            mono[i] *= v.moving.now;
        }
    }
    v.last = mono[frames - 1];

    if (v.volume.left > 0) {
        for (int i = 0; i < frames; i++) {
            v.volume.Skip(1);
            mono[i] *= v.volume.now;
        }
    } else {
        for (int i = 0; i < frames; i++) {
            mono[i] *= v.volume.now;
        }
    }
    if (v.send.left > 0 || v.send.now != 0.0f) {
        for (int i = 0; i < frames; i++) {
            v.send.Skip(1);
            m_send[offset + i] += mono[i] * v.send.now;
        }
    }
    for (int s = 0; s < kSpeakers; s++) {
        Ramp& r = v.pan[s];
        float* out = speakers[s] + offset;
        if (r.left > 0) {
            for (int i = 0; i < frames; i++) {
                r.Skip(1);
                out[i] += mono[i] * r.now;
            }
        } else if (r.now != 0.0f) {
            for (int i = 0; i < frames; i++) {
                out[i] += mono[i] * r.now;
            }
        }
    }

    // (Crunched, a sound is over once what was read ahead has been heard too.)
    if (v.format != NATIVE_SOUND_STREAM && v.loopEnd < 0 && v.position >= v.samples && (!crunched || v.crunch.Silent())) {
        v.on = false;
    }
}

void Mixer::MixTail(Voice& v, float* const* speakers, int offset, int frames) {
    const int n = std::min(frames, v.tailLeft);
    for (int s = 0; s < kSpeakers; s++) {
        if (v.tail[s] != 0.0f) {
            const float unit = v.tail[s] / (float)v.tailLength;
            for (int i = 0; i < n; i++) {
                speakers[s][offset + i] += unit * (float)(v.tailLeft - 1 - i);
            }
        }
    }
    if (v.tailSend != 0.0f) {
        const float unit = v.tailSend / (float)v.tailLength;
        for (int i = 0; i < n; i++) {
            m_send[offset + i] += unit * (float)(v.tailLeft - 1 - i);
        }
    }
    v.tailLeft -= n;
    if (v.tailLeft == 0) {
        std::memset(v.tail, 0, sizeof(v.tail));
        v.tailSend = 0.0f;
    }
}

void Mixer::Render(float* const speakers[kSpeakers], int frames) {
    Commands();
    for (int from = 0; from < frames; from += kPiece) {
        const int piece = std::min(kPiece, frames - from);
        float* out[kSpeakers];
        for (int s = 0; s < kSpeakers; s++) {
            out[s] = speakers[s] + from;
        }
        std::memset(m_send, 0, piece * sizeof(float));
        for (int i = 0; i < kVoices; i++) {
            Voice& v = m_voices[i];
            const bool was = v.on;
            for (int at = 0; at < piece && (v.on || v.tailLeft > 0); at += kBlock) {
                const int n = std::min(kBlock, piece - at);
                if (v.tailLeft > 0) {
                    MixTail(v, out, at, n);
                }
                if (v.on) {
                    Mix(v, i, out, at, n);
                }
            }
            if (was) {
                Publish(v, i, !v.on);
            }
        }
        if (m_onlyRoom) {
            for (int s = 0; s < kSpeakers; s++) {
                std::memset(out[s], 0, piece * sizeof(float));
            }
        }
        m_reverb.Process(m_send, out, piece);
    }
}

}  // namespace frontline::sound
