/*
Copyright (C) 2026, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
*/

// Measures the precision of simplify() on randomly generated expressions.
//
// Each expression is generated as a tree (Ast), evaluated exhaustively by an evaluator
// independent of the library, and compared to its simplification. Two families:
// - random expressions: soundness, detection of constants, of single variables
//   (possibly complemented), size reduction, idempotence;
// - masked expressions: r ^ g, where g does not depend on the mask r, obfuscated by
//   random rewrites which preserve the function (e.g. X -> (c & X) ^ (~c & X)).
//   The simplification is precise if r occurs only once in the result, which allows
//   the verification to take r as a mask.

#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>

#include "verif_msi_pp.hpp"

using namespace vmsi;


enum AstOp { LEAF, CST, NOT, AND, OR, XOR, ADD, SUB, MUL, SHL, LSR };

struct Ast;
using AstPtr = std::shared_ptr<Ast>;

struct Ast {
    AstOp op;
    int32_t leaf = 0;       // index of the variable for LEAF
    uint64_t cst = 0;       // value for CST, amount for SHL / LSR
    AstPtr a;
    AstPtr b;
};


struct Options {
    int32_t nbExps = 2000;
    int32_t width = 2;
    int32_t nbVars = 3;
    int32_t depth = 5;
    int32_t nbRewrites = 3;
    uint64_t seed = 1;
    bool arith = false;
    bool bitMode = false;
    int32_t nbExamples = 5;
};

static Options opt;
static std::mt19937_64 rng;
static uint64_t wmask;


static AstPtr mk(AstOp op, AstPtr a = nullptr, AstPtr b = nullptr) {
    AstPtr n = std::make_shared<Ast>();
    n->op = op;
    n->a = a;
    n->b = b;
    return n;
}


static AstPtr leaf(int32_t i) {
    AstPtr n = mk(LEAF);
    n->leaf = i;
    return n;
}


static uint64_t eval(const AstPtr & n, const uint64_t * env) {
    switch (n->op) {
        case LEAF:
            return env[n->leaf];
        case CST:
            return n->cst & wmask;
        case NOT:
            return ~eval(n->a, env) & wmask;
        case AND:
            return eval(n->a, env) & eval(n->b, env);
        case OR:
            return eval(n->a, env) | eval(n->b, env);
        case XOR:
            return eval(n->a, env) ^ eval(n->b, env);
        case ADD:
            return (eval(n->a, env) + eval(n->b, env)) & wmask;
        case SUB:
            return (eval(n->a, env) - eval(n->b, env)) & wmask;
        case MUL:
            return (eval(n->a, env) * eval(n->b, env)) & wmask;
        case SHL:
            return n->cst >= 64 ? 0 : (eval(n->a, env) << n->cst) & wmask;
        case LSR:
            return n->cst >= 64 ? 0 : eval(n->a, env) >> n->cst;
    }
    return 0;
}


static Node & toNode(const AstPtr & n, const std::vector<Node *> & vars) {
    switch (n->op) {
        case LEAF:
            return *vars[n->leaf];
        case CST:
            return constant(n->cst & wmask, opt.width);
        case NOT:
            return ~toNode(n->a, vars);
        case AND:
            return toNode(n->a, vars) & toNode(n->b, vars);
        case OR:
            return toNode(n->a, vars) | toNode(n->b, vars);
        case XOR:
            return toNode(n->a, vars) ^ toNode(n->b, vars);
        case ADD:
            return toNode(n->a, vars) + toNode(n->b, vars);
        case SUB:
            return toNode(n->a, vars) - toNode(n->b, vars);
        case MUL:
            return toNode(n->a, vars) * toNode(n->b, vars);
        case SHL:
            return toNode(n->a, vars) << (int32_t) n->cst;
        case LSR:
            return LShR(toNode(n->a, vars), (int32_t) n->cst);
    }
    return toNode(n->a, vars);
}


