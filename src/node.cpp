/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/

#include <algorithm>
#include <cassert>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>

#include "context.hpp"
#include "node.hpp"
#include "config.hpp"
#include "arrayexp.hpp"
#include "sharing.hpp"
#include "hash128.hpp"

namespace vmsi {


// Width mismatches are errors in the expressions built by the user:
// they are checked explicitly so that the check remains with NDEBUG
static void checkSameWidth(const char * opStr, const Node & n0, const Node & n1) {
    if (n0.width != n1.width) {
        std::cerr << "*** Error: operands of '" << opStr << "' must have the same width (got " << n0.width << " and " << n1.width << "): " << n0 << ", " << n1 << std::endl;
        exit(EXIT_FAILURE);
    }
}


static void checkWidth8(const char * opStr, const Node & n) {
    if (n.width != 8) {
        std::cerr << "*** Error: operands of '" << opStr << "' must be 8-bit wide (got " << n.width << "): " << n << std::endl;
        exit(EXIT_FAILURE);
    }
}

Node::Node() {
    num = ctx().nodeNum;
    ctx().nodeNum += 1;
    width = 0;
    children = NULL;
    symb = NULL;
    symbType = '\0';
    nature = NONE;
    op = NOP;
    hasWordOp = false;
    hasPlus = false;
    wordAnalysisHasFailedOnSubExp = false;
    nlimbs = 0;
    inlineCst = 0;
    cst = NULL;
    strn = NULL;
    extractBit = NULL;

    simpEq = NULL;
    simpEqUsbv = NULL;

    preservedMask = {NULL, NULL};
    for (int32_t i = 0; i < NB_HASH_WORDS; i += 1) {
        h[i] = 0;
    }
}


Node::~Node() {
    // std::cout << "# Deleting node: " << *this << std::endl;
    // if (symb != NULL) {
    //     std::cout << "# deleting symbol " << *symb << std::endl;
    // }
    if (symb != NULL) {
        delete symb;
    }
    if (strn != NULL) {
        delete strn;
    }
    if (children != NULL) {
        delete children;
    }
    if (cst != NULL && nlimbs > 1) {
        delete[] cst;
    }
    if (extractBit != NULL) {
        delete[] extractBit;
    }
}


void Node::setModeTemporaryNodes() {
    ctx().modeTempNode = true;
}


void Node::setModePermanentNodes() {
    ctx().modeTempNode = false;
    if (ctx().memoryStrategy == DELETE_NODES) {
        for (const auto & node : ctx().toDelete) {
            delete node;
        }
        ctx().toDelete.clear();
    }
}


void Node::cleanup() {
    for (const auto & node : ctx().toDelete) {
        delete node;
    }
    ctx().toDelete.clear();
    ctx().modeTempNode = false;

    for (const auto & n : ctx().opNodes) {
        delete n;
    }
    ctx().opNodes.clear();
    ctx().cache.clear();

    for (const auto & [s, symbNode] : ctx().symb2node) {
        delete symbNode;
    }
    ctx().symb2node.clear();

    for (const auto & [w, m] : ctx().cst2node) {
        for (const auto & [v, cstNode] : m) {
            delete cstNode;
        }
    }
    ctx().cst2node.clear();

    for (const auto & [h, cstNode] : ctx().bigCst2node) {
        delete cstNode;
    }
    ctx().bigCst2node.clear();

    for (const auto & [s, strNode] : ctx().str2node) {
        delete strNode;
    }
    ctx().str2node.clear();

    ctx().secretShared.clear();
    ctx().symbolsByName.clear();
    Sharing::cleanup();
    ctx().nodeNum = 0;
}


Node & Node::SymbNode(const std::string & symb, char symbType, int32_t width, int32_t shareNum, Node * origSecret, Node * pseudoShareEq) {
    if (ctx().symb2node.contains(symb)) {
        return *ctx().symb2node[symb];
    }
    assert(symbType != 'A' or origSecret != NULL);
    assert(symbType != 'A' or pseudoShareEq != NULL);
    Node * n = new Node();
    n->nature = SYMB;
    n->symb = new std::string(symb);
    n->symbType = symbType;
    n->width = width;
    n->extractBit = new Node *[width];
    for (int32_t i = 0; i < width; i += 1) {
        n->extractBit[i] = NULL;
    }
    if (symbType == 'A') {
        // Must be done before setVarsOccurrences(), which uses the secret of the share
        Sharing::registerShare(*n, *origSecret, shareNum, *pseudoShareEq);
    }
    n->setVarsOccurrences();
    n->simpEq = n;
    Hash128 hasher;
    hasher.update(symb);
    hasher.digest(n->h);
    ctx().symb2node[symb] = n;
    return *n;
}


Node & Node::ConstNode(uint64_t cst, int32_t width, bool extendMSB) {
    if (width <= 64) {
        auto itW = ctx().cst2node.find(width);
        if (itW != ctx().cst2node.end()) {
            auto itC = itW->second.find(cst);
            if (itC != itW->second.end()) {
                return *itC->second;
            }
        }
        Node * n = new Node();
        n->nature = CONST;
        n->nlimbs = 1;
        n->inlineCst = cst;
        n->cst = &n->inlineCst;
        n->width = width;
        n->simpEq = n;
        Hash128 hasher;
        hasher.update(reinterpret_cast<const uint8_t *>(&width), sizeof(width));
        hasher.update(reinterpret_cast<const uint8_t *>(&cst), sizeof(cst));
        hasher.digest(n->h);
        ctx().cst2node[width].emplace(cst, n);
        return *n;
    }
    else {
        int32_t nlimbs = width / 64;
        if (nlimbs * 64 != width) {
            nlimbs += 1;
        }

        uint64_t localCst[nlimbs];
        localCst[0] = cst;
        if (extendMSB && (cst >> 63 == 1)) {
            for (int32_t i = 1; i < nlimbs; i += 1) {
                localCst[i] = 0xffffffffffffffffULL;
            }
            if (width % 64 != 0) {
                localCst[nlimbs - 1] >>= (64 - (width % 64));
            }
        }
        else {
            for (int32_t i = 1; i < nlimbs; i += 1) {
                localCst[i] = 0;
            }
        }

        return ConstNode(localCst, nlimbs, width);
    }
}


Node & Node::ConstNode(uint64_t * cst, int32_t nlimbs, int32_t width) {
    assert(nlimbs > 1);
    Hash128 hasher;
    hasher.update(reinterpret_cast<const uint8_t *>(&width), sizeof(width));
    hasher.update(reinterpret_cast<const uint8_t *>(cst), nlimbs * sizeof(uint64_t));
    uint64_t h[NB_HASH_WORDS];
    hasher.digest(h);
    HashKey t{h[0], h[1]};
    auto it = ctx().bigCst2node.find(t);
    if (it != ctx().bigCst2node.end()) {
        return *it->second;
    }
    Node * n = new Node();
    ctx().bigCst2node.emplace(t, n);

    n->nature = CONST;
    n->nlimbs = nlimbs;
    n->cst = new uint64_t[nlimbs];
    for (int32_t i = 0; i < nlimbs; i += 1) {
        n->cst[i] = cst[i];
    }
    n->width = width;
    n->simpEq = n;
    for (int32_t i = 0; i < NB_HASH_WORDS; i += 1) {
        n->h[i] = h[i];
    }
    return *n;
}


Node & Node::ConstNodeAuto(uint64_t cst) {
    return Const(cst, bit_width(cst));
}


Node & Node::StrNode(const std::string & s) {
    if (ctx().str2node.contains(s)) {
        return *ctx().str2node[s];
    }
    Node * n = new Node();
    n->nature = STR;
    n->strn = new std::string(s);
    n->simpEq = n;
    Hash128 hasher;
    hasher.update(s);
    hasher.digest(n->h);
    ctx().str2node[s] = n;
    return *n;
}


Node & Node::OpNode(NodeOp op, const std::vector<Node *> & children) {
    // Local copy: the heap-allocated vector is only created if the node is not already in the cache
    std::vector<Node *> orderedChildren(children);

    if (associativeOps.contains(op)) {
        std::sort(orderedChildren.begin(), orderedChildren.end(), [](Node * a, Node * b) {
            int32_t i = 0;
            while (i < NB_HASH_WORDS && a->h[i] == b->h[i]) {
                i += 1;
            }
            return i < NB_HASH_WORDS && a->h[i] > b->h[i];
        });
    }

    // The hash is computed on the raw bytes of the operator and of the children hashes
    Hash128 hasher;
    int32_t opInt = (int32_t) op;
    hasher.update(reinterpret_cast<const uint8_t *>(&opInt), sizeof(opInt));
    for (const auto & child : orderedChildren) {
        hasher.update(reinterpret_cast<const uint8_t *>(child->h), sizeof(child->h));
    }
    uint64_t h[NB_HASH_WORDS];
    hasher.digest(h);
    HashKey t{h[0], h[1]};
    auto cacheIt = ctx().cache.find(t);
    if (cacheIt != ctx().cache.end()) {
        return *cacheIt->second;
    }
    Node * n = new Node();
    // With DELETE_NODES, temporary nodes are not added to the cache since they will be deleted
    if (ctx().memoryStrategy == KEEP_NODES || !ctx().modeTempNode) {
        ctx().cache.emplace(t, n);
    }

    for (int32_t i = 0; i < NB_HASH_WORDS; i += 1) {
        n->h[i] = h[i];
    }
    n->children = new std::vector<Node *>(std::move(orderedChildren));
    n->nature = OP;
    n->op = op;
    n->hasWordOp = wordOps.contains(op);
    if (!n->hasWordOp) {
        for (const auto & c : children) {
            if (c->hasWordOp) {
                n->hasWordOp = true;
                break;
            }
        }
    }
    n->hasPlus = (op == PLUS);
    if (!n->hasPlus) {
        for (const auto & c : children) {
            if (c->hasPlus) {
                n->hasPlus = true;
                break;
            }
        }
    }

    for (const auto & c : children) {
        if (c->wordAnalysisHasFailedOnSubExp) {
            n->wordAnalysisHasFailedOnSubExp = true;
            break;
        }
    }

    if (op == PLUS or op == MINUS or op == UMINUS or op == BAND or op == BOR or op == BXOR or op == BNOT or op == LSHL or op == ASHR or op == LSHR or op == SLSHL or op == SASHR or op == SLSHR or op == IMUL or op == IPOW or op == GMUL or op == GPOW or op == GLOG or op == GEXP) {
        if (op == PLUS or op == MINUS or op == BAND or op == BOR or op == BXOR or op == IMUL or op == IPOW or op == GMUL or op == GPOW) {
            for (const auto & c : children) {
                checkSameWidth(op2strOp(op), *children[0], *c);
            }
        }
        n->width = children[0]->width;
    }
    else if (op == ZEXT or op == SEXT) {
        assert(children[0]->nlimbs == 1);
        n->width = children[0]->cst[0] + children[1]->width;
    }
    else if (op == CONCAT) {
        int32_t width = 0;
        for (const auto & child : children) {
            width += child->width;
        }
        n->width = width;
    }
    else if (op == EXTRACT) {
        assert(children[0]->nlimbs == 1 && children[1]->nlimbs == 1);
        n->width = children[0]->cst[0] - children[1]->cst[0] + 1;
    }
    else if (op == ARRAY) {
        n->width = ArrayExp::getByName(*children[0]->strn).outWidth;
    }
    else {
        std::cerr << "*** Error op = " << op << std::endl;
        exit(EXIT_FAILURE);
    }

    n->extractBit = new Node *[n->width];
    for (int32_t i = 0; i < n->width; i += 1) {
        n->extractBit[i] = NULL;
    }

    n->setVarsOccurrences();

    // Examples to have in mind
    //
    //          +          ^         +       +      +     +
    //         /|\        /|\       / \     / \    / \   / \ .
    //        / | \      e n ~      \ /     \ /    \ /   ~ ~
    //      m1  ^  m0        |       ~       m      ~    | |
    //         / \           ^       |              |    m m
    //        m0  k         / \      ^              m
    //                     k   ~    / \ .
    //                         |   k   m
    //                         m

    // Occurrences in currentlyMasking are also present in maskingMaskOcc
    // Mask in preservedMask is also present in otherMaskOcc

    // "Masking" mask occurrences
    for (const auto & child : children) {
        for (const auto & [m, val0] : child->maskingMaskOcc) {
            for (const auto & [ctrBase, val1] : val0) {
                for (const auto & [ctr, val2] : val1) {
                    if (not n->maskingMaskOcc[m][ctrBase].contains(ctr)) {
                        // maskingMaskOcc[m][ctrBase][ctr] = {count, height}
                        // count:  number of occurrences
                        // height: height of ctr starting from ctrBase (0 for ctrBase)
                        n->maskingMaskOcc[m][ctrBase].emplace(ctr, val2);
                    }
                    else {
                        // saturated addition
                        uint64_t currentCount = n->maskingMaskOcc[m][ctrBase][ctr].first;
                        uint64_t totalCount = currentCount + val2.first;
                        if (totalCount < currentCount) {
                            n->maskingMaskOcc[m][ctrBase][ctr].first = std::numeric_limits<uint64_t>::max();
                        }
                        else {
                            n->maskingMaskOcc[m][ctrBase][ctr].first = totalCount;
                        }
                    }
                }
            }
        }
    }

    // For other mask occurrences, we do the union of all the children
    for (const auto & child : children) {
#if SEL_MSK_W_NON_MSKNG_OCC
        for (const auto & [m, nbOcc0] : child->otherMaskOcc) {
            if (nbOcc0.empty()) {
                // "child" is the mask m, i.e. mask m is a child of n
                n->otherMaskOcc[m].insert(n);
            }
            else {
                for (const auto & p : nbOcc0) {
                    n->otherMaskOcc[m].insert(p);
                }
            }
        }
#else
        for (const auto & m : child->otherMaskOcc) {
            n->otherMaskOcc.insert(m);
        }
#endif
    }

    // currentlyMasking: Masks masking current node, value is ctrBase
    // preservedMask: bijection of a mask, can mask if a maskingNode is encountered. tuple if not None: (mask, parent)
    if (maskingOps.contains(op)) {
        // Conditions for a mask to become a "currently masking" mask in a maskingOp node:
        // - it must be a "currently masking" mask or a preserved mask of one of the children
        // - it must not have other occurrences in any other child (masking or other occ)
        for (int32_t i = 0; i < (int32_t) children.size(); i += 1) {
            Node * child = children[i];
            // FIXME: can it be done in one pass? (without the 2nd for loop on children)
            for (const auto & [m, val] : child->currentlyMasking) {
                bool maskIsMasking = true;
                for (int32_t j = 0; j < (int32_t) children.size(); j += 1) {
                    if (i == j) {
                        continue;
                    }
                    Node * other = children[j];
                    if (other->maskingMaskOcc.contains(m) or other->otherMaskOcc.contains(m)) {
                        maskIsMasking = false;
                        break;
                    }
                }
                if (maskIsMasking) {
                    n->currentlyMasking.emplace(m, child->currentlyMasking[m]);
                    // Adding mask to maskingMaskOcc
                    int32_t height = child->maskingMaskOcc[m][child->currentlyMasking[m]][child].second;
                    n->maskingMaskOcc[m][child->currentlyMasking[m]].emplace(n, std::make_pair(1, height + 1));
                }
            }

            if (child->preservedMask.first != NULL) {
                Node * m = child->preservedMask.first;
                Node * parent = child->preservedMask.second;
                bool maskIsMasking = true;
                for (int32_t j = 0; j < (int32_t) children.size(); j += 1) {
                    if (i == j) {
                        continue;
                    }
                    Node * other = children[j];
                    if (other->maskingMaskOcc.contains(m) or other->otherMaskOcc.contains(m)) {
                        maskIsMasking = false;
                        break;
                    }
                }
                if (maskIsMasking) {
                    n->currentlyMasking.insert_or_assign(m, n);

#if SEL_MSK_W_NON_MSKNG_OCC
                    // Removing mask occurrence from otherOccurrences
                    if (parent == NULL) {
                        parent = n;
                    }

                    n->otherMaskOcc[m].erase(parent);
                    assert(n->otherMaskOcc[m].size() == 0); // set is empty
                    n->otherMaskOcc.erase(m);               // delete entry in map

#else
                    n->otherMaskOcc.erase(m); // delete entry in set
#endif

                    // Adding mask to masking mask occurrences
                    n->maskingMaskOcc[m][n].emplace(n, std::make_pair(1, 0));
                }
            }
        }
    }

    // An array access only preserves masking if the array is a permutation (see ArrayExp::classify)
    else if (preserveMaskingOps.contains(op) and (op != ARRAY or ArrayExp::getByName(*children[0]->strn).maskPreserving)) {
        Node * child;
        if (op == ARRAY) {
            child = children[1];
        }
        else {
            child = children[0];
        }

        if (child->preservedMask.first != NULL) {
            if (child->preservedMask.second != NULL) {
                n->preservedMask = child->preservedMask;
            }
            else {
                n->preservedMask = {child->preservedMask.first, n};
            }
        }

        n->currentlyMasking = child->currentlyMasking;
        // Creating new masking occurrences for masks masking current node
        for (const auto & [m, val] : n->currentlyMasking) {
            Node * ctrBase = n->currentlyMasking[m];
            int32_t height = child->maskingMaskOcc[m][ctrBase][child].second;
            n->maskingMaskOcc[m][ctrBase].emplace(n, std::make_pair(1, height + 1));
        }
    }

    // if node is neither a masking node nor a preserving node, currently masking masks and preserved masks are empty

    if (ctx().modeTempNode) {
        if (ctx().memoryStrategy == DELETE_NODES) {
            ctx().toDelete.insert(n);
        }
        else {
            ctx().opNodes.insert(n);
        }
    }
    else {
        ctx().opNodes.insert(n);
    }

    return *n;
}


const char * Node::op2strOp(NodeOp op) {
    switch (op) {
    case NOP:
        return "NOP";
    case BXOR:
        return "^";
    case BAND:
        return "&";
    case BOR:
        return "|";
    case BNOT:
        return "~";
    case LSHR:
        return "LShR";
    case LSHL:
        return "<<";
    case ASHR:
        return ">>";
    case SLSHR:
        return "SLShR";
    case SLSHL:
        return "s<<";
    case SASHR:
        return "s>>";
    case PLUS:
        return "+";
    case MINUS:
        return "-";
    case UMINUS:
        return "-";
    case IMUL:
        return "*";
    case IPOW:
        return "**";
    case GMUL:
        return "M";
    case GPOW:
        return "P";
    case GLOG:
        return "L";
    case GEXP:
        return "X";
    case ZEXT:
        return "ZE";
    case SEXT:
        return "SE";
    case CONCAT:
        return "C";
    case EXTRACT:
        return "E";
    case ARRAY:
        return "A";
    case INPUT:
        return "I";
    default:
        std::cout << "*** Error: op " << op << " not defined" << std::endl;
        return "Error";
        // assert(false);
    }
}


void Node::printVarOcc() {
    std::cout << "Secrets: {";
    for (const auto & m : secretVarOcc) {
        std::cout << m->symb << "; ";
    }
    std::cout << "}" << std::endl;
    std::cout << "Public: {";
    for (const auto & m : publicVarOcc) {
        std::cout << m->symb << "; ";
    }
    std::cout << "}" << std::endl;
}


void Node::printMaskOcc() {
    if (preservedMask.first != NULL) {
        std::string ch1;
        if (preservedMask.second == NULL) {
            ch1 = "NULL";
        }
        else if (preservedMask.second == this) {
            ch1 = "this";
        }
        else {
            ch1 = *preservedMask.second->symb;
        }
        std::cout << "# Preserved Mask: (" << *preservedMask.first << ", " << ch1 << ")" << std::endl;
    }
    else {
        std::cout << "# Preserved Mask: NULL" << std::endl;
    }

    std::cout << "# Currently masking:" << std::endl;
    for (const auto & [m, val0] : currentlyMasking) {
        std::cout << "#    Mask " << *m << std::endl;
        std::cout << "#        CTR: " << *currentlyMasking[m] << std::endl;
    }
    std::cout << "# Masking mask occurrences:" << std::endl;
    for (const auto & [m, val0] : maskingMaskOcc) {
        std::cout << "#    Mask " << *m << std::endl;
        for (const auto & [ctrBase, val1] : val0) {
            std::cout << "#        ctrBase " << *ctrBase << std::endl;
            for (const auto & [ctr, val2] : val1) {
                std::cout << "#            ctr " << *ctr << std::endl;
                std::cout << "#                count:  " << val2.first << std::endl;
                std::cout << "#                height: " << val2.second << std::endl;
            }
        }
    }
    std::cout << "# Other mask occurrences:" << std::endl;
#if SEL_MSK_W_NON_MSKNG_OCC
    for (const auto & [m, val0] : otherMaskOcc) {
        std::cout << "#    Mask " << *m << std::endl;
        for (const auto & p : val0) {
            std::cout << "#        Parent: " << *p << std::endl;
        }
    }
#else
    for (const auto & m : otherMaskOcc) {
        std::cout << "#    Mask " << *m << std::endl;
    }
#endif
}


void Node::setVarsOccurrences() {
    if (nature == SYMB) {
        if (symbType == 'M') {
            preservedMask = {this, NULL}; // (mask, parent)
#if SEL_MSK_W_NON_MSKNG_OCC
            otherMaskOcc.insert({this, std::set<Node *>()});
#else
            otherMaskOcc.insert(this);
#endif
        }
        else if (symbType == 'P') {
            publicVarOcc.insert(this);
        }
        else if (symbType == 'S') {
            secretVarOcc.insert(this);
        }
        else if (symbType == 'A') {
            shareOcc[&Sharing::getSecret(*this)].emplace(this, 1);
        }
        return;
    }
    for (const auto & child : *children) {
        for (const auto & p : child->publicVarOcc) {
            publicVarOcc.insert(p);
        }
        for (const auto & k : child->secretVarOcc) {
            secretVarOcc.insert(k);
        }
        for (const auto & [s, val0] : child->shareOcc) {
            for (const auto & [a, val1] : val0) {
                shareOcc[s][a] += val1;
            }
        }
    }
}


void Node::fillReachableNodes(Node * n, std::set<Node *> & rn) {
    if (not rn.contains(n)) {
        rn.insert(n);
        if (n->children != NULL) {
            for (const auto & child : *n->children) {
                fillReachableNodes(child, rn);
            }
        }
    }
}


void Node::dumpNodes(const char * filename, std::set<Node *> & nodes) {
    std::string content = "digraph g {\n";
    for (const auto & n : nodes) {
        std::string s;
        if (n->nature == SYMB) {
            s = std::string("Symbol: ") + *n->symb + " [" + n->symbType + "]";
        }
        else if (n->nature == OP) {
            if (n->op == BOR) {
                s = std::string("Op: \\| (num ") + std::to_string(n->num) + ")";
            }
            else if (n->op == LSHL) {
                s = std::string("Op: \\<\\< (num ") + std::to_string(n->num) + ")";
            }
            else if (n->op == LSHR) {
                s = std::string("Op: LShR (num ") + std::to_string(n->num) + ")";
            }
            else if (n->op == ASHR) {
                s = std::string("Op: \\>\\> (num ") + std::to_string(n->num) + ")";
            }
            else if (n->op == SLSHL) {
                s = std::string("Op: s\\<\\< (num ") + std::to_string(n->num) + ")";
            }
            else if (n->op == SLSHR) {
                s = std::string("Op: SLShR (num ") + std::to_string(n->num) + ")";
            }
            else if (n->op == SASHR) {
                s = std::string("Op: s\\>\\> (num ") + std::to_string(n->num) + ")";
            }

            else {
                s = std::string("Op: ") + Node::op2strOp(n->op) + " (num " + std::to_string(n->num) + ")";
            }
        }
        else if (n->nature == CONST) {
            s = std::string("Const: ") + n->printCst();
        }
        else if (n->nature == STR) {
            s = std::string("Str: ") + *n->strn;
        }
        else {
            s = "";
        }
        content += std::string("   N") + std::to_string(n->num) + " [shape=record, label=\"{{" + s + "}}\"];\n";
        if (n->children != NULL) {
            for (const auto & a : *n->children) {
                content += "   edge[tailclip=true];\n";
                content += std::string("   N") + std::to_string(n->num) + " -> N" + std::to_string(a->num) + "\n";
            }
        }
    }
    content += "}\n";
    std::ofstream out(filename);
    out << content;
    out.close();
}


Node & Node::makeBitwiseNode(NodeOp op, Node * child0, Node * child1) {
    int32_t width = child0->width;
    if (child1 != NULL) {
        checkSameWidth(op2strOp(op), *child0, *child1);
    }

    if (propagateCstOnBuild() && child0->nature == CONST && (child1 == NULL || child1->nature == CONST)) {
        int32_t nlimbs = child0->nlimbs;
        uint64_t res[nlimbs];
        if (op == BXOR) {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                res[i] = child0->cst[i] ^ child1->cst[i];
            }
        }
        else if (op == BAND) {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                res[i] = child0->cst[i] & child1->cst[i];
            }
        }
        else if (op == BOR) {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                res[i] = child0->cst[i] | child1->cst[i];
            }
        }
        else if (op == BNOT) {
            for (int32_t i = 0; i < nlimbs - 1; i += 1) {
                res[i] = ~child0->cst[i];
            }
            if (width % 64 == 0) {
                res[nlimbs - 1] = ~child0->cst[nlimbs - 1];
            }
            else {
                res[nlimbs - 1] = ((1ULL << (width % 64)) - 1) ^ child0->cst[nlimbs - 1];
            }
        }
        else if (op == PLUS) {
            int32_t carry = 0;
            for (int32_t i = 0; i < nlimbs - 1; i += 1) {
                res[i] = child0->cst[i] + child1->cst[i] + carry;
                carry = (res[i] < child0->cst[i] || (carry == 1 && res[i] == child0->cst[i])) ? 1 : 0;
            }
            if (width % 64 == 0) {
                res[nlimbs - 1] = child0->cst[nlimbs - 1] + child1->cst[nlimbs - 1] + carry;
            }
            else {
                res[nlimbs - 1] = (child0->cst[nlimbs - 1] + child1->cst[nlimbs - 1] + carry) % (1ULL << (width % 64));
            }
        }
        else {
            assert(false);
        }
        return Const(res, nlimbs, width);
    }
    if (child1 != NULL) {
        return Node::OpNode(op, {child0, child1});
    }
    else {
        return Node::OpNode(op, {child0});
    }
}


