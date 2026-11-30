#include "verif_msi_pp.hpp"


static bool checkFound(Node & e, Node & value) {
    std::map<Node *, Node *> inputs;
    if (!findInputsForValueWithExev(e, value, inputs)) {
        return false;
    }
    return getExpValue(e, inputs).cst[0] == value.cst[0];
}


int main() {
    Node & a = symbol("a", 'P', 8);
    Node & b = symbol("b", 'P', 8);
    Node & c = symbol("c", 'P', 8);

    // Bitwise expression (bitsliced search), single solution a = b = c = 0xFF
    Node & e0 = a & b & c;
    bool r0 = checkFound(e0, constant(0xFF, 8));
    // Unreachable value (bit 7 is always 0)
    bool r1 = findInputsForValueWithExev((a ^ b) & constant(0x7F, 8), constant(0x80, 8));
    // Non bitwise expression (scalar search)
    bool r2 = checkFound(a + (b & c), constant(0x2A, 8));
    // 1-bit expression
    bool r3 = checkFound(Extract(7, 7, a + b) & Extract(0, 0, c), constant(1, 1));
    // Symbol which disappears with simplification: a value is still given for it
    std::map<Node *, Node *> inputs;
    bool r4 = findInputsForValueWithExev(b ^ (a & ~a), constant(5, 8), inputs) && inputs.contains(&a) && inputs[&b]->cst[0] == 5;

    if (r0 && !r1 && r2 && r3 && r4) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