static std::string toString(const AstPtr & n, const std::vector<std::string> & names) {
    static const char * sym[] = {"", "", "~", " & ", " | ", " ^ ", " + ", " - ", " * ", " << ", " >> "};
    switch (n->op) {
        case LEAF:
            return names[n->leaf];
        case CST:
            return std::to_string(n->cst & wmask);
        case NOT:
            return "~" + toString(n->a, names);
        case SHL:
        case LSR:
            return "(" + toString(n->a, names) + sym[n->op] + std::to_string(n->cst) + ")";
        default:
            return "(" + toString(n->a, names) + sym[n->op] + toString(n->b, names) + ")";
    }
}


// Random expression over the variables 0 .. nbLeaves - 1
static AstPtr genRandom(int32_t depth, int32_t nbLeaves) {
    if (depth == 0 || rng() % 10 < 2) {
        if (rng() % 12 == 0) {
            AstPtr c = mk(CST);
            c->cst = rng() & wmask;
            return c;
        }
        return leaf(rng() % nbLeaves);
    }
    int32_t k = rng() % (opt.arith ? 14 : 9);
    if (k < 2) {
        return mk(NOT, genRandom(depth - 1, nbLeaves));
    }
    AstOp ops[] = {AND, AND, OR, OR, XOR, XOR, XOR, ADD, SUB, MUL, SHL, LSR};
    AstOp op = ops[k - 2];
    if (op == SHL || op == LSR) {
        AstPtr s = mk(op, genRandom(depth - 1, nbLeaves));
        s->cst = 1 + rng() % std::max(1, opt.width - 1);
        return s;
    }
    return mk(op, genRandom(depth - 1, nbLeaves), genRandom(depth - 1, nbLeaves));
}


// Collects pointers to all the subtrees (for the rewrites)
static void collect(AstPtr & n, std::vector<AstPtr *> & out) {
    out.push_back(&n);
    if (n->a) {
        collect(n->a, out);
    }
    if (n->b) {
        collect(n->b, out);
    }
}


// Applies a random function-preserving rewrite on a random subtree. The leaves used by
// the rewrites are taken among the variables other than the mask (index maskIdx)
static void rewrite(AstPtr & root, int32_t nbLeaves, int32_t maskIdx) {
    std::vector<AstPtr *> nodes;
    collect(root, nodes);
    AstPtr & x = *nodes[rng() % nodes.size()];
    int32_t c = rng() % nbLeaves;
    while (c == maskIdx) {
        c = rng() % nbLeaves;
    }
    switch (rng() % 7) {
        case 0: // X -> (c & X) ^ (~c & X)
            x = mk(XOR, mk(AND, leaf(c), x), mk(AND, mk(NOT, leaf(c)), x));
            break;
        case 1: // X -> (c & X) | (~c & X)
            x = mk(OR, mk(AND, leaf(c), x), mk(AND, mk(NOT, leaf(c)), x));
            break;
        case 2: // X -> (X ^ c) ^ c
            x = mk(XOR, mk(XOR, x, leaf(c)), leaf(c));
            break;
        case 3: // X -> ~~X
            x = mk(NOT, mk(NOT, x));
            break;
        case 4: // A & B -> ~(~A | ~B), A ^ B -> (A | B) & ~(A & B)
            if (x->op == AND) {
                x = mk(NOT, mk(OR, mk(NOT, x->a), mk(NOT, x->b)));
            }
            else if (x->op == XOR) {
                x = mk(AND, mk(OR, x->a, x->b), mk(NOT, mk(AND, x->a, x->b)));
            }
            break;
        case 5: // c & (A ^ B) -> (c & A) ^ (c & B), and the same for (A ^ B) & c
            if (x->op == AND && x->b->op == XOR) {
                x = mk(XOR, mk(AND, x->a, x->b->a), mk(AND, x->a, x->b->b));
            }
            else if (x->op == AND && x->a->op == XOR) {
                x = mk(XOR, mk(AND, x->a->a, x->b), mk(AND, x->a->b, x->b));
            }
            break;
        case 6: // (c & A) ^ (~c & B), with A = B = X: mux whose branches are then rewritten separately
            x = mk(XOR, mk(AND, leaf(c), x), mk(AND, mk(NOT, leaf(c)), mk(XOR, mk(XOR, x, leaf(c)), leaf(c))));
            break;
    }
}