void Node::dump(const char * filename) {
    std::set<Node *> reachableNodes;
    fillReachableNodes(this, reachableNodes);
    dumpNodes(filename, reachableNodes);
}


Node & Node::operator&(Node & other) {
    return makeBitwiseNode(BAND, this, &other);
}


Node & Node::operator|(Node & other) {
    return makeBitwiseNode(BOR, this, &other);
}


Node & Node::operator^(Node & other) {
    return makeBitwiseNode(BXOR, this, &other);
}


Node & Node::operator~() {
    return makeBitwiseNode(BNOT, this, NULL);
}


Node & Node::operator+(Node & other) {
    return makeBitwiseNode(PLUS, this, &other);
}


Node & Node::operator-(Node & other) {
    if (propagateCstOnBuild() && nature == CONST && other.nature == CONST) {
        uint64_t res[nlimbs];
        int32_t carry = 1;
        for (int32_t i = 0; i < nlimbs; i += 1) {
            uint64_t inv = ~other.cst[i];
            res[i] = cst[i] + inv + carry;
            carry = (res[i] < cst[i] || (carry == 1 && res[i] == cst[i])) ? 1 : 0;
        }
        if (width % 64 != 0) {
            res[nlimbs - 1] = res[nlimbs - 1] % (1ULL << (width % 64));
        }
        return Const(res, nlimbs, width);
    }
    return *this + (-other);
}


