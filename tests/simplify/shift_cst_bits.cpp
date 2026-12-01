#include "verif_msi_pp.hpp"


// Collects the symbols of an expression (a, or its bits a#i in bit mode)
static void collectSymbols(Node * n, std::set<Node *> & out) {
    if (n->nature == SYMB) {
        out.insert(n);
    }
    if (n->children != NULL) {
        for (Node * c : *n->children) {
            collectSymbols(c, out);
        }
    }
}


int main() {
    // Constant shifts in bit mode, when the shifted expression has constant bits that are
    // not all equal: the merged constant bits must keep their order
    Node & a = symbol("a", 'P', 4);
    std::vector<Node *> exps = {
        &((a | constant(1, 4)) << 2),
        &(LShR(a | constant(8, 4), 2)),
        &((a & constant(7, 4)) >> 1),
        &((a | constant(0xd, 4)) << 1),
    };

    bool ok = true;
    for (Node * e : exps) {
        Node & s = simplify(*e, true);
        for (uint64_t v = 0; v < 16; v += 1) {
            std::map<Node *, Node *> m;
            m[&a] = &constant(v, 4);
            std::set<Node *> symbs;
            collectSymbols(&s, symbs);
            for (Node * sym : symbs) {
                size_t p = sym->symb->find('#');
                if (p != std::string::npos) {
                    m[sym] = &constant((v >> std::stoi(sym->symb->substr(p + 1))) & 1, 1);
                }
            }
            ok = ok && getExpValue(*e, m).cst[0] == getExpValue(s, m).cst[0];
        }
    }

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
