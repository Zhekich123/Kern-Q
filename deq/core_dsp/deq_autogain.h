// deq — auto gain: a static level correction computed from the band settings (not from the signal).
// AG = -20 log10( sum_f w(f) |H(f)| / sum_f w(f) ) over a log grid 20 Hz .. 20 kHz, with |H| the analog prototype
// magnitude of the curve and w(f) a measured weight (deq_tables.h). Bands on Left/Right/Mid/Side count half (see model.md).
#pragma once
#include "deq_processor.h"

namespace deq {

// Analog prototype magnitude of one band at frequency f (Hz); gainScale multiplies the band gain (1 = 100 %).
double analogMagnitude(const BandParams& b, double f, double gainScale);

// Auto-gain correction in dB for the given bands (only used and enabled bands count).
double autoGainDb(const BandParams* bands, int count, double gainScale);

}  // namespace deq