Node & Node::operator-() {
    if (propagateCstOnBuild() && nature == CONST) {
        uint64_t res[nlimbs];
        int32_t carry = 1;
        for (int32_t i = 0; i < nlimbs; i += 1) {
            uint64_t inv = ~cst[i];
            res[i] = inv + carry;
            carry = (res[i] < inv) ? 1 : 0;
        }
        if (width % 64 != 0) {
            res[nlimbs - 1] = res[nlimbs - 1] % (1ULL << (width % 64));
        }
        return Const(res, nlimbs, width);
    }
    std::vector<Node *> args(1, this);
    return Node::OpNode(UMINUS, args);
}


// Shift amount to use for a constant amount given as a node: shifting by more than
// the width gives the same result as shifting by width + 1 (which keeps the warning),
// and avoids an overflow when the amount does not fit in an int32_t
static int32_t clampShiftAmount(uint64_t amount, int32_t width) {
    if (amount > (uint64_t) width) {
        return width + 1;
    }
    return (int32_t) amount;
}


static void checkShiftAmount(int32_t shval) {
    if (shval < 0) {
        std::cerr << "*** Error: negative shift value (" << shval << ")" << std::endl;
        exit(EXIT_FAILURE);
    }
}


// We guaranty that the node used for the shift value is always identical for a given amount
// In particular, it does not depend on the width of this value (which can be non-existant)
Node & Node::operator<<(Node & other) {
    if (other.nature != CONST) {
        return Node::OpNode(SLSHL, {this, &other});
    }
    assert(other.nlimbs == 1);
    return *this << clampShiftAmount(other.cst[0], width);
}


