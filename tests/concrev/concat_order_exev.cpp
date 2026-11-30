#include "verif_msi_pp.hpp"


int main() {
    // Bit order of Concat in the exhaustive evaluation (FastCircuit): the counterexample
    // values returned must be those of getExpValue for the same inputs
    Node & a = symbol("a", 'P', 1);
    Node & b = symbol("b", 'P', 1);
    Node & e0 = Concat(a, b);
    Node & e1 = Concat(b, a);

    std::map<Node *, Node *> res;
    uint64_t v0;
    uint64_t v1;
    bool eq = compareExpsWithExev(e0, e1, res, &v0, &v1);

    if (!eq && getExpValue(e0, res).cst[0] == v0 && getExpValue(e1, res).cst[0] == v1) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
