// Reads lines "shape slope freq gain q fs" from stdin, prints the designed biquads (for cross-checks against a reference).
#include "deq_design.h"
#include <cstdio>
int main() {
    int shape, slope; double f, g, q, fs;
    while (std::scanf("%d %d %lf %lf %lf %lf", &shape, &slope, &f, &g, &q, &fs) == 6) {
        deq::BandSettings s{deq::Shape(shape), deq::Slope(slope), f, g, q};
        deq::Design d = deq::design(s, fs);
        std::printf("%d", d.n);
        for (int i = 0; i < d.n; ++i) {
            const auto& b = d.sec[size_t(i)];
            std::printf(" %.17g %.17g %.17g %.17g %.17g", b.b0, b.b1, b.b2, b.a1, b.a2);
        }
        std::printf("\n");
    }
}