Node & Node::operator<<(int32_t shval) {
    checkShiftAmount(shval);
    if (shval > width) {
        std::cout << "*** Warning: shift value (" << shval << ") > bit width of expression (" << width << ")" << std::endl;
    }

    if (propagateCstOnBuild() && nature == CONST) {
        uint64_t res[nlimbs];
        int32_t limb_shift = shval / 64;
        int32_t limb_rem = shval % 64;
        if (limb_rem == 0) {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                if (i - limb_shift < 0) {
                    res[i] = 0ULL;
                }
                else {
                    res[i] = cst[i - limb_shift];
                }
            }
        }
        else {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                if (i - limb_shift < 0) {
                    res[i] = 0ULL;
                }
                else if (i - limb_shift == 0) {
                    res[i] = cst[0] << limb_rem;
                }
                else {
                    res[i] = (cst[i - limb_shift] << limb_rem) | (cst[i - limb_shift - 1] >> (64 - limb_rem));
                }
            }
        }
        if (width % 64 != 0) {
            res[nlimbs - 1] = res[nlimbs - 1] % (1ULL << (width % 64));
        }

        return Const(res, nlimbs, width);
    }

    Node & sh = Const((uint64_t) shval, bit_width((uint64_t) shval));
    return Node::OpNode(LSHL, {this, &sh});
}


Node & Node::operator>>(Node & other) {
    if (other.nature != CONST) {
        return Node::OpNode(SASHR, {this, &other});
    }
    assert(other.nlimbs == 1);
    return *this >> clampShiftAmount(other.cst[0], width);
}


Node & Node::operator>>(int32_t shval) {
    // Arith Shift Right
    checkShiftAmount(shval);
    if (shval > width) {
        std::cout << "*** Warning: shift value (" << shval << ") > bit width of expression (" << width << ")" << std::endl;
    }

    if (propagateCstOnBuild() && nature == CONST) {
        uint64_t res[nlimbs];
        int32_t limb_shift = shval / 64;
        int32_t limb_rem = shval % 64;
        int32_t mslWidth = ((width - 1) % 64) + 1; // Width of Most Significant Limb
        // Sign word: all ones if the sign bit is set, all zeros otherwise
        uint64_t w;
        if (mslWidth == 64) {
            w = ((int64_t) cst[nlimbs - 1]) >> 63;
        }
        else {
            w = ((int64_t) (cst[nlimbs - 1] << (64 - mslWidth))) >> 63;
        }
        // Limb j of the value sign-extended to an infinite width
        auto extLimb = [&](int32_t j) -> uint64_t {
            if (j >= nlimbs) {
                return w;
            }
            if (j == nlimbs - 1 && mslWidth != 64) {
                return cst[j] | (w << mslWidth);
            }
            return cst[j];
        };
        for (int32_t i = 0; i < nlimbs; i += 1) {
            if (limb_rem == 0) {
                res[i] = extLimb(i + limb_shift);
            }
            else {
                res[i] = extLimb(i + limb_shift) >> limb_rem | extLimb(i + limb_shift + 1) << (64 - limb_rem);
            }
        }
        if (width % 64 != 0) {
            // condition equivalent to mslWidth != 64, so the shift below is always < 64
            res[nlimbs - 1] = res[nlimbs - 1] & ((1ULL << mslWidth) - 1);
        }

        return Const(res, nlimbs, width);
    }

    Node & sh = Const((uint64_t) shval, bit_width((uint64_t) shval));
    return Node::OpNode(ASHR, {this, &sh});
}


