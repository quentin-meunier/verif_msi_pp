#include "verif_msi_pp.hpp"


int main() {
    // Constant shift amounts that do not fit in an int32_t (bit 31 set):
    // the result must be the same as shifting by more than the width
    Node & x = Const(0x80000005ULL, 32);
    Node & sh = Const(0x80000005ULL, 32);
    Node & r0 = x << sh;
    Node & r1 = x >> sh;
    Node & r2 = LShR(x, sh);

    // 72-bit value, so that the multi-limb code is used
    uint64_t v[2] = {0x1ULL, 0x80ULL};
    Node & y = Const(v, 2, 72);
    Node & r3 = y >> sh;
    Node & r4 = LShR(y, sh);

    // Symbolic value: the shift node must be built, and evaluate to 0
    Node & a = symbol("a", 'P', 32);
    Node & r5 = LShR(a, sh);
    std::map<Node *, Node *> m;
    m[&a] = &Const(0xFFFFFFFFULL, 32);
    Node & r6 = getExpValue(r5, m);

    bool ok = r0.cst[0] == 0 && r1.cst[0] == 0xFFFFFFFFULL && r2.cst[0] == 0;
    ok = ok && r3.cst[0] == 0xFFFFFFFFFFFFFFFFULL && r3.cst[1] == 0xFFULL;
    ok = ok && r4.cst[0] == 0 && r4.cst[1] == 0;
    ok = ok && r6.cst[0] == 0;

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
