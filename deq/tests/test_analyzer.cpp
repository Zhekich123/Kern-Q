#include <catch2/catch_test_macros.hpp>

#include "../Source/AnalyzerReader.h"

// The spectrum must move on every screen refresh, whatever the block size of the host: read block by block it stood still
// between blocks (2048 samples at 44.1 kHz: 21 steps a second).
TEST_CASE("analyzer: the sound is read at an even pace for any block size", "[analyzer]") {
    struct Case { int block, atOnce; double fs, fps; };
    for (const Case c : { Case { 64, 1, 48000, 60 }, { 512, 1, 48000, 60 }, { 2048, 1, 44100, 60 }, { 4096, 1, 48000, 60 }, { 8192, 1, 48000, 60 },
                          { 1024, 6, 48000, 60 }, { 2048, 1, 44100, 120 }, { 512, 1, 192000, 60 }, { 2048, 1, 96000, 60 } }) {
        CAPTURE (c.block, c.atOnce, c.fs, c.fps);
        AnalyzerReader r;
        const double dt = 1.0 / c.fps, chunk = (double) c.block * c.atOnce;
        uint32_t last = 0;
        int still = 0, uneven = 0, frames = 0;
        double worstLag = 0.0;
        const uint32_t start = 0xffff0000u;   // the counter wraps during the test
        for (int i = 0; i < (int) (20 * c.fps); ++i) {
            const double t = i * dt * 1.0003;  // the screen and the sound card run on clocks of their own
            const uint32_t written = start + (uint32_t) (std::floor (t * c.fs / chunk) * chunk);
            r.advance (written, c.fs, dt);
            const auto behind = (int32_t) (written - r.end);
            REQUIRE (behind >= 0);
            const auto step = (double) (int32_t) (r.end - last);
            last = r.end;
            if (i < (int) (4 * c.fps)) continue;  // settled
            ++frames;
            worstLag = std::max (worstLag, (double) behind);
            still += step <= 0.0;
            uneven += std::abs (step - dt * c.fs) > 0.5 * dt * c.fs;
        }
        CHECK (still <= frames / 100);
        CHECK (uneven <= frames / 50);
        CHECK (worstLag <= 2.6 * chunk + 0.04 * c.fs);
    }
}

TEST_CASE("analyzer: starts and resumes at the newest sound", "[analyzer]") {
    AnalyzerReader r;
    CHECK (r.advance (5000, 48000, 0.016));
    CHECK (r.end == 5000);
    CHECK_FALSE (r.advance (5000, 48000, 0.016));      // playback stopped: nothing new
    r.advance (5000 + 480000, 48000, 0.016);           // the window was away for ten seconds
    CHECK (r.end == 485000);
    r.advance (486000, 48000, 0.0);
    CHECK (r.end == 486000);
}