Node & LShR(Node & child, Node & shval) {
    if (shval.nature != CONST) {
        return Node::OpNode(SLSHR, {&child, &shval});
    }
    return LShR(child, clampShiftAmount(shval.cst[0], child.width));
}


Node & LShR(Node & child, int32_t shval) {
    checkShiftAmount(shval);
    int32_t width = child.width;
    if (shval > width) {
        std::cout << "*** Warning: shift value (" << shval << ") > bit width of expression (" << width << ")" << std::endl;
    }

    if (propagateCstOnBuild() && child.nature == CONST) {
        int32_t nlimbs = child.nlimbs;
        uint64_t res[nlimbs];
        int32_t limb_shift = shval / 64;
        int32_t limb_rem = shval % 64;
        if (limb_rem == 0) {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                if (i + limb_shift >= nlimbs) {
                    res[i] = 0ULL;
                }
                else {
                    res[i] = child.cst[i + limb_shift];
                }
            }
        }
        else {
            for (int32_t i = 0; i < nlimbs; i += 1) {
                if (i + limb_shift >= nlimbs) {
                    res[i] = 0ULL;
                }
                else if (i + limb_shift == nlimbs - 1) {
                    res[i] = child.cst[nlimbs - 1] >> limb_rem;
                }
                else {
                    res[i] = child.cst[i + limb_shift] >> limb_rem | child.cst[i + limb_shift + 1] << (64 - limb_rem);
                }
            }
        }
        if (width % 64 != 0) {
            res[nlimbs - 1] = res[nlimbs - 1] & ((1ULL << (width % 64)) - 1);
        }
        return Const(res, nlimbs, width);
    }

    Node & sh = Const((uint64_t) shval, bit_width((uint64_t) shval));

    return Node::OpNode(LSHR, {&child, &sh});
}


Node & RotateRight(Node & child, Node & shval) {
    if (shval.nature != CONST) {
        std::cerr << "***Error: Second operand of a RotateRight operation can only be a constant" << std::endl;
        exit(EXIT_FAILURE);
    }
    return RotateRight(child, shval.cst[0]);
}


Node & RotateRight(Node & child, int32_t shval) {
    int32_t width = child.width;
    if (shval >= width) {
        std::cout << "*** Warning: shift value (" << shval << ") >= bit width of expression (" << width << ")" << std::endl;
    }

    return Concat(Extract(shval - 1, 0, child), Extract(width - 1, shval, child));
}


Node & Node::operator*(Node & other) {
    checkSameWidth("*", *this, other);
    if (propagateCstOnBuild() && nature == CONST && other.nature == CONST) {
        return imul(*this, other);
    }
    return Node::OpNode(IMUL, {this, &other});
}


std::string Node::toString() const {
    return expPrint(false, false);
}


std::string Node::verbatimPrint() const {
    return expPrint(false, true);
}


std::string Node::printCst() const {
    if (nlimbs == 0) {
        return "";
    }

    std::string s = std::string("0x");
    {
        int32_t limbWidth;
        if (width % 64 == 0) {
            limbWidth = 16;
        }
        else {
            limbWidth = (width - (width / 64) * 64);
            if (limbWidth % 4 == 0) {
                limbWidth = limbWidth / 4;
            }
            else {
                limbWidth = limbWidth / 4 + 1;
            }
        }
        std::stringstream stream;
        stream << std::setfill('0') << std::setw(limbWidth) << std::hex << cst[nlimbs - 1];
        s += stream.str();
    }

    for (int32_t i = nlimbs - 2; i >= 0; i -= 1) {
        std::stringstream stream;
        stream << std::setfill('0') << std::setw(16) << std::hex << cst[i];
        s += stream.str();
    }
    return s;
}


std::string Node::expPrint(bool parNeeded, bool verbatim) const {
    if (nature == SYMB) {
        return *symb;
    }
    else if (nature == CONST) {

        if (verbatim) {
            return std::string("Const(") + printCst() + ", " + std::to_string(width) + ")";
        }
        else {
            return printCst();
        }
    }
    else if (nature == STR) {
        return *strn;
    }

    // OpNode
    assert(nature == OP);
    if (op == BNOT) {
        return std::string("~") + children->at(0)->expPrint(true, verbatim);
    }
    else if (op == UMINUS) {
        return std::string("-") + children->at(0)->expPrint(true, verbatim);
    }
    else if (op == ZEXT) {
        return std::string("ZeroExt(") + children->at(0)->printCst() + ", " + children->at(1)->expPrint(false, verbatim) + ")";
    }
    else if (op == SEXT) {
        return std::string("SignExt(") + children->at(0)->printCst() + ", " + children->at(1)->expPrint(false, verbatim) + ")";
    }
    else if (op == CONCAT) {
        std::string res = "Concat(";
        for (int32_t i = children->size() - 1; i > 0; i -= 1) {
            res += children->at(i)->expPrint(false, verbatim) + ", ";
        }
        res += children->at(0)->expPrint(false, verbatim) + ")";
        return res;
    }
    else if (op == EXTRACT) {
        return std::string("Extract(") + children->at(0)->printCst() + ", " + children->at(1)->printCst() + ", " + children->at(2)->expPrint(false, verbatim) + ")";
    }
    else if (op == ARRAY) {
        return *children->at(0)->strn + "[" + children->at(1)->expPrint(false, verbatim) + "]";
    }
    else if (op == LSHR) {
        return std::string("LShR(") + children->at(0)->expPrint(false, verbatim) + ", " + children->at(1)->printCst() + ")";
    }
    else if (op == ASHR) {
        std::string res = children->at(0)->expPrint(false, verbatim) + " >> " + children->at(1)->printCst();
        if (parNeeded) {
            res = std::string("(") + res + ")";
        }
        return res;
    }
    else if (op == LSHL) {
        std::string res = children->at(0)->expPrint(false, verbatim) + " << " + children->at(1)->printCst();
        if (parNeeded) {
            res = std::string("(") + res + ")";
        }
        return res;
    }
    else if (op == SLSHR) {
        return std::string("SLShR(") + children->at(0)->expPrint(false, verbatim) + ", " + children->at(1)->expPrint(false, verbatim) + ")";
    }
    else if (op == SASHR) {
        std::string res = children->at(0)->expPrint(false, verbatim) + " s>> " + children->at(1)->expPrint(true, verbatim);
        if (parNeeded) {
            res = std::string("(") + res + ")";
        }
        return res;
    }
    else if (op == SLSHL) {
        std::string res = children->at(0)->expPrint(false, verbatim) + " s<< " + children->at(1)->expPrint(true, verbatim);
        if (parNeeded) {
            res = std::string("(") + res + ")";
        }
        return res;
    }

    else if (op == GMUL) {
        std::string res = "GMul(";
        for (int32_t i = 0; i < (int32_t) children->size() - 1; i += 1) {
            res += children->at(i)->expPrint(false, verbatim) + ", ";
        }
        res += children->at(children->size() - 1)->expPrint(false, verbatim) + ")";
        return res;
    }
    else if (op == GPOW) {
        return std::string("GPow(") + children->at(0)->expPrint(false, verbatim) + ", " + children->at(1)->expPrint(false, verbatim) + ")";
    }
    else if (op == GLOG) {
        return std::string("GLog(") + children->at(0)->expPrint(false, verbatim) + ")";
    }
    else if (op == GEXP) {
        return std::string("GExp(") + children->at(0)->expPrint(false, verbatim) + ")";
    }

    std::string res = "";
    for (int32_t idx = 0; idx < (int32_t) children->size(); idx += 1) {
        res += children->at(idx)->expPrint(true, verbatim);
        if (idx != (int32_t) children->size() - 1) {
            res += std::string(" ") + Node::op2strOp(op) + " ";
        }
    }
    if (parNeeded) {
        res = std::string("(") + res + ")";
    }
    return res;
}


std::ostream & operator<<(std::ostream & strm, const Node & n) {
    return strm << n.toString();
}


