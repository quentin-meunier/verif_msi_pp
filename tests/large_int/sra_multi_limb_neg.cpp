#include "verif_msi_pp.hpp"


int main() {
    // Arithmetic shift right of a negative multi-limb constant (72 bits, bit 71 set):
    // the sign bits must be propagated into the lower limb
    uint64_t v[2] = {0x0ULL, 0x80ULL};
    Node & c = Const(v, 2, 72);
    Node & r = c >> 10;

    if (r.cst[0] == 0xE000000000000000ULL && r.cst[1] == 0xFFULL) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
