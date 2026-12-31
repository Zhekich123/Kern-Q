// deq — even reading of the analyzer's sound. The audio arrives in blocks, and some hosts render several of them at once: the
// picture reads it at an even pace a little behind, so that it moves on every screen refresh and not only when a block has come.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

struct AnalyzerReader
{
    bool on = false;
    uint32_t end = 0;       // the picture shows the sound up to here
    uint32_t written = 0;   // the sound that has arrived by the last call
    double part = 0.0;      // fraction of a sample carried to the next frame
    double burst = 0.0;     // the largest delivery lately

    // one frame, `seconds` after the last one (0: straight to the newest sound); true when there is new sound to show
    bool advance (uint32_t writtenNow, double fs, double seconds) noexcept
    {
        const auto came = (double) (int32_t) (writtenNow - written);
        if (! on || seconds <= 0.0 || came < 0.0 || came > 0.25 * fs)   // the start, or a long stop of the window
        {
            const bool fresh = ! on || writtenNow != end;
            *this = { true, writtenNow, writtenNow, 0.0, 0.0 };
            return fresh;
        }
        written = writtenNow;
        burst = std::max (came, burst * std::pow (0.5, seconds));
        const double left = (double) (int32_t) (written - end) - part;
        double step = seconds * fs;
        const double most = 1.5 * burst + 0.02 * fs;                    // never further behind than this
        if (left - step > most) step += 0.2 * (left - step - most);
        step = std::clamp (step, 0.0, std::max (0.0, left));
        const double to = part + step;
        const auto whole = (uint32_t) to;
        part = to - (double) whole;
        end += whole;
        return whole > 0;
    }
};
