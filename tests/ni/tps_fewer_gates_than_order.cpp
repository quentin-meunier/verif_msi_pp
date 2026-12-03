#include "verif_msi_pp.hpp"


int main() {
    // With glitches, the probe on the last xor gate gives the 3 shares of x. After the removal
    // of the included probes, this is the only gate to verify, i.e. fewer gates than the
    // verification order (2): the tuple made of this gate alone must be checked
    // (no tuple was checked before)
    Node & x = symbol("x", 'S', 1);
    std::vector<Node *> xs = getPseudoShares(x, 3);
    HWElement & x0 = inputGate(*xs[0]);
    HWElement & x1 = inputGate(*xs[1]);
    HWElement & x2 = inputGate(*xs[2]);
    HWElement & z = xorGate(xorGate(x0, x1), x2);
    std::vector<HWElement *> outputs = {&z};

    int32_t nbCheck = 0;
    int32_t nbLeakTps = checkSecurity(2, true, TPS, outputs, false, &nbCheck, false);

    // Same circuit with real shares, for NI
    Node & y = symbol("y", 'S', 1);
    std::vector<Node *> ys = getRealShares(y, 3);
    HWElement & y0 = inputGate(*ys[0]);
    HWElement & y1 = inputGate(*ys[1]);
    HWElement & y2 = inputGate(*ys[2]);
    HWElement & t = xorGate(xorGate(y0, y1), y2);
    std::vector<HWElement *> outputsNi = {&t};
    int32_t nbLeakNi = checkSecurity(2, true, NI, outputsNi, false, &nbCheck, false);

    if (nbLeakTps == 1 && nbLeakNi == 1) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO " << nbLeakTps << " " << nbLeakNi << std::endl;
    }

    return 0;
}