static int32_t size(Node * n, std::set<Node *> & seen) {
    if (!seen.insert(n).second) {
        return 0;
    }
    int32_t s = 1;
    if (n->children != NULL) {
        for (Node * c : *n->children) {
            s += size(c, seen);
        }
    }
    return s;
}


// Number of occurrences of the symbol s in the tree (shared subterms counted once per path)
static int32_t occurrences(Node * n, Node * s, std::map<Node *, int32_t> & memo) {
    if (n == s) {
        return 1;
    }
    auto it = memo.find(n);
    if (it != memo.end()) {
        return it->second;
    }
    int32_t o = 0;
    if (n->children != NULL) {
        for (Node * c : *n->children) {
            o += occurrences(c, s, memo);
        }
    }
    memo[n] = o;
    return o;
}


// Value of a symbol of the simplified expression: either a variable or one of its bits
// ("x#b") in bit mode
static uint64_t symbValue(Node * s, const std::vector<Node *> & vars, const uint64_t * env) {
    const std::string & name = *s->symb;
    size_t p = name.find('#');
    std::string base = p == std::string::npos ? name : name.substr(0, p);
    for (size_t i = 0; i < vars.size(); i += 1) {
        if (*vars[i]->symb == base) {
            if (p == std::string::npos) {
                return env[i];
            }
            return (env[i] >> std::stoi(name.substr(p + 1))) & 1;
        }
    }
    std::cerr << "*** Error: unknown symbol " << name << std::endl;
    exit(EXIT_FAILURE);
}


static void collectSymbols(Node * n, std::set<Node *> & seen, std::vector<Node *> & out) {
    if (!seen.insert(n).second) {
        return;
    }
    if (n->nature == SYMB) {
        out.push_back(n);
    }
    if (n->children != NULL) {
        for (Node * c : *n->children) {
            collectSymbols(c, seen, out);
        }
    }
}


// Checks that the simplified expression has the same function as the tree, for all the
// values of the variables
static bool sameFunction(const AstPtr & t, Node & simp, const std::vector<Node *> & vars) {
    std::vector<Node *> symbs;
    std::set<Node *> seen;
    collectSymbols(&simp, seen, symbs);
    uint64_t total = 1ULL << (opt.width * opt.nbVars);
    std::vector<uint64_t> env(opt.nbVars);
    for (uint64_t v = 0; v < total; v += 1) {
        for (int32_t i = 0; i < opt.nbVars; i += 1) {
            env[i] = (v >> (i * opt.width)) & wmask;
        }
        std::map<Node *, Node *> m;
        for (Node * s : symbs) {
            m[s] = &constant(symbValue(s, vars, env.data()), s->width);
        }
        if (getExpValue(simp, m).cst[0] != eval(t, env.data())) {
            return false;
        }
    }
    return true;
}


// Truth table of the tree (one value per assignment of the variables)
static std::vector<uint64_t> truthTable(const AstPtr & t) {
    uint64_t total = 1ULL << (opt.width * opt.nbVars);
    std::vector<uint64_t> res(total);
    std::vector<uint64_t> env(opt.nbVars);
    for (uint64_t v = 0; v < total; v += 1) {
        for (int32_t i = 0; i < opt.nbVars; i += 1) {
            env[i] = (v >> (i * opt.width)) & wmask;
        }
        res[v] = eval(t, env.data());
    }
    return res;
}


struct Counter {
    int32_t nb = 0;
    int32_t ok = 0;
    std::vector<std::string> examples;

    void add(bool success, const std::string & example) {
        nb += 1;
        if (success) {
            ok += 1;
        }
        else if ((int32_t) examples.size() < opt.nbExamples) {
            examples.push_back(example);
        }
    }

    void print(const std::string & name) const {
        printf("%-48s %7d / %-7d  %6.2f %%\n", name.c_str(), ok, nb, nb == 0 ? 100.0 : 100.0 * ok / nb);
    }
};


