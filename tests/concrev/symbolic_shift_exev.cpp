#include "verif_msi_pp.hpp"


int main() {
    // Symbolic shift amounts (possibly >= width) in the exhaustive evaluation
    Node & x = symbol("x", 'P', 8);
    Node & s = symbol("s", 'P', 8);

    bool r0 = compareExpsWithExev(x << s, x << s);
    bool r1 = compareExpsWithExev(x >> s, x >> s);
    // x << s and x << (s & 7) differ for s >= 8
    bool r2 = compareExpsWithExev(x << s, x << (s & constant(7, 8)));

    // Shift amounts >= 64: the result must not depend on the amount modulo 64
    // (shifting a 64-bit value by 64 or more is undefined in C++, and gives
    // x << (amount % 64) on x86)
    Node & big = s | constant(0x40, 8);
    bool r3 = compareExpsWithExev(x << big, constant(0, 8));
    bool r4 = compareExpsWithExev(LShR(x, big), constant(0, 8));
    bool r5 = compareExpsWithExev(x >> big, x >> constant(7, 8));

    if (r0 && r1 && !r2 && r3 && r4 && r5) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO " << r0 << r1 << r2 << r3 << r4 << r5 << std::endl;
    }

    return 0;
}
