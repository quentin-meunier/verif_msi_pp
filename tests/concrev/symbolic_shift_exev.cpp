#include "verif_msi_pp.hpp"


int main() {
    // Symbolic shift amounts (possibly >= width) in the exhaustive evaluation
    Node & x = symbol("x", 'P', 8);
    Node & s = symbol("s", 'P', 8);

    bool r0 = compareExpsWithExev(x << s, x << s);
    bool r1 = compareExpsWithExev(x >> s, x >> s);
    // x << s and x << (s & 7) differ for s >= 8
    bool r2 = compareExpsWithExev(x << s, x << (s & constant(7, 8)));

    if (r0 && r1 && !r2) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