Node & Symb(const char * symb, char symbType, int32_t width, int32_t shareNum, Node * origSecret, Node * pseudoShareEq) {
    std::string s(symb);
    for (char ch : Node::forbiddenChars) {
        if (s.find(ch) != std::string::npos) {
            std::cerr << "*** Error: symbol name (" << s << ") cannot contain the '" << ch << "' character" << std::endl;
            exit(EXIT_FAILURE);
        }
    }
    if (ctx().symb2node.contains(s)) {
        std::cerr << "*** Error: symbol " << s << " has already been defined" << std::endl;
        exit(EXIT_FAILURE);
    }
    return SymbInternal(s, symbType, width, shareNum, origSecret, pseudoShareEq);
}


Node & SymbInternal(std::string symb, char symbType, int32_t width, int32_t shareNum, Node * origSecret, Node * pseudoShareEq) {
    // FIXME: check width ?
    return Node::SymbNode(symb, symbType, width, shareNum, origSecret, pseudoShareEq);
}


Node & SymbInternal(std::string symb, char symbType, int32_t width) {
    return SymbInternal(symb, symbType, width, 0, NULL, NULL);
}


Node & Const(uint64_t * cst, int32_t nlimbs, int32_t width) {
    if (nlimbs == 1) {
        return Const(cst[0], width);
    }
    return Node::ConstNode(cst, nlimbs, width);
}


Node & Const(uint64_t cst, int32_t width, bool extendMSB) {
    // We want to accept constants in the interval [-2^(width - 1); 2^width - 1]
    // if the width is 64, the constant can necessarily be represented
    // if the width is less and the higher bit is 0, the constant is a positive value
    // if the width is less and the higher bit is 1, either the constant is a positive value greater than 0x8000000000000000
    // or a negative number. As we cannot know, we suppose it is a negative value since it is the only way to deal with them
    // In that case, we check that this negative value can be represented on width bits, and compute the associated positive value
    // Note: value -4 on 8 bits is encoded as 0xFC (= 252) in the cst field, similarly to the python implementation,
    //       whereas the value passed as parameter is 0xFFFFFFFFFFFFFFFC
    if (width > 64) {
        return Node::ConstNode(cst, width, extendMSB);
    }
    else if (width == 64) {
        return Node::ConstNode(cst, width);
    }
    else if ((cst & 0x8000000000000000) == 0) {
        // width < 64 and positive
        if (bit_width(cst) > width) {
            std::cerr << "*** Error: constant " << cst << " cannot be coded on " << width << " bits" << std::endl;
            std::cerr << "bit_width(" << cst << ") = " << bit_width(cst) << std::endl;
            assert(false);
        }
        return Node::ConstNode(cst, width);
    }
    else {
        // width < 64 and negative
        if ((int64_t) cst < -(1LL << (width - 1))) {
            std::cerr << "*** Error: constant " << cst << " cannot be coded on " << width << " bits" << std::endl;
            assert(false);
        }
        // Storing positive value
        cst = cst % (1ULL << width);
        return Node::ConstNode(cst, width);
    }
}


Node & Str(const std::string & s) {
    return Node::StrNode(s);
}


Node & ConstNodeFromConcat(const std::vector<Node *> & children) {
    int32_t width = 0;
    for (int32_t i = 0; i < (int32_t) children.size(); i += 1) {
        assert(children[i]->nature == CONST);
        width += children[i]->width;
    }
    int32_t nbLimbs = width / 64;
    if (nbLimbs * 64 != width) {
        nbLimbs += 1;
    }

    uint64_t res[nbLimbs];
    std::fill_n(res, nbLimbs, 0);
    int32_t limbIdx = 0;
    int32_t bitIdx = 0;
    for (int32_t i = 0; i < (int32_t) children.size(); i += 1) {
        Node * child = children[i];
        int32_t remBits = child->width;
        for (int32_t j = 0; j < child->nlimbs; j += 1) {
            if (remBits >= 64) {
                if (bitIdx == 0) {
                    res[limbIdx] = child->cst[j];
                    limbIdx += 1;
                }
                else {
                    res[limbIdx] |= child->cst[j] << bitIdx;
                    res[limbIdx + 1] = child->cst[j] >> (64 - bitIdx);
                    limbIdx += 1;
                }
                remBits -= 64;
            }
            else {
                if (bitIdx + remBits > 64) {
                    res[limbIdx] |= child->cst[j] << bitIdx;
                    remBits -= 64 - bitIdx;
                    res[limbIdx + 1] = child->cst[j] >> (64 - bitIdx);
                    bitIdx = remBits;
                    limbIdx += 1;
                    remBits = 0;
                }
                else {
                    res[limbIdx] |= child->cst[j] << bitIdx;
                    if (bitIdx + remBits == 64) {
                        limbIdx += 1;
                        bitIdx = 0;
                    }
                    else {
                        bitIdx += remBits;
                    }
                    remBits = 0;
                }
            }
        }
        assert(remBits == 0);
    }
    return Const(res, nbLimbs, width);
}


Node & Concat(const std::vector<Node *> & children) {
    if (children.size() == 1) {
        return *children[0];
    }

    if (propagateCstOnBuild()) {
        bool allChildrenCst = true;
        for (const auto & child : children) {
            if (child->nature != CONST) {
                allChildrenCst = false;
                break;
            }
        }
        if (allChildrenCst) {
            return ConstNodeFromConcat(children);
        }
    }

    std::vector<Node *> nodeChildren(children.begin(), children.end());
    return Node::OpNode(CONCAT, nodeChildren);
}

/*
std::vector<Node *> variableArgs;
template <typename T> Node & Concat(T t) {
    variableArgs.push_back(&t);
    return Concat(variableArgs);
}


template<typename T, typename... Args>
Node & Concat(T t, Args... args) {
    static int i = 0;
    i += 1;
    variableArgs.push_back(&t);
    Node & res = Concat(args...);
    i -= 1;
    if (i == 0) {
        variableArgs.clear();
    }
    return res;
}
*/


