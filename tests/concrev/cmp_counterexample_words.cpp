#include "verif_msi_pp.hpp"


int main() {
    // The counterexample of compareExpsWith{Ex,Rand}ev is given on the symbols of the
    // expressions (word values, shares included), so that getExpValue can be used on them
    Node & k = symbol("k", 'S', 4);
    Node & p = symbol("p", 'P', 4);
    std::vector<Node *> sh = getRealShares(k, 3);

    Node & e0 = (*sh[0] ^ *sh[1] ^ *sh[2]) & p;
    Node & e1 = (k & p) ^ (p & constant(8, 4));

    bool ok = true;
    for (int32_t i = 0; i < 2; i += 1) {
        std::map<Node *, Node *> res;
        uint64_t v0;
        uint64_t v1;
        bool eq = (i == 0) ? compareExpsWithExev(e0, e1, res, &v0, &v1) : compareExpsWithRandev(e0, e1, 1000, res, &v0, &v1);
        ok = ok && !eq && res.contains(&k) && res.contains(&p) && res.contains(sh[0]);
        ok = ok && getExpValue(e0, res).cst[0] == v0 && getExpValue(e1, res).cst[0] == v1 && v0 != v1;
    }

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
