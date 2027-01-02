// deq — the dynamic gain of every band along the sound, for the display. The engine notes it while it runs, so the picture can
// show the gain at any moment and not only its last value of each host block (2048 samples at 48 kHz: 23 positions a second).
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace deq {

class DynTrace {
public:
    static constexpr int kStep = 64, kSlots = 1024;  // one value per 64 samples; 65536 samples in all, as the analyzer's rings
    explicit DynTrace(int bands) : v_(size_t(bands) * kSlots) {}

    // audio thread: the gain of a band over the samples [from, to) of the running sample count
    void put(int band, uint32_t from, uint32_t to, float db) noexcept {
        if (to == from) return;
        const uint32_t n = ((to - 1) / kStep - from / kStep) & (kCount - 1);
        for (uint32_t k = 0; k <= n; ++k) at(band, from / kStep + k).store(db, std::memory_order_relaxed);
    }

    // display: the gain around the middle of the `length` samples before position `end`, averaged with the raised-cosine
    // window over them. It moves evenly however fast the gain itself jumps, and in step with a spectrum of the same window.
    float shown(int band, uint32_t end, int length) const noexcept {
        const int n = std::clamp(length / kStep, 1, kSlots / 2);
        const double span = double(n) * kStep, into = double(end % kStep);
        double sum = 0, weight = 0;
        for (int k = 0; k <= n; ++k) {
            const double back = into - 0.5 * kStep + double(k) * kStep;  // from `end` back to the middle of the slot
            if (back <= 0 || back >= span) continue;
            const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * back / span);
            sum += w * double(at(band, end / kStep - uint32_t(k)).load(std::memory_order_relaxed));
            weight += w;
        }
        return weight > 0 ? float(sum / weight) : at(band, (end - 1) / kStep).load(std::memory_order_relaxed);
    }

private:
    static constexpr uint32_t kCount = uint32_t(1) << 26;  // steps in the whole 32-bit sample count
    std::atomic<float>& at(int band, uint32_t slot) noexcept { return v_[size_t(band) * kSlots + (slot & (kSlots - 1))]; }
    const std::atomic<float>& at(int band, uint32_t slot) const noexcept { return v_[size_t(band) * kSlots + (slot & (kSlots - 1))]; }
    std::vector<std::atomic<float>> v_;
};

}  // namespace deq
