// Resampling: a sample's own rate to the output's. The good one is a windowed
// sinc, kTaps samples long, from tables of kPhases positions between two
// samples, blended; when the rate goes down its cutoff does too, so nothing
// folds back. The console's, linear, is there to compare with.
#pragma once

namespace frontline::sound {

constexpr int kTaps = 48;
// The samples before and after the one at the position that it reads.
constexpr int kBefore = kTaps / 2 - 1;
constexpr int kAfter = kTaps / 2;

enum class Resampling { kSinc, kLinear };

// Builds the tables (once; before any thread resamples).
void BuildResampler();

// `count` outputs from `in` (the sample at the position 0; readable from
// -kBefore): the position starts at phase and moves by step, both 32.32.
void Resample(Resampling kind, const float* in, unsigned long long phase, unsigned long long step, float* out, int count);

}  // namespace frontline::sound
