// ----------------------------------------------------------------------------
//
//  Copyright (C) 2026 aeolus-core contributors
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation; either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
// ----------------------------------------------------------------------------

#include "aeolus/dsp/simplereverb.h"

#include <algorithm>
#include <cmath>

AEOLUS_NAMESPACE_BEGIN

namespace dsp {

namespace {

/// Delay lengths in samples at 44.1 kHz. Mutually prime on purpose: shared
/// factors make the combs reinforce each other at the same frequencies, which
/// is heard as ringing.
constexpr int CombTuning[SimpleReverb::NumCombs] = {
    1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617
};

constexpr int AllpassTuning[SimpleReverb::NumAllpasses] = {
    556, 441, 341, 225
};

/// Added to every right-channel delay so the two sides decorrelate.
constexpr int StereoSpread = 23;

constexpr float TuningSampleRate = 44100.0f;

/// Keeps the tail from ever reaching unity feedback, where it would not decay.
constexpr float MaxFeedback = 0.98f;

/// Compensates for the eight combs summing in parallel.
constexpr float InputGain = 0.015f;

} // namespace

// --- Comb -------------------------------------------------------------------

void SimpleReverb::Comb::setSize(int size)
{
    buffer.assign((size_t) std::max(1, size), 0.0f);
    index = 0;
    store = 0.0f;
}

void SimpleReverb::Comb::reset()
{
    std::fill(buffer.begin(), buffer.end(), 0.0f);
    index = 0;
    store = 0.0f;
}

// --- Allpass ----------------------------------------------------------------

void SimpleReverb::Allpass::setSize(int size)
{
    buffer.assign((size_t) std::max(1, size), 0.0f);
    index = 0;
}

void SimpleReverb::Allpass::reset()
{
    std::fill(buffer.begin(), buffer.end(), 0.0f);
    index = 0;
}

// --- SimpleReverb -----------------------------------------------------------

SimpleReverb::SimpleReverb()
{
    prepareToPlay(TuningSampleRate);
}

void SimpleReverb::prepareToPlay(float sampleRate)
{
    _sampleRate = sampleRate > 0.0f ? sampleRate : TuningSampleRate;

    // The tunings are in samples, so a device running at 48 kHz needs them
    // stretched, otherwise the room shrinks as the sample rate rises.
    const float scale = _sampleRate / TuningSampleRate;

    for (int channel = 0; channel < NumChannels; ++channel) {
        const int spread = channel == 0 ? 0 : StereoSpread;

        for (int i = 0; i < NumCombs; ++i)
            _combs[channel][i].setSize((int) (CombTuning[i] * scale) + spread);

        for (int i = 0; i < NumAllpasses; ++i)
            _allpasses[channel][i].setSize((int) (AllpassTuning[i] * scale) + spread);
    }

    updateCoefficients();
}

void SimpleReverb::setParams(const Params& params)
{
    _params.roomSize = std::clamp(params.roomSize, 0.0f, 1.0f);
    _params.damping = std::clamp(params.damping, 0.0f, 1.0f);
    _params.width = std::clamp(params.width, 0.0f, 1.0f);

    updateCoefficients();
}

void SimpleReverb::setDryWet(float dry, float wet) noexcept
{
    _dry = dry;
    _wet = wet;

    updateCoefficients();
}

void SimpleReverb::updateCoefficients()
{
    // 0.7 rather than 0 at the bottom of the range: a room with no feedback is
    // not a small room, it is no reverb at all.
    _feedback = std::min(0.7f + 0.28f * _params.roomSize, MaxFeedback);

    _damp1 = _params.damping * 0.4f;
    _damp2 = 1.0f - _damp1;

    // Width mixes each channel's tail into the other: 1 keeps them separate,
    // 0 collapses both to the same mono tail.
    _wetLeftToLeft = _wet * (0.5f + 0.5f * _params.width);
    _wetRightToLeft = _wet * (0.5f - 0.5f * _params.width);
}

void SimpleReverb::reset()
{
    for (int channel = 0; channel < NumChannels; ++channel) {
        for (int i = 0; i < NumCombs; ++i)
            _combs[channel][i].reset();

        for (int i = 0; i < NumAllpasses; ++i)
            _allpasses[channel][i].reset();
    }
}

void SimpleReverb::process(const float* inL, const float* inR, float* outL, float* outR, int numFrames)
{
    for (int i = 0; i < numFrames; ++i) {
        const float dryL = inL[i];
        const float dryR = inR[i];

        // Both channels are excited by the same sum, as in the original design;
        // the stereo image of the tail comes from the delay lengths, not from
        // keeping the two inputs apart.
        const float input = (dryL + dryR) * InputGain;

        float wetL = 0.0f;
        float wetR = 0.0f;

        // The combs run in parallel and sum...
        for (int c = 0; c < NumCombs; ++c) {
            wetL += _combs[0][c].tick(input, _feedback, _damp1, _damp2);
            wetR += _combs[1][c].tick(input, _feedback, _damp1, _damp2);
        }

        // ...then the allpasses run in series to thicken the echo density
        // without colouring the response.
        for (int a = 0; a < NumAllpasses; ++a) {
            wetL = _allpasses[0][a].tick(wetL);
            wetR = _allpasses[1][a].tick(wetR);
        }

        outL[i] = dryL * _dry + wetL * _wetLeftToLeft + wetR * _wetRightToLeft;
        outR[i] = dryR * _dry + wetR * _wetLeftToLeft + wetL * _wetRightToLeft;
    }
}

float SimpleReverb::getLengthInSeconds() const
{
    if (_feedback <= 0.0f || _feedback >= 1.0f)
        return 0.0f;

    // Each trip round the longest comb multiplies the signal by the feedback,
    // so the number of trips to -60 dB is log(0.001) / log(feedback).
    const float longestComb = (float) _combs[1][NumCombs - 1].buffer.size();
    const float trips = std::log(0.001f) / std::log(_feedback);

    return trips * longestComb / _sampleRate;
}

} // namespace dsp

AEOLUS_NAMESPACE_END
