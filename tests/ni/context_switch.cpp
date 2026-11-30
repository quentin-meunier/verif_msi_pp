#include "verif_msi_pp.hpp"


// Builds a 2-share xor gadget on the secret named "k" (of the given width) and returns
// the number of leakages found at order 1
static int32_t checkXor(int32_t width) {
    Node & k = symbol("k", 'S', width);
    Node & m = symbol("m", 'M', width);
    std::vector<Node *> shares = getRealShares(k, 2);
    HWElement & g0 = inputGate(*shares[0]);
    HWElement & g1 = inputGate(*shares[1]);
    HWElement & gm = inputGate(m);
    std::vector<HWElement *> outputs = {&xorGate(g0, gm), &xorGate(g1, gm)};
    int32_t nbCheck = 0;
    return checkSecurity(1, false, NI, outputs, false, &nbCheck, false);
}


int main() {
    // Two contexts are independent: the same names can be used with different widths,
    // and switching back to the first context finds its nodes again
    bool ok = checkXor(8) == 0;
    Node & k8 = getSymbolByName("k");
    int32_t nbNodes = ctx().nodeNum;

    Context * other = new Context();
    Context * prev = setContext(other);
    ok = ok && ctx().nodeNum == 0 && ctx().symb2node.empty();
    ok = ok && checkXor(4) == 0;
    ok = ok && getSymbolByName("k").width == 4;
    setContext(prev);
    delete other;

    ok = ok && &getSymbolByName("k") == &k8 && k8.width == 8;
    ok = ok && ctx().nodeNum == nbNodes;

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