Node & Concat(Node & n0, Node & n1) {
    return Concat({&n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2) {
    return Concat({&n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3) {
    return Concat({&n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4) {
    return Concat({&n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5) {
    return Concat({&n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6) {
    return Concat({&n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7) {
    return Concat({&n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8) {
    return Concat({&n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9) {
    return Concat({&n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9, Node & n10) {
    return Concat({&n10, &n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9, Node & n10, Node & n11) {
    return Concat({&n11, &n10, &n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9, Node & n10, Node & n11, Node & n12) {
    return Concat({&n12, &n11, &n10, &n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9, Node & n10, Node & n11, Node & n12, Node & n13) {
    return Concat({&n13, &n12, &n11, &n10, &n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9, Node & n10, Node & n11, Node & n12, Node & n13, Node & n14) {
    return Concat({&n14, &n13, &n12, &n11, &n10, &n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


Node & Concat(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7, Node & n8, Node & n9, Node & n10, Node & n11, Node & n12, Node & n13, Node & n14, Node & n15) {
    return Concat({&n15, &n14, &n13, &n12, &n11, &n10, &n9, &n8, &n7, &n6, &n5, &n4, &n3, &n2, &n1, &n0});
}


/* Used also by simplify */
/* FIXME: how to limit to the scope to internal uses? */
Node & ConstNodeFromExtract(int32_t msb, int32_t lsb, const Node & n) {
    assert(n.nature == CONST);
    if (n.nlimbs == 1) {
        if (msb - lsb + 1 == 64) {
            return Const(n.cst[0], 64);
        }
        else {
            return Const((n.cst[0] >> lsb) & ((1ULL << (msb - lsb + 1)) - 1), msb - lsb + 1);
        }
    }
    else {
        int32_t width = msb - lsb + 1;
        int32_t nbLimbs = width / 64;
        if (nbLimbs * 64 != width) {
            nbLimbs += 1;
        }

        uint64_t res[nbLimbs];
        int32_t limbIdx = lsb / 64;
        int32_t bitIdx = lsb % 64;
        int32_t remBits = width;
        for (int32_t i = 0; i < nbLimbs; i += 1) {
            if (bitIdx == 0) {
                res[i] = n.cst[limbIdx];
                limbIdx += 1;
                if (remBits < 64) {
                    res[i] &= ((1ULL << remBits) - 1);
                    remBits = 0;
                }
                else {
                    remBits -= 64;
                }
            }
            else {
                if (remBits + bitIdx > 64) {
                    res[i] = n.cst[limbIdx] >> bitIdx;
                    res[i] |= n.cst[limbIdx + 1] << (64 - bitIdx);
                    limbIdx += 1;
                    if (remBits < 64) {
                        res[i] &= ((1ULL << remBits) - 1);
                        remBits = 0;
                    }
                    else {
                        remBits -= 64;
                    }
                }
                else {
                    res[i] = (n.cst[limbIdx] >> bitIdx) & ((1ULL << remBits) - 1);
                }
            }
        }
        return Const(res, nbLimbs, width);
    }
}


Node & Extract(Node & msbNode, Node & lsbNode, Node & child) {
    if (msbNode.nature != CONST || lsbNode.nature != CONST) {
        std::cerr << "*** Error: msb and lsb parameters of Extract must be integer constants" << std::endl;
        exit(EXIT_FAILURE);
    }

    int32_t msb = msbNode.cst[0];
    int32_t lsb = lsbNode.cst[0];

    if (msb < lsb) {
        std::cerr << "*** Error: msb must be greater than or equal to lsb" << std::endl;
        exit(EXIT_FAILURE);
    }

    if (msb < 0 or msb >= child.width or lsb < 0 or lsb >= child.width) {
        std::cerr << "*** Error: msb and lsb parameters must be comprised between 0 and " << (child.width - 1) << std::endl;
        exit(EXIT_FAILURE);
    }

    if (propagateCstOnBuild() and child.nature == CONST) {
        return ConstNodeFromExtract(msb, lsb, child);
    }

    if (simplifyExtractOnBuild()) {
        if (lsb == 0 && msb == child.width - 1) {
            return child;
        }

        if (child.op == EXTRACT) {
            Node & gLsbNode = *child.children->at(1);
            int32_t gLsb = (int32_t) gLsbNode.cst[0];
            Node & gchild = *child.children->at(2);
            return Extract(msb + gLsb, lsb + gLsb, gchild);
        }

        if (child.op == CONCAT) {
            Node & concatNode = child;
            int32_t startBitIdx = lsb;
            int32_t removedBitsOnRight = 0;
            int32_t i = 0;
            while (concatNode.children->at(i)->width <= startBitIdx) {
                Node & concatChild = *concatNode.children->at(i);
                int32_t concatChildWidth = concatChild.width;
                startBitIdx -= concatChildWidth;
                removedBitsOnRight += concatChildWidth;
                i += 1;
            }

            int32_t startChildIdx = i;
            int32_t endBitIdx = msb - removedBitsOnRight;

            i = startChildIdx;
            int32_t currBitIdx = concatNode.children->at(i)->width - 1;
            while (currBitIdx < endBitIdx) {
                i += 1;
                currBitIdx += concatNode.children->at(i)->width;
            }
            int32_t endChildIdx = i;

            if (startChildIdx == endChildIdx) {
                if (startBitIdx == 0 && endBitIdx == concatNode.children->at(startChildIdx)->width - 1) {
                    return *concatNode.children->at(startChildIdx);
                }
                else {
                    return Extract(endBitIdx, startBitIdx, *concatNode.children->at(startChildIdx));
                }
            }

            if (startBitIdx == 0 && endBitIdx == currBitIdx) {
                std::vector<Node *>::iterator it = concatNode.children->begin();
                std::vector<Node *> concatChildren(it + startChildIdx, it + endChildIdx + 1);
                return Concat(concatChildren);
            }

            if (startChildIdx > 0 || endChildIdx < (int32_t) concatNode.children->size() - 1) {
                std::vector<Node *>::iterator it = concatNode.children->begin();
                std::vector<Node *> concatChildren(it + startChildIdx, it + endChildIdx + 1);
                Node & newConcatNode = Concat(concatChildren);
                Node & newMsbNode = Node::ConstNodeAuto(endBitIdx);
                Node & newLsbNode = Node::ConstNodeAuto(startBitIdx);
                return Node::OpNode(EXTRACT, {&newMsbNode, &newLsbNode, &newConcatNode});
            }
        }
    }

    if (msb == lsb and child.extractBit[lsb] != NULL) {
        return *child.extractBit[lsb];
    }

    Node & n = Node::OpNode(EXTRACT, {&msbNode, &lsbNode, &child});
    if (msb == lsb) {
        if (ctx().memoryStrategy == KEEP_NODES || !ctx().modeTempNode || ctx().toDelete.contains(&child) || !ctx().toDelete.contains(&n)) {
            child.extractBit[lsb] = &n;
        }
    }

    return n;
}


Node & Extract(int32_t msb, int32_t lsb, Node & child) {
    Node & msbNode = Const((uint64_t) msb, bit_width((uint64_t) msb));
    Node & lsbNode = Const((uint64_t) lsb, bit_width((uint64_t) lsb));
    return Extract(msbNode, lsbNode, child);
}


Node & ConstNodeFromZeroExt(int32_t numZeros, Node & n) {
    assert(n.nature == CONST);
    int32_t width = n.width + numZeros;
    int32_t nbLimbs = width / 64;
    if (nbLimbs * 64 != width) {
        nbLimbs += 1;
    }

    uint64_t res[nbLimbs];
    int32_t remBits = numZeros;
    int32_t bitIdx = n.width % 64;

    for (int32_t i = 0; i < n.nlimbs - 1; i += 1) {
        res[i] = n.cst[i];
    }
    if (bitIdx == 0) {
        res[n.nlimbs - 1] = n.cst[n.nlimbs - 1];
    }
    else if (bitIdx + remBits < 64) {
        res[n.nlimbs - 1] = n.cst[n.nlimbs - 1];
        remBits = 0;
    }
    else {
        res[n.nlimbs - 1] = n.cst[n.nlimbs - 1];
        remBits -= (64 - bitIdx);
    }

    int32_t limbIdx = n.nlimbs;
    while (remBits >= 64) {
        res[limbIdx] = 0ULL;
        limbIdx += 1;
        remBits -= 64;
    }

    if (remBits > 0) {
        res[limbIdx] = 0ULL;
    }

    return Const(res, nbLimbs, width);
}


Node & ZeroExt(Node & numZeros, Node & child) {
    if (numZeros.nature != CONST) {
        std::cerr << "*** Error: numZeros parameter of ZeroExt must be an integer constant" << std::endl;
        exit(EXIT_FAILURE);
    }
    return ZeroExt(numZeros.cst[0], child);
}


Node & ZeroExt(int32_t numZeros, Node & child) {
    if (numZeros <= 0) {
        std::cerr << "*** Error: numZeros parameter of ZeroExt must be greater than 0" << std::endl;
        exit(EXIT_FAILURE);
    }

    if (propagateCstOnBuild() and child.nature == CONST) {
        return ConstNodeFromZeroExt(numZeros, child);
    }

    return Node::OpNode(CONCAT, {&child, &Const(0ULL, numZeros)});
}


Node & SignExt(Node & numSignBits, Node & child) {
    if (numSignBits.nature != CONST) {
        std::cerr << "*** Error: numSignBits parameter of SignExt must be an integer constant" << std::endl;
        exit(EXIT_FAILURE);
    }
    return SignExt(numSignBits.cst[0], child);
}


Node & SignExt(int32_t numSignBits, Node & child) {
    if (numSignBits <= 0) {
        std::cerr << "*** Error: numSignBits parameter of SignExt must be greater than 0" << std::endl;
        exit(EXIT_FAILURE);
    }

    if (propagateCstOnBuild() and child.nature == CONST) {
        int32_t width = child.width + numSignBits;
        int32_t nbLimbs = width / 64;
        if (nbLimbs * 64 != width) {
            nbLimbs += 1;
        }

        uint64_t res[nbLimbs];
        int32_t li = (child.width - 1) / 64;
        int32_t bi = (child.width - 1) % 64;
        uint64_t v = child.cst[li] >> bi;
        int64_t m = (int64_t) v << 63;
        int32_t remBits = numSignBits;
        int32_t bitIdx = child.width % 64;

        for (int32_t i = 0; i < child.nlimbs - 1; i += 1) {
            res[i] = child.cst[i];
        }
        if (bitIdx == 0) {
            res[child.nlimbs - 1] = child.cst[child.nlimbs - 1];
        }
        else if (bitIdx + remBits < 64) {
            res[child.nlimbs - 1] = child.cst[child.nlimbs - 1] | (uint64_t) (m >> (remBits)) >> (64 - bitIdx - remBits);
            remBits = 0;
        }
        else {
            res[child.nlimbs - 1] = child.cst[child.nlimbs - 1] | (m >> (64 - bitIdx));
            remBits -= (64 - bitIdx);
        }

        int32_t limbIdx = child.nlimbs;
        while (remBits >= 64) {
            res[limbIdx] = (uint64_t) (m >> 63);
            limbIdx += 1;
            remBits -= 64;
        }

        if (remBits > 0) {
            res[limbIdx] = (m >> 63) & ((1ULL << remBits) - 1);
        }

        return Const(res, nbLimbs, width);
    }

    std::vector<Node *> childrenList;
    childrenList.push_back(&child);
    Node & e = Extract(child.width - 1, child.width - 1, child);
    for (int32_t i = 0; i < numSignBits; i += 1) {
        childrenList.push_back(&e);
    }
    return Node::OpNode(CONCAT, childrenList);
}


Node & GMul(std::vector<Node *> children) {
    assert(children.size() >= 2);
    for (auto c : children) {
        checkWidth8("GMul", *c);
    }
    bool allChildrenCst = true;
    for (auto c : children) {
        if (c->nature != CONST) {
            allChildrenCst = false;
            break;
        }
    }
    if (propagateCstOnBuild() and allChildrenCst) {
        Node * res = children[0];
        for (int32_t idx = 1; idx < (int32_t) children.size(); idx += 1) {
            res = &gmul(*res, *children[idx]);
        }
        return *res;
    }
    return Node::OpNode(GMUL, children);
}


/*
template <typename T> Node & GMul(T t) {
    variableArgs.push_back(&t);
    return GMul(variableArgs);
}


template<typename T, typename... Args>
Node & GMul(T t, Args... args) {
    static int i = 0;
    i += 1;
    variableArgs.push_back(&t);
    Node & res = GMul(args...);
    i -= 1;
    if (i == 0) {
        variableArgs.clear();
    }
    return res;
}
*/


Node & GMul(Node & n0, Node & n1) {
    return GMul({&n0, &n1});
}


Node & GMul(Node & n0, Node & n1, Node & n2) {
    return GMul({&n0, &n1, &n2});
}


Node & GMul(Node & n0, Node & n1, Node & n2, Node & n3) {
    return GMul({&n0, &n1, &n2, &n3});
}


Node & GMul(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4) {
    return GMul({&n0, &n1, &n2, &n3, &n4});
}


Node & GMul(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5) {
    return GMul({&n0, &n1, &n2, &n3, &n4, &n5});
}


Node & GMul(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6) {
    return GMul({&n0, &n1, &n2, &n3, &n4, &n5, &n6});
}


Node & GMul(Node & n0, Node & n1, Node & n2, Node & n3, Node & n4, Node & n5, Node & n6, Node & n7) {
    return GMul({&n0, &n1, &n2, &n3, &n4, &n5, &n6, &n7});
}


Node & GPow(Node & c0, Node & c1) {
    checkWidth8("GPow", c0);
    checkWidth8("GPow", c1);
    if (propagateCstOnBuild() and c0.nature == CONST and c1.nature == CONST) {
        return gpow(c0, c1);
    }
    return Node::OpNode(GPOW, {&c0, &c1});
}


Node & GLog(Node & child) {
    checkWidth8("GLog", child);
    if (propagateCstOnBuild() and child.nature == CONST) {
        return glog(child);
    }
    return Node::OpNode(GLOG, {&child});
}


Node & GExp(Node & child) {
    checkWidth8("GExp", child);
    if (propagateCstOnBuild() and child.nature == CONST) {
        return gexp(child);
    }
    return Node::OpNode(GEXP, {&child});
}


Node & imul(Node & n0, Node & n1) {
    assert(n0.width == n1.width);
    return Const(imulInt(n0.cst[0], n1.cst[0], n0.width), n0.width);
}


uint64_t imulInt(uint64_t a, uint64_t b, int32_t w) {
    assert(w <= 64);
    return w == 64 ? (a * b) : (a * b) % (1ULL << w);
}


Node & ipow(Node & n0, Node & n1) {
    assert(n0.width == n1.width);
    return Const(ipowInt(n0.cst[0], n1.cst[0], n0.width), n0.width);
}


uint64_t ipowInt(uint64_t a, uint64_t b, int32_t w) {
    assert(w <= 64);
    uint64_t res = 1;
    uint64_t base = a;
    uint64_t exp = b;
    while (exp > 0) {
        if ((exp & 1) != 0) {
            res *= base;
        }
        base *= base;
        exp >>= 1;
    }
    if (w == 64) {
        return res;
    }
    else {
        return res & ((1ULL << w) - 1);
    }
}


Node & gmul(Node & n0, Node & n1) {
    assert(n0.width == 8 and n1.width == 8);
    return Const(gmulInt(n0.cst[0], n1.cst[0]), 8);
}


// Multiplication in GF(2^8) without tables (used to build the tables)
static uint64_t gmulIntNoTable(uint64_t a, uint64_t b) {
    uint64_t p = 0;
    for (int32_t i = 0; i < 8; i += 1) {
        p = (((b & 1) * 0xff) & a) ^ p;
        a = ((a << 1) & 0xff) ^ ((((a & 0x80) >> 7) * 0xff) & Node::gfIrr);
        b >>= 1;
    }
    return p;
}


// Exp and log tables in GF(2^8), built on the first use:
// exp[i] = gfBase^i (exp[255] = 1), log[gfBase^i] = i for 1 <= i <= 254, log[0] = log[1] = 0
struct GfTables {
    uint8_t exp[256];
    uint8_t log[256];
    GfTables() {
        uint64_t p = 1;
        for (int32_t i = 0; i < 256; i += 1) {
            exp[i] = (uint8_t) p;
            p = gmulIntNoTable(p, Node::gfBase);
        }
        log[0] = 0;
        for (int32_t i = 254; i >= 0; i -= 1) {
            log[exp[i]] = (uint8_t) i;
        }
        assert(exp[255] == 1);
    }
};


static const GfTables & gfTables() {
    static const GfTables t;
    return t;
}


uint64_t gmulInt(uint64_t a, uint64_t b) {
    assert(a < 256);
    assert(b < 256);
    if (a == 0 || b == 0) {
        return 0;
    }
    const GfTables & t = gfTables();
    return t.exp[(t.log[a] + t.log[b]) % 255];
}


Node & gpow(Node & n0, Node & n1) {
    assert(n0.width == 8 and n1.width == 8);
    return Const(gpowInt(n0.cst[0], n1.cst[0]), 8);
}


uint64_t gpowInt(uint64_t a, uint64_t b) {
    assert(a < 256);
    assert(b < 256);
    if (a == 0) {
        return b == 0 ? 1 : 0;
    }
    const GfTables & t = gfTables();
    return t.exp[(t.log[a] * b) % 255];
}


Node & gexp(Node & n) {
    assert(n.width == 8);
    return Const(gexpInt(n.cst[0]), 8);
}


uint64_t gexpInt(uint64_t a) {
    assert(a < 256);
    return gfTables().exp[a];
}


Node & glog(Node & n) {
    assert(n.width == 8);
    return Const(glogInt(n.cst[0]), 8);
}


// Note: log(0) and log(1) are 0
uint64_t glogInt(uint64_t a) {
    assert(a < 256);
    return gfTables().log[a];
}


bool isZero(uint64_t * v, int32_t width) {
    int32_t nbLimbs = width / 64;
    if (nbLimbs * 64 != width) {
        nbLimbs += 1;
    }
    for (int32_t i = 0; i < nbLimbs; i += 1) {
        if (v[i] != 0) {
            return false;
        }
    }
    return true;
}


bool isAllOne(uint64_t * v, int32_t width) {
    int32_t nbLimbs = width / 64;
    if (nbLimbs * 64 != width) {
        nbLimbs += 1;
    }
    for (int32_t i = 0; i < nbLimbs - 1; i += 1) {
        if (v[i] != 0xFFFFFFFFFFFFFFFFULL) {
            return false;
        }
    }
    if (width % 64 != 0) {
        return (v[nbLimbs - 1] == ((1ULL << (width % 64)) - 1));
    }
    else {
        return v[nbLimbs - 1] == 0xFFFFFFFFFFFFFFFFULL;
    }
}

} // namespace vmsi
/*
void expandConcat() {
    Node & p = Symb("p", 'P', 1, 0, NULL, NULL);
    Node & n = Concat(p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p);
    (void) n;
}
*/
