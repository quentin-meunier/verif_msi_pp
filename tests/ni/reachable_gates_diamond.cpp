#include "verif_msi_pp.hpp"


namespace vmsi {
void getReachableGates(HWElement * g, std::set<HWElement *> & rg);
}


int main() {
    // Each gate uses the previous one twice: the traversal must stop on gates already
    // visited, otherwise it is exponential in the depth (2^40 visits here, test timeout)
    Node & x = symbol("x", 'P', 8);
    HWElement * g = &inputGate(x);
    for (int32_t n = 0; n < 40; n += 1) {
        g = &xorGate(*g, *g);
    }
    std::set<HWElement *> rg;
    vmsi::getReachableGates(g, rg);

    if (rg.size() == 41) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