static void usage(const char * prog) {
    std::cout << "Usage: " << prog << " [options]" << std::endl;
    std::cout << "   Measures the precision of simplify() on random expressions (see the header of the file)" << std::endl;
    std::cout << "Options:" << std::endl;
    std::cout << "-n   <int> : number of expressions of each family (default: " << opt.nbExps << ")" << std::endl;
    std::cout << "-w   <int> : width of the variables (default: " << opt.width << ")" << std::endl;
    std::cout << "-v   <int> : number of variables (default: " << opt.nbVars << "; width * variables must be at most 16)" << std::endl;
    std::cout << "-d   <int> : depth of the random expressions (default: " << opt.depth << ")" << std::endl;
    std::cout << "-r   <int> : number of rewrites for the masked expressions (default: " << opt.nbRewrites << ")" << std::endl;
    std::cout << "-s   <int> : seed (default: " << opt.seed << ")" << std::endl;
    std::cout << "-a         : also use arithmetic operators (+, -, *, shifts)" << std::endl;
    std::cout << "-b         : simplify in bit mode (single bit variables)" << std::endl;
    std::cout << "-e   <int> : number of failing examples displayed per category (default: " << opt.nbExamples << ")" << std::endl;
    exit(EXIT_SUCCESS);
}


static void parseArgs(int argc, char ** argv) {
    for (int32_t i = 1; i < argc; i += 1) {
        std::string a = argv[i];
        auto next = [&]() -> int64_t {
            if (i + 1 >= argc) {
                std::cerr << "*** Error: missing value after " << a << std::endl;
                exit(EXIT_FAILURE);
            }
            i += 1;
            return std::stoll(argv[i]);
        };
        if (a == "-h") {
            usage(argv[0]);
        }
        else if (a == "-n") {
            opt.nbExps = next();
        }
        else if (a == "-w") {
            opt.width = next();
        }
        else if (a == "-v") {
            opt.nbVars = next();
        }
        else if (a == "-d") {
            opt.depth = next();
        }
        else if (a == "-r") {
            opt.nbRewrites = next();
        }
        else if (a == "-s") {
            opt.seed = next();
        }
        else if (a == "-a") {
            opt.arith = true;
        }
        else if (a == "-b") {
            opt.bitMode = true;
        }
        else if (a == "-e") {
            opt.nbExamples = next();
        }
        else {
            std::cerr << "*** Error: unknown option " << a << std::endl;
            exit(EXIT_FAILURE);
        }
    }
    if (opt.width < 1 || opt.width > 16 || opt.nbVars < 2 || opt.width * opt.nbVars > 16) {
        std::cerr << "*** Error: the width must be between 1 and 16, with at least 2 variables and width * variables <= 16" << std::endl;
        exit(EXIT_FAILURE);
    }
}


