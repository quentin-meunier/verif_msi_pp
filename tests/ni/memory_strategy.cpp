#include "verif_msi_pp.hpp"


// HPC2-like xor/and gadget on 2 shares, verified for PINI at order 1 with glitches
static int32_t checkGadget() {
    Node & x = symbol("x", 'S', 1);
    Node & y = symbol("y", 'S', 1);
    std::vector<Node *> vx = getRealShares(x, 2);
    std::vector<Node *> vy = getRealShares(y, 2);
    HWElement & x0 = inputGate(*vx[0]);
    HWElement & x1 = inputGate(*vx[1]);
    HWElement & y0 = inputGate(*vy[0]);
    HWElement & y1 = inputGate(*vy[1]);
    HWElement & r = Register(inputGate(symbol("r", 'M', 1)));
    HWElement & z0 = xorGate(Register(andGate(x0, y0)), Register(xorGate(Register(andGate(x0, Register(y1))), r)));
    HWElement & z1 = xorGate(Register(andGate(x1, y1)), Register(xorGate(Register(andGate(x1, Register(y0))), r)));
    std::vector<HWElement *> outputs = {&z0, &z1};
    int32_t nbCheck = 0;
    return checkSecurity(1, true, PINI, outputs, false, &nbCheck, false);
}


int main() {
    // The same gadget gives the same result with both memory strategies; with DELETE_NODES,
    // the temporary nodes are deleted after the verification
    int32_t leakKeep = checkGadget();
    size_t nbOpNodesKeep = ctx().opNodes.size();

    Context * other = new Context();
    Context * prev = setContext(other);
    setMemoryStrategy(DELETE_NODES);
    int32_t leakDelete = checkGadget();
    bool ok = ctx().memoryStrategy == DELETE_NODES && ctx().toDelete.empty();
    ok = ok && ctx().opNodes.size() < nbOpNodesKeep;
    setContext(prev);
    delete other;

    ok = ok && leakKeep == leakDelete && ctx().memoryStrategy == KEEP_NODES;

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO " << leakKeep << " " << leakDelete << " " << nbOpNodesKeep << std::endl;
    }

    return 0;
}
