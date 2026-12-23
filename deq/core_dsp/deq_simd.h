// deq — two-lane vector of doubles (both channels side by side). One SIMD register where the compiler offers vector
// extensions, a plain struct elsewhere; the arithmetic is the same either way.
#pragma once

namespace deq {
#if defined(__GNUC__) || defined(__clang__)
typedef double V2 __attribute__((vector_size(16)));
#else
struct V2 {
    double v[2];
    double operator[](int i) const { return v[i]; }
    double& operator[](int i) { return v[i]; }
    friend V2 operator+(V2 a, V2 b) { return {a.v[0] + b.v[0], a.v[1] + b.v[1]}; }
    friend V2 operator-(V2 a, V2 b) { return {a.v[0] - b.v[0], a.v[1] - b.v[1]}; }
    friend V2 operator*(V2 a, V2 b) { return {a.v[0] * b.v[0], a.v[1] * b.v[1]}; }
};
#endif
inline V2 splat(double x) { return V2{x, x}; }
}  // namespace deq
