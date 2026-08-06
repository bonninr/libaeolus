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

#pragma once

#include "aeolus/globals.h"

#include <vector>

AEOLUS_NAMESPACE_BEGIN

namespace dsp {

/**
 * @brief Stereo algorithmic reverb, of the Schroeder-Moorer kind.
 *
 * The alternative to Convolver, and the reason it exists: convolution has to
 * run an FFT over the whole impulse response on every block whether or not the
 * organ is sounding, which on a phone or an MCU is more than the audio deadline
 * allows. This costs a handful of multiply-adds per sample instead, and a few
 * kilobytes of delay line against several megabytes of impulse response.
 *
 * The price is fidelity: this is a plausible hall, not a measured one. Eight
 * comb filters build the density and four allpasses smear the result; the combs
 * carry a one-pole lowpass in the feedback path so the tail darkens as it
 * decays, which is what stops it sounding metallic.
 *
 * The right channel runs the same network with slightly longer delays, so the
 * two sides decorrelate and the tail spreads instead of sitting in the middle.
 */
class SimpleReverb
{
public:

    /// Network topology. Public because the delay tunings live in the .cpp.
    constexpr static int NumCombs = 8;
    constexpr static int NumAllpasses = 4;
    constexpr static int NumChannels = 2;

    /** Reverb character. All values are normalised to [0..1]. */
    struct Params
    {
        float roomSize = 0.8f;  ///< Tail length: bigger is longer.
        float damping = 0.4f;   ///< How fast the highs die away.
        float width = 1.0f;     ///< Stereo spread of the tail.
    };

    SimpleReverb();

    void prepareToPlay(float sampleRate);

    void setParams(const Params& params);
    const Params& getParams() const noexcept { return _params; }

    /** Dry and wet gains, linear. */
    void setDryWet(float dry, float wet) noexcept;

    float getWet() const noexcept { return _wet; }

    /** Silences the tail without touching the parameters. */
    void reset();

    /** Processes in place; @a inL may alias @a outL. */
    void process(const float* inL, const float* inR, float* outL, float* outR, int numFrames);

    /**
     * Tail length in seconds, estimated from the feedback and the longest comb.
     * Only an estimate: an IIR tail has no exact end, so this reports the -60 dB
     * point, which is what the caller actually wants to know.
     */
    float getLengthInSeconds() const;

private:

    /// Comb filter with a one-pole lowpass in the feedback loop.
    struct Comb
    {
        std::vector<float> buffer;
        int index = 0;
        float store = 0.0f;

        void setSize(int size);
        void reset();

        inline float tick(float input, float feedback, float damp1, float damp2) noexcept
        {
            const float output = buffer[(size_t) index];
            store = output * damp2 + store * damp1;
            buffer[(size_t) index] = input + store * feedback;

            if (++index >= (int) buffer.size())
                index = 0;

            return output;
        }
    };

    /// Allpass with the fixed 0.5 coefficient of the original design.
    struct Allpass
    {
        std::vector<float> buffer;
        int index = 0;

        void setSize(int size);
        void reset();

        inline float tick(float input) noexcept
        {
            const float buffered = buffer[(size_t) index];
            const float output = buffered - input;
            buffer[(size_t) index] = input + buffered * 0.5f;

            if (++index >= (int) buffer.size())
                index = 0;

            return output;
        }
    };

    void updateCoefficients();

    Comb _combs[NumChannels][NumCombs];
    Allpass _allpasses[NumChannels][NumAllpasses];

    Params _params{};

    float _sampleRate = 44100.0f;
    float _feedback = 0.0f;
    float _damp1 = 0.0f;
    float _damp2 = 1.0f;
    float _dry = 1.0f;
    float _wet = 0.25f;
    float _wetLeftToLeft = 0.0f;
    float _wetRightToLeft = 0.0f;
};

} // namespace dsp

AEOLUS_NAMESPACE_END
