#include "deq_dynamics.h"
#include "deq_simd.h"
#include <cstdint>
#include <cstring>

#include <algorithm>
#include <cmath>

namespace deq {
double g_tiltTq = 0, g_tiltTqKnee = 0, g_tqMulA = 1, g_tqMulH = 1, g_tqMulR = 1;  // measurement hook (render library only): the tilt's equivalent bell Q, when above 0
namespace {
constexpr double kPi = 3.14159265358979323846;
// measured: detector band-pass Q and its gain at the band frequency, against the band Q (log-interpolated)
constexpr int kQn = 20;
constexpr double kQ[kQn] = {0.025, 0.05, 0.1, 0.15, 0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0, 3.0, 4.0, 6.0, 8.0, 10.0, 15.0, 20.0, 30.0, 40.0};
constexpr double kQd[kQn] = {0.0242, 0.0463, 0.0892, 0.1306, 0.2317, 0.3141, 0.4952, 0.7013, 1.0606, 1.509,
                             2.1505, 3.2231, 4.3775, 6.4462, 7.1471, 7.1448, 7.137, 7.1375, 7.1383, 7.1388};
constexpr double kGd[kQn] = {1.9776, 1.948, 1.8956, 1.8467, 1.4921, 0.9425, 0.6969, 0.2793, 0.0042, -0.1002,
                             -0.1078, -0.1093, -0.0553, -0.1072, -0.1152, -0.1147, -0.1188, -0.118, -0.1172, -0.1167};
// measured timing (ms, fitted to the output residual on tone steps, bursts and noise):
// - level attack = max(0, A + B periods - K * detector band-pass time constant); level release R0 + R1 periods (~instant);
// - fast gain path: attack lag from the lag law (lagC0..3, falls with frequency and Q), release TG toward the slow path;
// - slow path follows the knee output (slowAttackMs / slowReleaseMs);
// - no extra power smoothing after the envelope (the fit drives it to zero).
// timing 2 (model 8): no constant level attack (the reference catches noise peaks); the rest as timing 1
static const DynTiming kTiming2{0.0, 0.0353, 0.9379, 1.0000, 0.0122, 71.3793, 0.0, 0.0, 46.5827, 233.2836, 2.0208, true, 1.1321, -0.1396, -0.5438, -0.0278};
// timing 3 (model 9, 13.12): level = band-pass peak power over max(half a period, 0.7 ms); attack: one time constant in dB
// from the law tauC (measured from gain traces recovered from tone steps, refined on the engine residual); release as timing 2
static const DynTiming kTiming3{0.0, 0.0353, 0.9379, 1.0000, 0.0122, 71.3793, 0.0, 0.0, 46.5827, 233.2836, 2.0208, true, 1.1321, -0.1396, -0.5438, -0.0278,
                   true, {1.2271, -0.1698, 0.0102, -0.4315, -0.0320, 0.0539}, 0.5, 0.7};
// timing 4 (model 16, 17.12): instantaneous band-pass power (no window), held target; attack and hold from measured tables,
// fast release 46.8 ms + 2602 / f, at most 72.8 ms (direct gain traces of bursts, steps and slopes)
DynTiming g_timing{0.0, 0.0353, 0.9379, 1.0000, 0.0122, 46.807, 0.0, 0.0, 52.13, 243.1, 2.0208, true, 1.1321, -0.1396, -0.5438, -0.0278,
                   true, {0, 0, 0, 0, 0, 0}, 0.0, 0.0, 9.0, true};
// timing 1 (models up to 7)
static const DynTiming kTiming1{0.1173, 0.0353, 0.9379, 1.0000, 0.0122, 71.3793, 0.0, 0.0, 46.5827, 233.2836, 2.0208, true, 1.1321, -0.1396, -0.5438, -0.0278};
// quadrature pair (published polyphase allpass solution, ~90 degrees from 20 Hz to fs/2 - 20 Hz)
constexpr double kPairI[4] = {0.6923878 * 0.6923878, 0.9360654322959 * 0.9360654322959, 0.9882295226860 * 0.9882295226860,
                              0.9987488452737 * 0.9987488452737};
constexpr double kPairQ[4] = {0.4021921162426 * 0.4021921162426, 0.8561710882420 * 0.8561710882420,
                              0.9722909545651 * 0.9722909545651, 0.9952884791278 * 0.9952884791278};
// measured (steady tone at the band centre): extra knee width and level offset against band Q (rows) and frequency (columns)
constexpr int kSQn = 10, kSFn = 13;
constexpr double kSQ[kSQn] = {0.025, 0.05, 0.1, 0.25, 0.5, 0.7, 1, 1.4, 2, 3};
constexpr double kSF[kSFn] = {30, 50, 100, 200, 500, 1000, 2000, 4000, 7000, 10000, 13000, 16000, 19000};
constexpr double kKneeW[kSQn][kSFn] = {
    {14.160, 14.110, 14.070, 14.090, 14.080, 14.060, 14.060, 14.069, 14.070, 14.141, 13.893, 13.337, 12.530},
    {12.420, 14.170, 14.130, 14.110, 14.090, 14.070, 14.060, 14.141, 13.715, 12.380, 11.144, 10.223, 9.510},
    {9.460, 11.610, 14.140, 14.110, 14.090, 14.080, 14.070, 13.260, 10.805, 9.290, 8.119, 7.210, 6.540},
    {5.540, 7.700, 10.640, 11.180, 11.160, 11.150, 11.150, 9.310, 6.866, 5.360, 4.222, 3.320, 2.630},
    {2.640, 4.800, 5.410, 5.380, 5.350, 5.340, 5.340, 5.330, 4.146, 2.470, 1.350, 0.370, -0.340},
    {1.320, 2.780, 2.720, 2.690, 2.670, 2.660, 2.650, 2.650, 2.549, 1.130, -0.046, -0.970, -1.000},
    {0.020, 0.160, 0.090, 0.050, 0.020, 0.010, 0.000, -0.010, 0.067, -0.190, -0.890, -0.970, -0.950},
    {-0.690, -0.750, -0.840, -0.870, -0.900, -0.910, -0.920, -0.930, -0.935, -0.910, -0.929, -0.960, -0.990},
    {-0.690, -0.770, -0.850, -0.870, -0.900, -0.910, -0.920, -0.930, -0.935, -0.900, -0.929, -0.950, -0.980},
    {-0.690, -0.770, -0.850, -0.870, -0.900, -0.910, -0.920, -0.930, -0.935, -0.900, -0.919, -0.940, -0.970}};
constexpr double kLevelG[kSQn][kSFn] = {
    {-0.245, -0.156, -0.080, -0.047, -0.016, -0.029, -0.034, -0.049, -0.053, -0.031, -0.045, -0.059, -0.038},
    {-0.207, -0.148, -0.079, -0.045, -0.015, -0.030, -0.034, -0.048, -0.051, -0.037, -0.050, -0.060, -0.040},
    {-0.196, -0.137, -0.076, -0.044, -0.012, -0.028, -0.034, -0.034, -0.035, -0.036, -0.036, -0.036, -0.036},
    {-0.186, -0.128, -0.067, -0.042, -0.008, -0.026, -0.032, -0.033, -0.034, -0.035, -0.034, -0.034, -0.034},
    {-0.175, -0.121, -0.060, -0.035, -0.007, -0.030, -0.034, -0.045, -0.045, -0.033, -0.032, -0.049, -0.039},
    {-0.174, -0.117, -0.056, -0.033, -0.006, -0.030, -0.039, -0.037, -0.034, -0.033, -0.032, -0.032, -0.032},
    {-0.172, -0.113, -0.050, -0.032, -0.006, -0.030, -0.043, -0.048, -0.046, -0.034, -0.033, -0.049, -0.037},
    {-0.167, -0.111, -0.045, -0.031, -0.005, -0.029, -0.043, -0.039, -0.036, -0.034, -0.033, -0.033, -0.033},
    {-0.164, -0.105, -0.040, -0.029, -0.004, -0.029, -0.042, -0.039, -0.036, -0.034, -0.033, -0.032, -0.032},
    {-0.164, -0.101, -0.038, -0.028, -0.004, -0.028, -0.042, -0.041, -0.040, -0.039, -0.035, -0.034, -0.034}};
double table2(const double (&t)[kSQn][kSFn], double q, double f) {
    const double lq = std::log(std::clamp(q, kSQ[0], kSQ[kSQn - 1])), lf = std::log(std::clamp(f, kSF[0], kSF[kSFn - 1]));
    int i = 0, j = 0;
    while (i < kSQn - 2 && lq > std::log(kSQ[i + 1])) ++i;
    while (j < kSFn - 2 && lf > std::log(kSF[j + 1])) ++j;
    const double u = (lq - std::log(kSQ[i])) / (std::log(kSQ[i + 1]) - std::log(kSQ[i]));
    const double v = (lf - std::log(kSF[j])) / (std::log(kSF[j + 1]) - std::log(kSF[j]));
    return (1 - u) * ((1 - v) * t[i][j] + v * t[i][j + 1]) + u * ((1 - v) * t[i + 1][j] + v * t[i + 1][j + 1]);
}
// timing 4: attack of the fast path and fall of the held target (ms), rows: band frequency, columns: band Q
constexpr int kTFn = 28, kTQn = 28;
constexpr double kTF[kTFn] = {20, 25, 32, 40, 50, 63, 80, 100, 125, 160, 200, 250, 320, 400, 560, 800, 1150, 1600, 2300, 3200, 4500, 6300, 8000, 10000, 12500, 15000, 18000, 22000};
constexpr double kTQ[kTQn] = {0.025, 0.05, 0.08, 0.12, 0.17, 0.2, 0.23, 0.26, 0.3, 0.35, 0.4, 0.5, 0.6, 0.7, 0.85, 1, 1.2, 1.4, 1.7, 2, 2.5, 3, 4, 5.5, 7, 10, 14, 20};
constexpr double kAttackMs[kTFn][kTQn] = {
    {10.468, 10.468, 10.468, 9.382, 8.999, 8.822, 8.679, 8.552, 8.392, 8.250, 8.082, 7.878, 7.710, 7.578, 7.429, 7.317, 7.198, 7.069, 6.856, 6.813, 6.779, 6.775, 6.773, 6.777, 6.947, 6.779, 6.777, 7.303},
    {10.455, 10.455, 10.038, 9.602, 9.225, 9.057, 8.907, 8.786, 8.619, 8.480, 8.323, 8.115, 7.944, 7.790, 7.624, 7.506, 7.384, 7.275, 7.004, 6.829, 6.758, 6.776, 6.809, 6.777, 6.891, 6.779, 6.785, 6.935},
    {10.761, 10.761, 10.255, 9.885, 9.492, 9.316, 9.166, 9.046, 8.889, 8.742, 8.595, 8.372, 8.197, 8.052, 7.878, 7.725, 7.437, 7.208, 6.925, 6.787, 6.777, 6.777, 6.757, 6.516, 6.467, 6.212, 6.109, 6.257},
    {10.955, 10.955, 10.505, 10.057, 9.705, 9.550, 9.399, 9.279, 9.131, 8.976, 8.825, 8.605, 8.428, 8.284, 8.003, 7.721, 7.427, 7.194, 6.880, 6.754, 6.673, 6.455, 6.157, 5.931, 5.862, 5.657, 5.564, 5.399},
    {11.138, 11.134, 10.739, 10.291, 9.952, 9.782, 9.641, 9.514, 9.358, 9.206, 9.069, 8.842, 8.650, 8.355, 8.008, 7.720, 7.423, 7.186, 6.805, 6.417, 6.080, 5.878, 5.584, 5.406, 5.303, 5.158, 5.073, 5.140},
    {11.242, 11.122, 10.944, 10.524, 10.169, 10.024, 9.868, 9.754, 9.589, 9.450, 9.303, 9.002, 8.648, 8.356, 8.001, 7.719, 7.356, 6.806, 6.184, 5.802, 5.523, 5.337, 5.100, 4.914, 4.804, 4.694, 4.617, 4.741},
    {11.178, 11.113, 11.103, 10.783, 10.426, 10.266, 10.131, 10.006, 9.858, 9.702, 9.446, 9.004, 8.651, 8.364, 7.998, 7.391, 6.709, 6.189, 5.613, 5.248, 5.006, 4.838, 4.606, 4.461, 4.348, 4.263, 4.197, 4.269},
    {11.065, 11.086, 11.091, 11.007, 10.646, 10.504, 10.338, 10.237, 10.029, 9.727, 9.446, 9.004, 8.649, 8.262, 7.440, 6.812, 6.169, 5.679, 5.127, 4.798, 4.559, 4.422, 4.222, 4.082, 3.985, 3.904, 3.844, 3.816},
    {11.052, 11.083, 11.095, 11.092, 10.886, 10.733, 10.581, 10.335, 10.040, 9.729, 9.449, 9.005, 8.324, 7.661, 6.887, 6.292, 5.684, 5.217, 4.695, 4.381, 4.190, 4.046, 3.898, 3.741, 3.633, 3.581, 3.528, 3.483},
    {11.128, 11.098, 11.095, 11.098, 11.102, 10.876, 10.587, 10.336, 10.040, 9.729, 9.453, 8.476, 7.689, 7.067, 6.338, 5.778, 5.202, 4.761, 4.266, 3.974, 3.792, 3.675, 3.526, 3.405, 3.344, 3.263, 3.215, 3.182},
    {11.118, 11.095, 11.094, 11.094, 11.113, 10.876, 10.591, 10.337, 10.042, 9.517, 8.894, 7.919, 7.175, 6.585, 5.894, 5.360, 4.812, 4.393, 3.919, 3.645, 3.482, 3.376, 3.237, 3.133, 3.060, 3.005, 2.963, 2.944},
    {11.098, 11.102, 11.104, 11.118, 11.122, 10.877, 10.586, 10.315, 9.628, 8.926, 8.340, 7.416, 6.711, 6.152, 5.494, 4.986, 4.463, 4.061, 3.609, 3.348, 3.203, 3.108, 2.981, 2.889, 2.821, 2.775, 2.736, 2.716},
    {11.071, 11.073, 11.115, 11.136, 11.139, 10.875, 10.218, 9.644, 9.001, 8.341, 7.785, 6.918, 6.252, 5.724, 5.099, 4.616, 4.118, 3.735, 3.303, 3.056, 2.927, 2.843, 2.733, 2.649, 2.602, 2.548, 2.514, 2.487},
    {11.053, 11.101, 11.116, 11.132, 10.973, 10.278, 9.647, 9.102, 8.495, 7.868, 7.344, 6.516, 5.882, 5.377, 4.780, 4.317, 3.840, 3.471, 3.055, 2.819, 2.705, 2.629, 2.530, 2.455, 2.425, 2.365, 2.334, 2.315},
    {11.130, 11.121, 11.124, 10.997, 10.095, 9.467, 8.886, 8.384, 7.822, 7.243, 6.755, 5.985, 5.394, 4.919, 4.360, 3.923, 3.473, 3.125, 2.730, 2.509, 2.412, 2.348, 2.265, 2.201, 2.161, 2.124, 2.099, 2.084},
    {11.110, 11.198, 11.136, 10.079, 9.318, 8.737, 8.209, 7.739, 7.222, 6.682, 6.228, 5.509, 4.956, 4.510, 3.983, 3.571, 3.145, 2.814, 2.439, 2.233, 2.151, 2.098, 2.028, 1.974, 1.942, 1.910, 1.889, 1.877},
    {11.194, 11.214, 10.216, 9.288, 8.644, 8.112, 7.623, 7.186, 6.707, 6.202, 5.778, 5.102, 4.581, 4.160, 3.662, 3.270, 2.865, 2.550, 2.191, 1.997, 1.929, 1.885, 1.827, 1.783, 1.755, 1.729, 1.711, 1.693},
    {11.217, 10.602, 9.485, 8.686, 8.122, 7.630, 7.173, 6.761, 6.310, 5.832, 5.431, 4.791, 4.295, 3.892, 3.416, 3.041, 2.651, 2.348, 2.002, 1.818, 1.759, 1.723, 1.674, 1.637, 1.614, 1.592, 1.576, 1.568},
    {11.224, 9.708, 8.772, 8.120, 7.475, 7.094, 6.755, 6.366, 5.941, 5.489, 5.110, 4.502, 4.028, 3.645, 3.188, 2.828, 2.454, 2.162, 1.829, 1.653, 1.604, 1.575, 1.534, 1.504, 1.485, 1.468, 1.455, 1.446},
    {10.600, 9.043, 8.237, 7.523, 6.756, 6.409, 6.142, 5.901, 5.640, 5.227, 4.864, 4.281, 3.825, 3.456, 3.015, 2.667, 2.304, 2.021, 1.697, 1.528, 1.487, 1.463, 1.430, 1.405, 1.389, 1.375, 1.365, 1.355},
    {9.756, 8.430, 7.663, 6.764, 6.062, 5.752, 5.498, 5.283, 5.036, 4.783, 4.567, 4.088, 3.649, 3.292, 2.865, 2.528, 2.175, 1.900, 1.585, 1.421, 1.389, 1.369, 1.341, 1.321, 1.309, 1.297, 1.289, 1.282},
    {9.061, 7.937, 6.920, 6.089, 5.437, 5.147, 4.912, 4.711, 4.480, 4.243, 4.039, 3.718, 3.469, 3.156, 2.741, 2.413, 2.069, 1.801, 1.494, 1.336, 1.309, 1.293, 1.271, 1.256, 1.245, 1.237, 1.230, 1.224},
    {8.609, 7.416, 6.412, 5.632, 5.015, 4.745, 4.516, 4.325, 4.103, 3.876, 3.681, 3.372, 3.132, 2.938, 2.666, 2.344, 2.006, 1.742, 1.440, 1.285, 1.263, 1.249, 1.231, 1.218, 1.209, 1.202, 1.197, 1.192},
    {8.268, 6.936, 5.978, 5.231, 4.641, 4.379, 4.160, 3.978, 3.764, 3.546, 3.357, 3.058, 2.826, 2.638, 2.414, 2.238, 1.955, 1.695, 1.396, 1.245, 1.226, 1.215, 1.200, 1.189, 1.182, 1.176, 1.172, 1.168},
    {7.957, 6.463, 5.559, 4.847, 4.282, 4.034, 3.821, 3.645, 3.438, 3.227, 3.044, 2.754, 2.527, 2.345, 2.128, 1.957, 1.779, 1.640, 1.360, 1.211, 1.196, 1.186, 1.174, 1.166, 1.161, 1.156, 1.153, 1.150},
    {7.580, 6.105, 5.232, 4.546, 3.999, 3.758, 3.552, 3.380, 3.178, 2.973, 2.795, 2.512, 2.291, 2.113, 1.899, 1.732, 1.558, 1.422, 1.267, 1.188, 1.175, 1.167, 1.157, 1.151, 1.147, 1.144, 1.141, 1.139},
    {7.173, 5.759, 4.918, 4.255, 3.724, 3.491, 3.290, 3.123, 2.927, 2.726, 2.552, 2.275, 2.059, 1.884, 1.675, 1.512, 1.340, 1.207, 1.178, 1.168, 1.158, 1.152, 1.144, 1.140, 1.137, 1.135, 1.133, 1.131},
    {6.753, 5.396, 4.587, 3.946, 3.432, 3.204, 3.011, 2.846, 2.656, 2.460, 2.291, 2.021, 1.810, 1.639, 1.434, 1.274, 1.183, 1.171, 1.159, 1.151, 1.143, 1.140, 1.134, 1.131, 1.129, 1.129, 1.128, 1.127}};
constexpr double kHoldMs[kTFn][kTQn] = {
    {15.250, 14.864, 15.250, 15.250, 15.250, 15.221, 15.250, 15.220, 15.250, 15.223, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.232, 15.250, 15.223, 15.250, 15.214, 15.207, 15.250},
    {15.250, 15.170, 14.869, 15.250, 15.250, 15.224, 15.250, 15.219, 15.250, 15.209, 15.250, 15.250, 15.237, 15.236, 15.227, 15.250, 15.250, 15.250, 15.250, 15.250, 15.250, 15.233, 15.250, 15.235, 15.250, 15.220, 15.227, 15.250},
    {15.250, 15.250, 15.234, 15.250, 15.250, 15.221, 15.250, 15.209, 15.250, 15.215, 15.250, 15.250, 15.231, 15.225, 15.218, 15.219, 15.223, 15.250, 15.250, 15.250, 15.250, 15.234, 15.250, 15.236, 15.250, 15.228, 15.234, 15.250},
    {15.250, 14.980, 15.035, 15.164, 15.242, 15.217, 15.250, 15.215, 15.250, 15.210, 15.250, 15.250, 15.250, 15.246, 15.240, 15.233, 15.234, 15.242, 15.250, 15.250, 15.250, 15.229, 15.250, 15.241, 15.250, 15.232, 15.235, 15.250},
    {15.250, 15.250, 15.150, 15.148, 15.233, 15.225, 15.230, 15.215, 15.250, 15.213, 15.250, 15.250, 15.250, 15.250, 15.250, 15.242, 15.242, 15.250, 15.200, 15.250, 15.240, 15.175, 15.250, 15.241, 15.250, 15.238, 15.242, 15.250},
    {15.206, 15.166, 15.101, 15.071, 15.091, 15.212, 15.193, 15.211, 15.245, 15.210, 15.250, 15.249, 15.249, 15.240, 15.241, 15.233, 15.234, 15.239, 15.230, 15.250, 15.229, 15.231, 15.250, 15.232, 15.250, 15.243, 15.242, 15.250},
    {15.195, 15.070, 15.073, 15.070, 15.102, 15.157, 15.200, 15.218, 15.209, 15.219, 15.242, 15.245, 15.250, 15.250, 15.231, 15.224, 15.230, 15.242, 15.244, 15.199, 15.250, 15.232, 15.201, 15.236, 15.250, 15.220, 15.225, 15.250},
    {15.165, 15.094, 15.069, 15.072, 15.088, 15.170, 15.145, 15.227, 15.192, 15.215, 15.234, 15.239, 15.235, 15.235, 15.225, 15.229, 15.226, 15.239, 15.229, 15.247, 15.215, 15.225, 15.107, 15.231, 14.807, 15.231, 15.226, 15.250},
    {15.250, 15.136, 15.092, 15.079, 15.096, 15.166, 15.183, 15.214, 15.203, 15.215, 15.225, 15.226, 15.224, 15.222, 15.224, 15.228, 14.780, 14.308, 13.756, 13.485, 13.534, 13.486, 13.356, 13.486, 13.485, 13.477, 13.477, 13.485},
    {15.023, 15.090, 15.083, 15.082, 15.102, 15.213, 15.189, 15.214, 15.211, 15.216, 15.218, 15.216, 15.219, 15.134, 14.423, 13.852, 13.250, 12.777, 12.226, 11.960, 11.966, 11.961, 11.960, 11.966, 11.836, 11.964, 11.962, 11.960},
    {15.043, 15.090, 15.091, 15.090, 15.159, 15.213, 15.196, 15.214, 15.210, 15.217, 15.214, 15.220, 14.632, 14.048, 13.339, 12.766, 12.165, 11.690, 11.140, 10.874, 10.879, 10.877, 10.925, 10.882, 10.874, 10.878, 10.875, 10.874},
    {15.084, 15.087, 15.084, 15.151, 15.163, 15.215, 15.182, 15.215, 15.199, 15.216, 15.217, 14.472, 13.761, 13.177, 12.463, 11.893, 11.291, 10.816, 10.268, 10.000, 10.004, 10.004, 9.967, 10.006, 10.042, 10.008, 10.008, 10.000},
    {15.193, 15.031, 15.082, 15.153, 15.172, 15.212, 15.181, 15.215, 15.197, 15.139, 14.598, 13.712, 13.001, 12.416, 11.702, 11.132, 10.531, 10.056, 9.507, 9.239, 9.243, 9.243, 9.243, 9.250, 9.242, 9.248, 9.248, 9.171},
    {15.246, 15.063, 15.096, 15.124, 15.148, 15.215, 15.170, 15.216, 15.191, 14.597, 14.054, 13.168, 12.457, 11.871, 11.158, 10.589, 9.988, 9.512, 8.963, 8.694, 8.698, 8.700, 8.698, 8.701, 8.694, 8.703, 8.704, 8.724},
    {15.250, 15.143, 15.132, 15.153, 15.173, 15.218, 15.188, 15.192, 14.591, 13.978, 13.435, 12.547, 11.837, 11.251, 10.539, 9.970, 9.368, 8.893, 8.345, 8.075, 8.078, 8.080, 8.079, 8.082, 7.925, 8.083, 8.084, 8.078},
    {15.250, 15.250, 15.096, 15.121, 15.147, 15.218, 15.171, 14.727, 14.115, 13.512, 12.966, 12.080, 11.370, 10.785, 10.073, 9.504, 8.902, 8.428, 7.880, 7.611, 7.611, 7.614, 7.613, 7.615, 7.613, 7.616, 7.616, 7.580},
    {15.250, 15.250, 15.232, 15.119, 15.145, 15.217, 14.852, 14.395, 13.782, 13.180, 12.633, 11.747, 11.037, 10.452, 9.741, 9.172, 8.571, 8.097, 7.547, 7.280, 7.280, 7.283, 7.280, 7.283, 7.281, 7.279, 7.283, 7.278},
    {15.250, 15.250, 15.250, 15.197, 15.143, 15.218, 14.638, 14.184, 13.568, 12.969, 12.419, 11.534, 10.825, 10.240, 9.530, 8.960, 8.360, 7.886, 7.337, 7.069, 7.069, 7.073, 7.070, 7.072, 7.070, 7.072, 7.086, 7.070},
    {15.250, 15.250, 15.250, 15.250, 15.209, 14.961, 14.471, 14.017, 13.397, 12.802, 12.248, 11.365, 10.656, 10.071, 9.361, 8.793, 8.192, 7.719, 7.170, 6.903, 6.901, 6.906, 6.904, 6.906, 6.903, 6.905, 6.904, 6.879},
    {15.250, 15.250, 15.250, 15.250, 14.592, 14.265, 13.873, 13.635, 13.257, 12.695, 12.137, 11.254, 10.545, 9.962, 9.252, 8.685, 8.084, 7.611, 7.063, 6.795, 6.793, 6.799, 6.797, 6.799, 6.796, 6.798, 6.798, 6.744},
    {15.250, 15.250, 15.250, 14.619, 13.830, 13.512, 13.160, 12.915, 12.556, 12.233, 11.912, 11.171, 10.464, 9.881, 9.172, 8.605, 8.004, 7.532, 6.985, 6.717, 6.717, 6.722, 6.719, 6.722, 6.719, 6.721, 6.721, 6.719},
    {15.250, 15.249, 14.743, 13.826, 13.056, 12.752, 12.399, 12.174, 11.826, 11.524, 11.203, 10.722, 10.341, 9.819, 9.111, 8.545, 7.945, 7.473, 6.927, 6.660, 6.660, 6.666, 6.663, 6.666, 6.664, 6.666, 6.665, 6.663},
    {15.250, 15.250, 14.217, 13.302, 12.534, 12.221, 11.874, 11.644, 11.300, 11.001, 10.685, 10.219, 9.841, 9.531, 9.079, 8.513, 7.914, 7.442, 6.897, 6.630, 6.632, 6.639, 6.635, 6.639, 6.637, 6.639, 6.639, 6.636},
    {15.250, 14.755, 13.690, 12.796, 12.037, 11.721, 11.378, 11.153, 10.806, 10.513, 10.196, 9.732, 9.366, 9.060, 8.686, 8.390, 7.885, 7.413, 6.868, 6.602, 6.605, 6.615, 6.609, 6.615, 6.612, 6.615, 6.614, 6.612},
    {15.250, 14.248, 13.191, 12.301, 11.544, 11.233, 10.889, 10.662, 10.317, 10.028, 9.708, 9.245, 8.877, 8.577, 8.212, 7.919, 7.607, 7.361, 6.844, 6.579, 6.582, 6.598, 6.589, 6.598, 6.594, 6.598, 6.598, 6.596},
    {15.250, 13.828, 12.774, 11.887, 11.133, 10.832, 10.483, 10.264, 9.914, 9.632, 9.309, 8.849, 8.482, 8.180, 7.814, 7.524, 7.214, 6.972, 6.696, 6.560, 6.564, 6.588, 6.572, 6.588, 6.580, 6.588, 6.588, 6.585},
    {14.988, 13.412, 12.369, 11.479, 10.726, 10.435, 10.078, 9.870, 9.515, 9.239, 8.910, 8.450, 8.083, 7.783, 7.417, 7.127, 6.816, 6.576, 6.543, 6.540, 6.535, 6.575, 6.546, 6.577, 6.558, 6.577, 6.577, 6.572},
    {14.515, 12.964, 11.930, 11.041, 10.284, 9.996, 9.639, 9.433, 9.079, 8.807, 8.477, 8.019, 7.654, 7.352, 6.989, 6.698, 6.544, 6.538, 6.535, 6.529, 6.526, 6.567, 6.523, 6.563, 6.532, 6.564, 6.565, 6.551}};
// shelves: the detector band is open on one side, the times depend on the frequency only (same frequency nodes)
constexpr double kAttackLs[kTFn] = {6.749, 6.754, 6.752, 6.753, 6.755, 6.759, 6.763, 6.999, 7.235, 7.493, 7.727, 7.960, 8.218, 8.451, 8.803, 9.176, 9.556, 9.901, 10.280, 10.625, 10.981, 11.116, 11.114, 11.117, 11.118, 11.119, 11.121, 11.124};
constexpr double kHoldLs[kTFn] = {15.160, 15.160, 15.160, 15.160, 15.160, 15.160, 15.160, 15.160, 15.160, 15.160, 15.157, 15.159, 15.160, 15.162, 15.165, 15.166, 15.169, 15.173, 15.172, 15.173, 15.174, 15.175, 15.174, 15.179, 15.183, 15.185, 15.187, 15.194};
constexpr double kAttackHs[kTFn] = {11.074, 10.818, 10.181, 9.671, 9.204, 8.771, 8.370, 8.035, 7.668, 7.112, 6.639, 6.191, 5.722, 5.318, 4.742, 4.171, 3.624, 3.152, 2.659, 2.229, 1.802, 1.396, 1.184, 1.162, 1.162, 1.162, 1.162, 1.162};
constexpr double kHoldHs[kTFn] = {15.087, 15.125, 15.186, 15.183, 15.185, 15.180, 15.181, 15.175, 15.177, 14.920, 14.411, 13.908, 13.355, 12.858, 12.112, 11.334, 10.550, 9.837, 9.058, 8.350, 7.622, 6.903, 6.529, 6.523, 6.523, 6.523, 6.523, 6.523};
double timeTable1(const double (&t)[kTFn], double f) {
    f = std::clamp(f, kTF[0], kTF[kTFn - 1]);
    int i = 0;
    while (i < kTFn - 2 && f > kTF[i + 1]) ++i;
    const double u = std::log(f / kTF[i]) / std::log(kTF[i + 1] / kTF[i]);
    return (1 - u) * t[i] + u * t[i + 1];
}
// timing 4: a tilt times like a narrower bell - bell Q against tilt Q (measured, log-interpolated)
double tiltTimesQ(double q) {
    // above Q 4 the equivalent Q grows about as 1.9 sqrt(Q) (measured 19.12 on tones and hits, 60 Hz - 4 kHz)
    constexpr int n = 22;
    constexpr double a[n] = {0.05, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.85, 1.0, 1.4, 2.0, 4.0, 5.0, 6.0, 8.0, 10.0, 12.0, 14.0, 16.0, 20.0, 28.0};
    constexpr double b[n] = {0.503, 0.675, 0.941, 1.123, 1.288, 1.449, 1.583, 1.695, 1.926, 2.003, 2.343, 2.823, 3.826, 4.27, 4.79, 5.51, 6.06, 6.45, 6.95, 7.4, 8.9, 11.0};
    if (g_tiltTq > 0) return g_tiltTq;
    if (q >= 40.0) return 13.3 * std::sqrt(q / 40.0);
    if (q >= a[n - 1]) return b[n - 1] * std::pow(13.3 / b[n - 1], std::log(q / a[n - 1]) / std::log(40.0 / a[n - 1]));
    int i = 0;
    while (i < n - 2 && q > a[i + 1]) ++i;
    const double t = std::log(std::max(q, 0.025) / a[i]) / std::log(a[i + 1] / a[i]);
    return b[i] * std::pow(b[i + 1] / b[i], t);
}
// timing 4: fast release, ms: follows the middle of the audible part of the band (27 Hz ... 20 kHz)
double fastRelease4(double f, double q, int kind) {
    const double h = 1 / (2 * q) + std::sqrt(1 + 1 / (4 * q * q));  // half width of the band as a frequency ratio
    const double lo = kind == 1 ? 27.0 : std::max(27.0, kind == 2 ? f / 0.75 : f / h);
    const double hi = kind == 2 ? 20000.0 : std::min(20000.0, kind == 1 ? 0.75 * f : f * h);
    return std::min(46.807 + 2602.1 / std::sqrt(lo * hi), 72.81);
}
// columns measured later (21.12: Q 0.2, 0.26, 0.35, 3, 5.5, 10, 14). The tilt's equivalent Q was measured through the coarser
// grid without them, so a tilt reads only the first columns: its times stay as measured.
constexpr bool kTQLate[kTQn] = {false, false, false, false, false, true, false, true, false, true, false, false, false, false,
                                false, false, false, false, false, false, false, true, false, true, false, true, true, false};
// bilinear in log(f), log(Q)
double timeTable(const double (&t)[kTFn][kTQn], double f, double q, bool coarse = false) {
    f = std::clamp(f, kTF[0], kTF[kTFn - 1]); q = std::clamp(q, kTQ[0], kTQ[kTQn - 1]);
    int i = 0, j = 0;
    while (i < kTFn - 2 && f > kTF[i + 1]) ++i;
    while (j < kTQn - 2 && q > kTQ[j + 1]) ++j;
    int j1 = j + 1;
    if (coarse) {
        while (kTQLate[j]) --j;   // the first and last columns are never late
        while (kTQLate[j1]) ++j1;
    }
    const double u = std::log(f / kTF[i]) / std::log(kTF[i + 1] / kTF[i]), v = std::log(q / kTQ[j]) / std::log(kTQ[j1] / kTQ[j]);
    return (1 - u) * ((1 - v) * t[i][j] + v * t[i][j1]) + u * ((1 - v) * t[i + 1][j] + v * t[i + 1][j1]);
}
constexpr double kKneeCentre = -0.033;
// Auto threshold (measured): peak tracker of the detector level, floor -40 dB, falling 1.87 dB/s; threshold = tracker - |range|
constexpr double kTrackFloor = -40.0, kTrackFallDbPerS = 1.87;
constexpr double kTrackFloorAmp = 0.01, kTrackReleaseMs = 4368.1;  // timing 4: amplitude follower

double coef(double ms, double fs) { return 1.0 - std::exp(-1.0 / (ms * fs / 1000.0)); }
void lookup(double q, double& qd, double& gd) {
    q = std::clamp(q, kQ[0], kQ[kQn - 1]);
    int i = 0;
    while (i < kQn - 2 && q > kQ[i + 1]) ++i;
    const double t = (std::log(q) - std::log(kQ[i])) / (std::log(kQ[i + 1]) - std::log(kQ[i]));
    qd = std::exp(std::log(kQd[i]) + t * (std::log(kQd[i + 1]) - std::log(kQd[i])));
    gd = kGd[i] + t * (kGd[i + 1] - kGd[i]);
}
}  // namespace
double bellAttackMs(double f, double q, bool coarse) { return timeTable(kAttackMs, f, q, coarse); }

// timing 4: knee width = 3 + 0.14 r^2 / 3 + extra; the extra (0 ... 15 dB) is 3 dB per octave of the band's width, each side
// of the band limited (28.25 Hz below, 10.5 kHz above)
double kneeExtra4(double f, double q, int kind) {
    f = std::max(f, 1.0);
    if (kind == 1) return std::clamp(2.9957 * std::log2(f / 160.4), 0.0, 15.0);
    if (kind == 2) return std::clamp(2.9957 * std::log2(3743.0 / f), 0.0, 15.0);
    q = std::clamp(q, 0.025, 40.0);
    const double s = 2.9975 * std::log2(1 / (q * q) + 0.235) + 0.0113;
    return std::clamp(std::min(s / 2, 2.9975 * std::log2(f / 28.25)) + std::min(s / 2, 2.9975 * std::log2(10527.0 / f)), 0.0, 15.0);
}
constexpr double kKneeCentre4 = 0.0;
double kneeWidth4(double r, double extra) { return 3.0 + 0.14 / 3 * r * r + extra; }

DynTiming& dynTiming() { return g_timing; }
double g_levelOverride = 1e9, g_kneeOverride = 1e9;  // measurement hooks: level offset and extra knee width instead of the tables
double g_trackShiftDb = 0;  // measurement hook (render library only): shift of the Auto threshold, dB
double g_qdCap = 7.0710678;
double g_attackScale = 1, g_holdScale = 1;  // measurement hooks (render library only): attack and hold times scaled  // measurement hook (render library only): the cap of the detector Q (timing 4)

double dynKnee(double x, double range, double extraWidth) {
    const double r = std::abs(range);
    const double w = std::max(0.5, 3.93 + 0.046667 * r * r + extraWidth);  // knee width grows with the range, plus a band-dependent part (measured)
    x -= kKneeCentre;
    double y;
    if (x <= -w / 2) y = 0;
    else if (x >= w / 2) y = x;
    else y = (x + w / 2) * (x + w / 2) / (2 * w);
    return std::min(y, r);
}

double manualCurve(double x, double ratio, double kneeDb, double range) {
    const double slope = 1.0 - 1.0 / std::max(ratio, 1.0);
    const double k = std::max(kneeDb, 0.0);
    double y;
    if (k > 0 && std::abs(x) < k / 2) y = slope * (x + k / 2) * (x + k / 2) / (2 * k);
    else y = x > 0 ? slope * x : 0.0;
    return std::min(y, std::abs(range));
}

const DynTiming& DynDetector::timing() const { return set_ == 1 ? kTiming1 : set_ == 2 ? kTiming2 : set_ == 3 ? kTiming3 : g_timing; }
void DynDetector::prepare(double fs) {
    fs_ = fs;
    pkCap_ = 16;  // power of two above one period of the lowest band frequency (10 Hz) plus margin
    while (pkCap_ < int(fs / 10.0) + 8) pkCap_ *= 2;
    pkVal_.assign(size_t(pkCap_), 0.0);
    pkIdx_.assign(size_t(pkCap_), 0);
    bandSet_ = false;
    trackRel_ = 1 - std::exp(-1000.0 / (kTrackReleaseMs * fs));
    trackFall_ = kTrackFallDbPerS / fs;
    trackDecay_ = std::pow(10.0, -trackFall_ / 10);
    updateTiming();
    reset();
}

void DynDetector::reset() {
    za_ = {}; zb_ = {};
    std::memset(wi1_, 0, sizeof wi1_); std::memset(wi2_, 0, sizeof wi2_);
    std::memset(wq1_, 0, sizeof wq1_); std::memset(wq2_, 0, sizeof wq2_); pd_[0] = pd_[1] = 0;
    pkHead_ = pkCount_ = 0; pkN_ = 0; pkLastMx_ = -1;
    pow_ = 0; lev_ = -300; gr_ = 0; grf_ = 0; grs_ = 0; grt_ = 0; track_ = kTrackFloor; trackA_ = kTrackFloorAmp; trackP_ = std::pow(10.0, kTrackFloor / 10);
}

void DynDetector::setBand(double freq, double q, int kind) {
    // called on every redesign of the band: skip the work when frequency and Q did not move (exact compare is intended)
    if (bandSet_ && kind == kind_ && std::memcmp(&freq, &freq_, sizeof freq) == 0 && std::memcmp(&q, &q_, sizeof q) == 0) return;
    bandSet_ = true; kind_ = kind;
    double qd, gd;
    lookup(q, qd, gd);
    // timing 4: the high shelf's detector stays at or below 10 kHz
    const double w0 = 2 * kPi * std::min(set_ >= 4 && kind == 2 ? std::min(freq, 10000.0) : freq, 0.49 * fs_) / fs_;
    // timing 4: the detector Q is 0.75 sqrt(2) Q, at most 5 sqrt(2), narrowing toward Nyquist like (w0/2) / tan(w0/2)
    if (set_ >= 4) qd = std::min(1.0606602 * q, g_qdCap) * (kind == 0 || kind == 3 ? (w0 / 2) / std::tan(w0 / 2) : 1.0);
    const double al = std::sin(w0) / (2 * qd);
    b0_ = al / (1 + al);
    a1_ = -2 * std::cos(w0) / (1 + al);
    a2_ = (1 - al) / (1 + al);
    if (kind == 1) { lb0_ = (1 - std::cos(w0)) / 2 / (1 + al); lb1_ = 2 * lb0_; }
    if (kind == 2) { lb0_ = (1 + std::cos(w0)) / 2 / (1 + al); lb1_ = -2 * lb0_; }
    (void)gd;  // the old level offset is replaced by the measured knee width and level tables
    offsetDb_ = table2(kLevelG, q, freq);
    pkLastMx_ = -1;  // the cached peak level carries the offset
    kneeExtra_ = table2(kKneeW, q, freq);
    if (set_ >= 4) { offsetDb_ = 0; kneeExtra_ = kneeExtra4(freq, kind == 3 ? (g_tiltTqKnee > 0 ? g_tiltTqKnee : tiltTimesQ(q)) : q, kind); }
    if (g_levelOverride < 1e8) offsetDb_ = g_levelOverride;
    if (g_kneeOverride < 1e8) kneeExtra_ = g_kneeOverride;
    freq_ = freq; qd_ = qd; q_ = q;

    updateTiming();
}

void DynDetector::updateTiming() {
    const double per = 1000.0 / std::max(freq_, 1.0);            // one period, ms
    const double tbp = qd_ * per / kPi;                          // detector band-pass envelope time constant, ms
    const DynTiming& t = timing();
    peak_ = t.peakEnv;
    pkWin_ = std::clamp(int(std::lround(std::max((t.pkPeriods > 0 ? t.pkPeriods : 0.5) / std::max(freq_, 1.0), (t.pkPeriods > 0 ? t.pkMinMs : 0.7) / 1000.0) * fs_)), 1, std::max(1, pkCap_ - 2));
    const double ta = t.attA + t.attB * per - t.attK * tbp;
    ca_ = peak_ ? 1.0 : ta > 1e-3 ? coef(ta, fs_) : 1.0;
    cr_ = peak_ ? 1.0 : coef(std::max(t.relR0 + t.relR1 * per, 1.0), fs_);
    cgr_ = coef(std::max(t.gainReleaseMs, 1.0), fs_);
    csa_ = t.slowAttackMs > 1e-3 ? coef(t.slowAttackMs, fs_) : 0.0;
    csr_ = coef(std::max(t.slowReleaseMs, 1.0), fs_);
    const bool tables = t.targetReleaseMs > 0 && t.timeTables;
    const double tq = kind_ == 3 ? tiltTimesQ(q_) : q_;  // Q that sets the times
    cgt_ = t.targetReleaseMs > 1e-3 ? coef(g_holdScale * (tables ? (kind_ == 1 ? timeTable1(kHoldLs, freq_) : kind_ == 2 ? timeTable1(kHoldHs, freq_) : timeTable(kHoldMs, freq_, kind_ == 3 ? tq * g_tqMulH : tq, kind_ == 3)) : t.targetReleaseMs), fs_) : 1.0;
    if (tables) cgr_ = coef(fastRelease4(std::max(freq_, 1.0), std::max(kind_ == 3 ? tq * g_tqMulR : tq, 0.01), kind_), fs_);
    double lag = t.gainAttackMs;
    if (t.lagC0 != 0) {
        const double lf = std::log2(std::max(freq_, 1.0) / 1000.0);
        const double sq = std::clamp(std::log2(std::max(q_, 1e-3)), -1.0, 1.0);
        lag = std::exp(t.lagC0 + t.lagC1 * lf + t.lagC2 * sq + t.lagC3 * sq * lf);
    }
    if (peak_) {
        const double L = std::clamp(std::log2(std::max(freq_, 1.0) / 1000.0), -6.7, 4.5);
        const double S = std::clamp(std::log2(std::max(q_, 1e-3)), -2.0, 2.0);
        lag = std::exp(t.tauC[0] + t.tauC[1] * L + t.tauC[2] * L * L + t.tauC[3] * S + t.tauC[4] * S * L + t.tauC[5] * S * S);
    }
    if (tables) lag = kind_ == 1 ? timeTable1(kAttackLs, freq_) : kind_ == 2 ? timeTable1(kAttackHs, freq_) : timeTable(kAttackMs, freq_, kind_ == 3 ? tq * g_tqMulA : tq, kind_ == 3);
    lag *= g_attackScale;
    cga_ = lag > 1e-3 ? coef(lag, fs_) : 1.0;
    const double tp = t.powP0 + t.powP1 * per;
    cp_ = tp > 1e-3 ? coef(tp, fs_) : 1.0;
}


// 10*log10(p) for p > 0: exponent from the bits, mantissa by the atanh series (error below 1e-9 dB)
inline double powDb(double p) {
    std::uint64_t u;
    std::memcpy(&u, &p, sizeof u);
    int e = int((u >> 52) & 0x7ff) - 1023;
    u = (u & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;
    double m;
    std::memcpy(&m, &u, sizeof m);
    const bool up = m > 1.4142135623730951;
    m = up ? m * 0.5 : m; e = up ? e + 1 : e;
    const double t = (m - 1) / (m + 1), t2 = t * t;
    const double ln = 2 * t * (1 + t2 * (1.0 / 3 + t2 * (1.0 / 5 + t2 * (1.0 / 7 + t2 * (1.0 / 9 + t2 * (1.0 / 11 + t2 / 13))))));
    return (e * 0.6931471805599453 + ln) * 4.342944819032518;  // 10 / ln 10
}

double DynDetector::process(const double* a, const double* b, int n, const DynParams& p, double* trace) {
    const double r = std::abs(p.range);
    double ca = ca_, cr = cr_, cg = cgr_;
    if (p.manual) {
        if (p.attackMs != mAttack_) { mAttack_ = p.attackMs; mca_ = coef(std::max(p.attackMs, 0.01), fs_); }
        if (p.releaseMs != mRelease_) { mRelease_ = p.releaseMs; mcr_ = coef(std::max(p.releaseMs, 1.0), fs_); }
        ca = mca_; cr = mcr_; cg = 1.0;
    }
    // band-pass (b1 = 0, b2 = -b0) and the quadrature pair on both channels at once (two-lane vectors)
    const V2 b0 = splat(b0_), a1 = splat(a1_), a2 = splat(a2_);
    V2 x1 = {za_[0], zb_[0]}, x2 = {za_[1], zb_[1]}, y1 = {za_[2], zb_[2]}, y2s = {za_[3], zb_[3]};
    V2 wi1[4], wi2[4], wq1[4], wq2[4], ci[4], cq[4];
    for (int k = 0; k < 4; ++k) {
        wi1[k] = V2{wi1_[k][0], wi1_[k][1]}; wi2[k] = V2{wi2_[k][0], wi2_[k][1]};
        wq1[k] = V2{wq1_[k][0], wq1_[k][1]}; wq2[k] = V2{wq2_[k][0], wq2_[k][1]};
        ci[k] = splat(kPairI[k]); cq[k] = splat(kPairQ[k]);
    }
    V2 pd = {pd_[0], pd_[1]};
    const bool stereo = b != nullptr;
    const bool autoThr = p.autoThreshold;
    const double offP = std::pow(10.0, offsetDb_ / 10), floorP = std::pow(10.0, kTrackFloor / 10);
    double pow = pow_, lev = lev_, track = track_, trackP = trackP_, trackA = trackA_;
    double gr = gr_, grf = grf_, grs = grs_, grt = grt_;
    const bool held = timing().targetReleaseMs > 0 && !p.manual;  // Manual keeps the windowed level (its own times need a steady one)
    constexpr int kChunk = 64;
    double lvl[kChunk], pk[kChunk], tgt[kChunk];
    // one sample through band-pass and pair; w2 holds w[n-2] on entry and receives the new w (the caller swaps roles)
    const bool raw = p.external;   // side chain (measured): no band filter, the detector hears the side chain as it is
    auto step = [&](V2 in, V2* w1, V2* w2, V2* v1, V2* v2, double& e, double& yy) {
        const V2 y = raw ? in : b0 * (in - x2) - a1 * y1 - a2 * y2s;
        x2 = x1; x1 = in; y2s = y1; y1 = y;
        V2 vi = y, vq = y;
        for (int k = 0; k < 4; ++k) {
            const V2 wi = vi + ci[k] * w2[k], wq = vq + cq[k] * v2[k];
            vi = ci[k] * wi - w2[k]; vq = cq[k] * wq - v2[k];
            w2[k] = wi; v2[k] = wq;
        }
        (void)w1; (void)v1;
        const V2 pw = (pd * pd + vq * vq) * splat(0.5);
        pd = vi;
        const V2 sq = y * y;
        e = stereo ? std::max(pw[0], pw[1]) : pw[0];
        yy = stereo ? std::max(sq[0], sq[1]) : sq[0];
    };
    for (int i0 = 0; i0 < n; i0 += kChunk) {
        const int m = std::min(kChunk, n - i0);
        // phase 1: band-pass, quadrature envelope and level in dB (independent per sample, so the chains overlap)
        int j = 0;
        if (peak_) {
            // band-pass only; level = largest output power (of both channels) over the window
            double* const qv = pkVal_.data(); long long* const qi = pkIdx_.data(); const int mask = pkCap_ - 1;
            // pass 1: the band-pass recursion alone (kept tight); pk holds the larger output power of the two channels
            if (raw)
                for (int jj = 0; jj < m; ++jj) {
                    const double u = a[i0 + jj], v = stereo ? b[i0 + jj] : 0.0;
                    pk[jj] = std::max(u * u, v * v);
                }
            else if ((kind_ == 1 || kind_ == 2) && set_ >= 4) {
                const V2 c0 = splat(lb0_), c1 = splat(lb1_);
                for (int jj = 0; jj < m; ++jj) {
                    const V2 in{a[i0 + jj], stereo ? b[i0 + jj] : 0.0};
                    const V2 y = c0 * (in + x2) + c1 * x1 - a1 * y1 - a2 * y2s;
                    x2 = x1; x1 = in; y2s = y1; y1 = y;
                    const V2 sq = y * y;
                    pk[jj] = std::max(sq[0], sq[1]);
                }
            } else if (stereo)
                for (int jj = 0; jj < m; ++jj) {
                    const V2 in{a[i0 + jj], b[i0 + jj]};
                    const V2 y = b0 * (in - x2) - a1 * y1 - a2 * y2s;
                    x2 = x1; x1 = in; y2s = y1; y1 = y;
                    const V2 sq = y * y;
                    pk[jj] = std::max(sq[0], sq[1]);
                }
            else
                for (int jj = 0; jj < m; ++jj) {
                    const V2 in{a[i0 + jj], 0.0};
                    const V2 y = b0 * (in - x2) - a1 * y1 - a2 * y2s;
                    x2 = x1; x1 = in; y2s = y1; y1 = y;
                    pk[jj] = y[0] * y[0];
                }
            if (held) {
                // timing 4: the instantaneous power itself; the level, the threshold and the curve run as separate tight loops
                if (autoThr) {
                    // the threshold rides |range| below an amplitude follower: up at once, down toward the present value
                    const double rp = std::pow(10.0, (r - g_trackShiftDb) / 10);
                    for (int jj = 0; jj < m; ++jj) {
                        const double y = std::sqrt(pk[jj]);
                        trackA = y > trackA ? y : trackA + trackRel_ * (y - trackA);
                        trackA = std::max(trackA, kTrackFloorAmp);
                        lvl[jj] = pk[jj] * rp / (trackA * trackA);
                    }
                    for (int jj = 0; jj < m; ++jj) lvl[jj] = powDb(lvl[jj] + 1e-30);
                } else
                    for (int jj = 0; jj < m; ++jj) lvl[jj] = powDb(pk[jj] + 1e-30);
                const double add = offsetDb_ - (autoThr ? 0.0 : kKneeCentre4 + p.threshold);
                const double w = kneeWidth4(r, kneeExtra_), h = w / 2, iw = 1 / (2 * w);
                for (int jj = 0; jj < m; ++jj) {
                    // the curve of dynKnee without branches: (x + w/2)^2 / 2w inside the knee, x above it, at most r
                    const double x = lvl[jj] + add, c = std::min(std::max(x + h, 0.0), w);
                    tgt[jj] = std::min(c * c * iw + std::max(x - h, 0.0), r);
                }
                for (int jj = 0; jj < m; ++jj) {
                    const double t = tgt[jj];
                    grt = t >= grt ? t : grt + cgt_ * (t - grt);
                    grs += (grt > grs ? csa_ : csr_) * (grt - grs);
                    const double goal = std::max(grt, grs);
                    grf += (goal > grf ? cga_ : cg) * (goal - grf);
                    tgt[jj] = grf;
                }
                if (trace) for (int jj = 0; jj < m; ++jj) trace[i0 + jj] = p.range < 0 ? -tgt[jj] : tgt[jj];
                gr = grf; lev = lvl[m - 1]; pkCount_ = 0; pkLastMx_ = -1;
                continue;
            }
            // pass 2: sliding maximum (monotonic queue: smaller values leave from the back, expired ones from the front)
            for (; j < m; ++j) {
                const double v = pk[j];
                while (pkCount_ > 0 && qv[(pkHead_ + pkCount_ - 1) & mask] <= v) --pkCount_;
                const int slot = (pkHead_ + pkCount_) & mask;
                qv[slot] = v; qi[slot] = pkN_; ++pkCount_;
                while (qi[pkHead_] <= pkN_ - pkWin_) { pkHead_ = (pkHead_ + 1) & mask; --pkCount_; }
                ++pkN_;
                const double mx = qv[pkHead_];
                if (mx != pkLastMx_) { pkLastMx_ = mx; pkLastDb_ = powDb(mx + 1e-30) + offsetDb_; }  // the logarithm only when the peak changes
                lvl[j] = pkLastDb_;
            }
        }
        auto level = [&](int jj, double e, double yy) {
            pow += cp_ * (e - pow);
            lvl[jj] = powDb(2 * pow + 1e-30) + offsetDb_;
            pk[jj] = yy;
        };
        for (; j + 1 < m; j += 2) {
            const int i = i0 + j;
            double e0, e1, q0, q1;
            step(V2{a[i], stereo ? b[i] : 0.0}, wi1, wi2, wq1, wq2, e0, q0);      // writes w[n] into the w[n-2] slots
            step(V2{a[i + 1], stereo ? b[i + 1] : 0.0}, wi2, wi1, wq2, wq1, e1, q1);
            level(j, e0, q0); level(j + 1, e1, q1);
        }
        if (j < m) {  // odd tail: one step, then shift so that w1 holds w[n-1] again
            const int i = i0 + j;
            double e0, q0;
            for (int k = 0; k < 4; ++k) { std::swap(wi1[k], wi2[k]); std::swap(wq1[k], wq2[k]); }
            step(V2{a[i], stereo ? b[i] : 0.0}, wi2, wi1, wq2, wq1, e0, q0);
            level(j, e0, q0);
        }
        // phase 2: level smoothing, threshold, curve and gain paths
        for (int j = 0; j < m; ++j) {
            const double l = lvl[j];
            lev += (l > lev ? ca : cr) * (l - lev);
            double thr = p.threshold;
            if (autoThr) {
                // peak tracker of the band-pass signal itself: instant rise, fixed fall in dB, floor (kept as power; dB only on new peaks)
                const double src = pk[j] * offP, dec = trackP * trackDecay_;
                if (src > dec) { trackP = src; track = powDb(src + 1e-30); }
                else { trackP = dec; track -= trackFall_; }
                if (trackP < floorP) { trackP = floorP; track = kTrackFloor; }
                thr = track - r + g_trackShiftDb;
            }
            const double x = lev - thr;
            const double target = r <= 0 ? 0.0 : p.manual ? manualCurve(x, p.ratio, p.kneeDb, r) : dynKnee(x, r, kneeExtra_);
            if (p.manual) {
                gr = target > gr ? target : gr + cg * (target - gr);
                grf = gr; grt = gr; grs = std::min(grs, gr);  // switching back to Auto continues from here (no click)
            } else if (csa_ > 0 && timing().slowSeries) {
                grs += (target > grs ? csa_ : csr_) * (target - grs);
                const double floor = std::max(target, grs);
                grf += (target > grf ? cga_ : cg) * (floor - grf);
                gr = grf;
            } else {
                grf += (target > grf ? cga_ : cg) * (target - grf);
                if (csa_ > 0) {
                    grs += (grf > grs ? csa_ : csr_) * (grf - grs);
                    gr = std::max(grf, grs);
                } else {
                    gr = grf;
                }
            }
        }
    }
    // denormal guard, then store the states
    auto fl = [](double v) { return std::abs(v) < 1e-30 ? 0.0 : v; };
    za_ = {fl(x1[0]), fl(x2[0]), fl(y1[0]), fl(y2s[0])}; zb_ = {fl(x1[1]), fl(x2[1]), fl(y1[1]), fl(y2s[1])};
    for (int k = 0; k < 4; ++k)
        for (int c = 0; c < 2; ++c) {
            wi1_[k][c] = fl(wi1[k][c]); wi2_[k][c] = fl(wi2[k][c]); wq1_[k][c] = fl(wq1[k][c]); wq2_[k][c] = fl(wq2[k][c]);
        }
    pd_[0] = fl(pd[0]); pd_[1] = fl(pd[1]);
    pow = fl(pow);
    pow_ = pow; lev_ = lev; track_ = track; trackP_ = trackP; trackA_ = trackA;
    gr_ = gr; grf_ = grf; grs_ = grs; grt_ = grt;
    return p.range < 0 ? -gr_ : gr_;
}

}  // namespace deq