int main(int argc, char ** argv) {
    parseArgs(argc, argv);
    rng.seed(opt.seed);
    wmask = (opt.width == 64) ? ~0ULL : (1ULL << opt.width) - 1;

    std::vector<Node *> vars;
    std::vector<std::string> names;
    for (int32_t i = 0; i < opt.nbVars; i += 1) {
        names.push_back(std::string(1, (char) ('a' + i)));
        vars.push_back(&symbol(names.back().c_str(), 'P', opt.width));
    }

    Counter sound, sizeNotIncreased, idempotent, csts, singleVars, maskSound, maskOnce;
    int64_t sizeBefore = 0;
    int64_t sizeAfter = 0;

    // Random expressions
    for (int32_t it = 0; it < opt.nbExps; it += 1) {
        AstPtr t = genRandom(opt.depth, opt.nbVars);
        Node & e = toNode(t, vars);
        Node & s = simplify(e, opt.bitMode);
        std::string ex = toString(t, names) + "\n      -> " + s.toString();
        sound.add(sameFunction(t, s, vars), ex);

        std::set<Node *> seen1;
        std::set<Node *> seen2;
        int32_t sb = size(&e, seen1);
        int32_t sa = size(&s, seen2);
        sizeBefore += sb;
        sizeAfter += sa;
        if (!opt.bitMode) {
            // In bit mode, the decomposition in bits increases the size
            sizeNotIncreased.add(sa <= sb, ex);
        }
        idempotent.add(&simplify(s, opt.bitMode) == &s, ex);

        std::vector<uint64_t> tt = truthTable(t);
        bool isCst = true;
        for (uint64_t v : tt) {
            isCst = isCst && v == tt[0];
        }
        if (isCst) {
            csts.add(s.nature == CONST, ex);
        }
        // Function equal to a variable or its complement
        for (int32_t i = 0; i < opt.nbVars; i += 1) {
            bool eq = true;
            bool eqNot = true;
            for (uint64_t v = 0; v < tt.size(); v += 1) {
                uint64_t x = (v >> (i * opt.width)) & wmask;
                eq = eq && tt[v] == x;
                eqNot = eqNot && tt[v] == (~x & wmask);
            }
            if (eq || eqNot) {
                std::set<Node *> seen;
                singleVars.add(size(&s, seen) <= (eq ? 1 : 2) + (opt.bitMode && opt.width > 1 ? 2 * opt.width : 0), ex);
                break;
            }
        }
    }

    // Masked expressions: the last variable is the mask r, g uses the others
    int32_t maskIdx = opt.nbVars - 1;
    for (int32_t it = 0; it < opt.nbExps; it += 1) {
        AstPtr g = genRandom(opt.depth - 2, opt.nbVars - 1);
        AstPtr t = mk(XOR, leaf(maskIdx), g);
        for (int32_t k = 0; k < opt.nbRewrites; k += 1) {
            rewrite(t, opt.nbVars, maskIdx);
        }
        Node & e = toNode(t, vars);
        Node & s = simplify(e, opt.bitMode);
        std::string ex = toString(t, names) + "\n      -> " + s.toString();
        maskSound.add(sameFunction(t, s, vars), ex);
        // In bit mode, each bit of r must occur only once
        bool once = true;
        std::vector<Node *> symbs;
        std::set<Node *> seen;
        collectSymbols(&s, seen, symbs);
        for (Node * sym : symbs) {
            if (sym->symb->rfind(names[maskIdx], 0) == 0) {
                std::map<Node *, int32_t> memo;
                once = once && occurrences(&s, sym, memo) == 1;
            }
        }
        maskOnce.add(once, ex);
    }

    printf("simp_precision: %d expressions per family, width %d, %d variables, depth %d, %d rewrites, seed %lu, %s, %s mode\n\n",
            opt.nbExps, opt.width, opt.nbVars, opt.depth, opt.nbRewrites, (unsigned long) opt.seed,
            opt.arith ? "with arithmetic" : "boolean operators only", opt.bitMode ? "bit" : "word");
    printf("Random expressions\n");
    sound.print("  Same function (soundness)");
    csts.print("  Constant functions simplified to a constant");
    singleVars.print("  Single variable (or complement) found");
    idempotent.print("  Idempotent (simplify(simplify(e)) == simplify(e))");
    if (!opt.bitMode) {
        sizeNotIncreased.print("  Size not increased");
        printf("  Average size: %.1f -> %.1f nodes\n", (double) sizeBefore / opt.nbExps, (double) sizeAfter / opt.nbExps);
    }
    printf("Masked expressions (r ^ g, rewritten)\n");
    maskSound.print("  Same function (soundness)");
    maskOnce.print("  Mask occurring once (usable by the verification)");

    auto examples = [](const std::string & title, const Counter & c) {
        if (c.examples.empty()) {
            return;
        }
        printf("\n%s:\n", title.c_str());
        for (const auto & ex : c.examples) {
            printf("  %s\n", ex.c_str());
        }
    };
    examples("Unsound simplifications (random)", sound);
    examples("Unsound simplifications (masked)", maskSound);
    examples("Constants not found", csts);
    examples("Single variables not found", singleVars);
    examples("Not idempotent", idempotent);
    examples("Mask occurring more than once", maskOnce);

    return 0;
}

