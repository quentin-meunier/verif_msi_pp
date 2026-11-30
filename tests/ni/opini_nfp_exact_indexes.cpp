#include "verif_msi_pp.hpp"


int main() {
    // e = r ^ (x0 & y2), written so that r cannot be taken as a mask (two occurrences).
    // The symbolic check then adds the indexes of all the shares present (0 and 2) to the
    // output indexes, and fails at the next iteration because of y1 in the output share 0.
    // No share is effective in e, so the expression is OPINI: opiniNoFalsePositive must
    // return true (it used to return false).
    Node & x = symbol("x", 'S', 1);
    Node & y = symbol("y", 'S', 1);
    Node & r = symbol("r", 'M', 1);
    std::vector<Node *> xs = getRealShares(x, 3);
    std::vector<Node *> ys = getRealShares(y, 3);
    Node & e = (*xs[0] & (*ys[2] ^ r)) | (~*xs[0] & r);
    // y2 is effective in f = (r | x0) ^ (~y2 & x0) (equal to y2 when x0 = 1)
    Node & f = (r | *xs[0]) ^ (~*ys[2] & *xs[0]);

    std::vector<std::vector<Node *>> outs = {{&(*xs[0] ^ *ys[1]), &(*xs[1] ^ *ys[2]), &(*xs[2] ^ *ys[0])}};
    std::set<int> outIdx;
    std::vector<Node *> te = {&e};
    std::vector<Node *> tf = {&f};

    bool ok = opiniNoFalsePositive(te, 2, outIdx, outs);
    ok = ok && !opiniNoFalsePositive(tf, 2, outIdx, outs);
    ok = ok && outIdx.empty();

    // Same results with the complete check by exhaustive evaluation
    ok = ok && isOPINIWithExev(te, 2, outIdx, outs);
    ok = ok && !isOPINIWithExev(tf, 2, outIdx, outs);

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
