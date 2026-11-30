#include "verif_msi_pp.hpp"


int main() {
    // getExpValue on GPow, GLog and GExp, through the FastCircuit path (8 bits) and through
    // the recursive path (expression wider than 64 bits), compared to the constant folding
    Node & a = symbol("a", 'P', 8);
    Node & b = symbol("b", 'P', 8);
    Node & e = GPow(a, b) ^ GLog(a) ^ GMul(GExp(b), a);
    Node & wide = Concat(e, Const(0x123456789ABCDEFULL, 64));

    bool ok = true;
    for (uint64_t va = 0; va < 256; va += 7) {
        for (uint64_t vb = 0; vb < 256; vb += 5) {
            std::map<Node *, Node *> m;
            m[&a] = &Const(va, 8);
            m[&b] = &Const(vb, 8);
            uint64_t expected = gpowInt(va, vb) ^ glogInt(va) ^ gmulInt(gexpInt(vb), va);
            Node & v = getExpValue(e, m);
            Node & vw = getExpValue(wide, m);
            ok = ok && v.nature == CONST && v.cst[0] == expected;
            ok = ok && vw.nature == CONST && vw.cst[1] == expected && vw.cst[0] == 0x123456789ABCDEFULL;
        }
    }

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
