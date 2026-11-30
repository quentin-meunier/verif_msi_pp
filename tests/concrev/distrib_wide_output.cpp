#include "verif_msi_pp.hpp"


int main() {
    // Distribution of a 40-bit expression: must not allocate 2^40 counters
    // (k_i & m is not TPS since k_i = 1, m = 1 gives 1 only when k_i = 1)
    Node & m = symbol("m", 'M', 1);
    std::vector<Node *> bits;
    for (int32_t i = 0; i < 40; i += 1) {
        Node & k = symbol("k" + std::to_string(i), 'S', 1);
        bits.push_back(&(k & m));
    }
    Node & e = Concat(bits);

    if (!isTPSWithExev(e)) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
