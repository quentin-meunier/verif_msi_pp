#include "verif_msi_pp.hpp"


int main() {
    // opini must not modify the set of output indexes of the caller
    Node & k = symbol("k", 'S', 8);
    std::vector<Node *> a = getRealShares(k, 3);
    std::vector<std::vector<Node *>> outs = {{a[0], a[1], a[2]}};
    std::set<int> outIdx {0};

    opini(*a[1], 1, outIdx, outs);

    if (outIdx.size() == 1 && outIdx.contains(0)) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
