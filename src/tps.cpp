/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/

#include <algorithm>
#include <cassert>
#include <unordered_map>

#include "context.hpp"
#include "tps.hpp"
#include "node.hpp"
#include "sharing.hpp"
#include "simplify.hpp"
#include "concrev.hpp"
#include "utils_private.hpp"
#include "config.hpp"


namespace vmsi {

std::string secProp2str(SecurityProperty secProp) {
    switch (secProp) {
        case PROP_NONE:
            return "None";
        case TPS:
            return "TPS";
        case NI:
            return "NI";
        case SNI:
            return "SNI";
        case RNI:
            return "RNI";
        case PINI:
            return "PINI";
        case OPINI:
            return "OPINI";
        default:
            assert(false);
    }
}




struct ReplKey {
    Node * node;
    Node * selMask;
    Node * childToReplace;
    Node * maskInverse;
    bool operator==(const ReplKey &) const = default;
};


struct ReplKeyHash {
    size_t operator()(const ReplKey & k) const {
        size_t h = std::hash<Node *>()(k.node);
        h = h * 31 + std::hash<Node *>()(k.selMask);
        h = h * 31 + std::hash<Node *>()(k.childToReplace);
        h = h * 31 + std::hash<Node *>()(k.maskInverse);
        return h;
    }
};


using ReplMemo = std::unordered_map<ReplKey, Node *, ReplKeyHash>;


// State of the module, stored in the current context
struct TpsState : ModuleState {
    // Contents of the inverse arrays created by getInverseArray()
    std::map<std::string, std::vector<uint8_t>> inverseArraysContent;
    // Memo of the replacements, kept between calls: the same replacement is often
    // performed for several tuples (e.g. when checking a gadget).
    // Only used for TPS: measured gains of up to 15% in time for TPS, but losses of
    // about 10% for OPINI (the memo grows without bound).
    // Only valid when nodes are never deleted; cleared by tpsCleanup()
    ReplMemo replMemo;
};


static TpsState & tpsState() {
    std::unique_ptr<ModuleState> & st = ctx().tpsState;
    if (st == nullptr) {
        st = std::make_unique<TpsState>();
    }
    return static_cast<TpsState &>(*st);
}


// Returns the array which is the inverse of the permutation arr, creating it if needed.
// The content is computed if the content of arr is known; otherwise the inverse is
// a declared permutation without content
static ArrayExp & getInverseArray(ArrayExp & arr) {
    std::string invName = arr.name + "_inv";
    auto it = ctx().allArrays.find(invName);
    if (it != ctx().allArrays.end()) {
        return *it->second;
    }
    assert(arr.maskPreserving);
    void * content = NULL;
    int32_t size = 0;
    int32_t elemSize = 0;
    if (arr.content != NULL) {
        uint64_t nbElems = 1ULL << arr.inWidth;
        elemSize = arr.elemSize;
        size = (int32_t) (nbElems * elemSize);
        std::vector<uint8_t> & buf = tpsState().inverseArraysContent[invName];
        buf.assign(size, 0);
        for (uint64_t i = 0; i < nbElems; i += 1) {
            uint64_t v = arr.getContent(i);
            if (elemSize == 1) {
                ((uint8_t *) buf.data())[v] = (uint8_t) i;
            }
            else if (elemSize == 2) {
                ((uint16_t *) buf.data())[v] = (uint16_t) i;
            }
            else if (elemSize == 4) {
                ((uint32_t *) buf.data())[v] = (uint32_t) i;
            }
            else {
                ((uint64_t *) buf.data())[v] = i;
            }
        }
        content = buf.data();
    }
    // The constructor checks that the content (if any) is a permutation
    return *new ArrayExp(invName, arr.inWidth, arr.outWidth, 0, size, NULL, content, elemSize, true);
}


// When the mask m is selected and ctr is replaced by m, the other occurrences of m
// must be replaced by the expression of the former m as a function of the new one,
// i.e. by f^-1(m) if ctr = f(m). Swapping ctr and m is only correct when f is an
// involution (e.g. a chain of '^' and '~'), but not for '+' for instance:
// in (m + k) + (k - m), replacing m + k by m requires to replace the other m by m - k.
// f^-1 is built by going down from ctr to m. Each node on the path has exactly one
// child containing m, the other children (S) do not contain m:
// - '^':   f(m) = g(m) ^ XOR(S)  ->  apply ^ XOR(S)
// - '+':   f(m) = g(m) + SUM(S)  ->  apply - SUM(S)
// - '~', unary '-': self-inverse
// - permutation array T: apply T^-1
// ctr is a masking occurrence of m, so by construction (see Node::OpNode) f is always
// invertible: ctr is a '^' or '+' node, and the path from ctr to m only contains '^', '+',
// '~', unary '-' and permutation arrays, with m in exactly one child of each node
static Node & getMaskInverse(Node & ctr, Node & mask) {
    Node * acc = &mask;
    Node * cur = &ctr;
    while (cur != &mask) {
        assert(cur->nature == OP);
        Node * maskChild = NULL;
        std::vector<Node *> others;
        for (Node * c : *cur->children) {
            bool containsMask = (c == &mask || c->maskingMaskOcc.contains(&mask) || c->otherMaskOcc.contains(&mask));
            if (containsMask) {
                assert(maskChild == NULL);
                maskChild = c;
            }
            else {
                others.push_back(c);
            }
        }
        assert(maskChild != NULL);
        if (cur->op == BXOR) {
            others.push_back(acc);
            acc = &Node::OpNode(BXOR, others);
        }
        else if (cur->op == PLUS) {
            Node * sum = (others.size() == 1) ? others[0] : &Node::OpNode(PLUS, others);
            acc = &(*acc - *sum);
        }
        else if (cur->op == BNOT) {
            acc = &~*acc;
        }
        else if (cur->op == UMINUS) {
            acc = &Node::OpNode(UMINUS, {acc});
        }
        else {
            assert(cur->op == ARRAY);
            ArrayExp & arr = ArrayExp::getByName(*cur->children->at(0)->strn);
            assert(arr.maskPreserving && maskChild == cur->children->at(1));
            acc = &getInverseArray(arr)[*acc];
        }
        cur = maskChild;
    }
    return *acc;
}





static Node & getReplacedGraphRec(Node & node, Node & selMask, Node & childToReplace, Node & maskInverse, ReplMemo & memo) {
    if (node.nature != OP) {
        return node;
    }
    ReplKey key{&node, &selMask, &childToReplace, &maskInverse};
    auto it = memo.find(key);
    if (it != memo.end()) {
        return *it->second;
    }
    std::vector<Node *> children;
    for (const auto & child : *node.children) {
        if (child == &selMask) {
            children.push_back(&maskInverse);
            continue;
        }
        if (child == &childToReplace) {
            children.push_back(&selMask);
            continue;
        }
        if (child->maskingMaskOcc.contains(&selMask) || child->otherMaskOcc.contains(&selMask)) {
            Node & newChild = getReplacedGraphRec(*child, selMask, childToReplace, maskInverse, memo);
            children.push_back(&newChild);
        }
        else {
            children.push_back(child);
        }
    }
    Node & n = Node::OpNode(node.op, children);
    memo.emplace(key, &n);
    return n;
}


// Replaces childToReplace by selMask, and the other occurrences of selMask by maskInverse
static Node & getReplacedGraph(Node & node, Node & selMask, Node & childToReplace, Node & maskInverse, SecurityProperty secProp) {
    if (secProp == TPS && ctx().memoryStrategy == KEEP_NODES) {
        return getReplacedGraphRec(node, selMask, childToReplace, maskInverse, tpsState().replMemo);
    }
    ReplMemo memo;
    return getReplacedGraphRec(node, selMask, childToReplace, maskInverse, memo);
}


void tpsCleanup() {
    ctx().tpsState.reset();
}


static Node & removeConstOperandsFromPlusRec(Node & node, std::map<Node *, Node *> & m) {
    if (node.nature != OP or !node.hasPlus) {
        return node;
    }
    std::vector<Node *> children;
    for (const auto & child : *node.children) {
        if (m.contains(child)) {
            children.push_back(m[child]);
            continue;
        }
        if (node.op == PLUS and child->nature == CONST) {
            continue;
        }
        Node & newChild = removeConstOperandsFromPlusRec(*child, m);
        children.push_back(&newChild);
    }
    if (children == *node.children) {
        m[&node] = &node;
        return node;
    }
    if (children.size() == 0) {
        assert(false);
        Node & n = Const(0, node.width);
        m[&node] = &n;
        return n;
    }
    if (node.children->size() != children.size() && children.size() == 1) {
        assert(node.op == PLUS);
        Node & n = *children[0];
        m[&node] = &n;
        return n;
    }
    Node & n = Node::OpNode(node.op, children);
    m[&node] = &n;
    return n;
}


static Node & removeConstOperandsFromPlus(Node & node) {
    if (not node.hasPlus) {
        return node;
    }
    else {
        //std::cout << "RCOFP: " << node << std::endl;
        std::map<Node *, Node *> m;

        Node & res = removeConstOperandsFromPlusRec(node, m);
        //std::cout << "Res  : " << res << std::endl;
        if (&res != &node) {
            //std::cout << "Calling simplify here" << std::endl;
            return simplify(res);
        }
        return node;
    }
}



static bool checkProperty(Node & nodeIn, SecurityProperty secProp, PropParams & params, bool noFalsePositive, bool verbose) {
    if (verbose) {
        std::cout << "# Call func checkProperty on exp " << nodeIn << std::endl;
    }
    
    assert(not noFalsePositive or (secProp == TPS or secProp == NI or secProp == PINI or secProp == OPINI or secProp == RNI)) ;

    int maxShareOcc = 0;
    int diff = 0;
    std::set<int> * outputIndexes = NULL;
    std::set<int> * additionalInputIndexes = NULL;

    if (secProp == NI) {
        maxShareOcc = params.maxShareOcc;
    }
    else if (secProp == RNI) {
        diff = params.diff; // Difference between the order of verification and the n-uplet size
    }
    else if (secProp == PINI) {
        maxShareOcc = params.maxShareOcc;
        outputIndexes = params.outputIndexes;
    }
    else if (secProp == OPINI) {
        maxShareOcc = params.maxShareOcc;
        outputIndexes = params.outputIndexes;
        additionalInputIndexes = params.additionalInputIndexes;
    }


    Node * node = &nodeIn;
    // Simplify made in wrapper
    #if VERIF_REMOVE_CST_IN_ADD
    node = &removeConstOperandsFromPlus(*node);
    #endif

    std::set<Node *> masksTaken;
    int cpt = 0;
    while (true) {
        if (verbose) {
            std::cout << "# Starting iteration " << cpt << std::endl;
            std::cout << "# e = " << *node << std::endl;
        }
        cpt += 1;

        if (secProp == TPS) {
            if (node->secretVarOcc.size() == 0) {
                if (verbose) {
                    std::cout << "# No more secret" << std::endl;
                }
                return true;
            }
        }
        else if (secProp == NI) {
            bool isNI = true;
            for (const auto & [s, val] : node->shareOcc) {
                // val is node->shareOcc.at(s)
                if ((int32_t) val.size() > maxShareOcc) {
                    isNI = false;
                    break;
                }
            }
            if (isNI) {
                return true;
            }
        }
        else if (secProp == RNI) {
            bool isRNI = true;
            for (const auto & [s, shares] : node->shareOcc) {
                // shares is node->shareOcc[s]
                int nbTotalShares = Sharing::getNbShares(*s);
                if ((int32_t) shares.size() + diff >= nbTotalShares) {
                    isRNI = false;
                    break;
                }
            }
            if (isRNI) {
                return true;
            }
        }
        else if (secProp == PINI) {
            //print('# outputIndexes: %s' % ' '.join(map(lambda x: '%d' % x, outputIndexes)))
            std::set<int32_t> internalSharesIndexes;
            for (const auto & [s, shares] : node->shareOcc) {
                for (const auto & [sh, val] : shares) {
                    int32_t num = Sharing::getShareNum(*sh);
                    if (not outputIndexes->contains(num)) {
                        internalSharesIndexes.insert(num);
                    }
                }
            }
            if ((int32_t) internalSharesIndexes.size() <= maxShareOcc) {
                return true;
            }
        }

        if (node->currentlyMasking.size() != 0) {
            if (verbose) {
                std::cout << "# At least one node is currently masking" << std::endl;
            }
            return true;
        }
 
        // Choice of CTR:
        // - Choose m depending of its number of masking and non-masking occurrences
        // - Among the masking occurrences of m, choose CTR that has the minimum number of occurrences 
        // - For this CTR Base, choose the CTR with the max height for the same count
        // FIXME: change map copies to an alias, check that this is ok
        NodeMap<NodeMap<NodeMap<std::pair<uint64_t, int32_t>>>> & maskingMaskOcc = node->maskingMaskOcc;
        #if SEL_MSK_W_NON_MSKNG_OCC
        std::map<Node *, std::set<Node *>> & otherMaskOcc = node->otherMaskOcc;
        #else
        std::set<Node *> & otherMaskOcc = node->otherMaskOcc;
        #endif
        int32_t minOtherOcc = 1000000;
        int32_t minMaskingOcc = 1000000;
        //bool minRootMask = false;
        Node * selMask = NULL;
        for (const auto & [m, v] : maskingMaskOcc) {
            //std::cout << "# debug: trying mask " << *m << std::endl;
            int32_t nbOtherOcc = 0;

            int32_t nbMaskingOcc = v.size();

            #if SEL_MSK_W_NON_MSKNG_OCC
            if (otherMaskOcc.contains(m)) {
                nbOtherOcc = otherMaskOcc[m].size();
            }
            #else
            if (otherMaskOcc.contains(m)) {
                continue;
            }
            #endif

            // FIXME: change the condition nbMaskingOcc == 1 with the fact that the number of maskingOcc has strictly decreased since the last time the mask was taken?
            if (masksTaken.contains(m) && !(nbMaskingOcc == 1 && nbOtherOcc == 0)) {
                continue;
            }
            
            // We don't want to take masks which are direct children of a Concat
            bool rootMask = (node->op == CONCAT && std::find(node->children->begin(), node->children->end(), m) != node->children->end());

            // Heuristic:
            // 1. First, minimize the number of otherOcc
            // 2. For the masks with a min number of otherOcc, minimize the number of maskingOcc
            // (Old heuristic: minimize total number of occurrences)
            // if SEL_MSK_W_MSKNG_OCC is false, nbOtherOcc is always 0 if the mask is taken, so we only minimize the number of maskingOcc
            //if ((!rootMask && minRootMask) || (rootMask == minRootMask && (nbOtherOcc < minOtherOcc || (nbOtherOcc == minOtherOcc && nbMaskingOcc < minMaskingOcc)))) {
            if (!rootMask && (nbOtherOcc < minOtherOcc || (nbOtherOcc == minOtherOcc && nbMaskingOcc < minMaskingOcc))) {
                selMask = m;
                //minRootMask = rootMask;
                minOtherOcc = nbOtherOcc;
                minMaskingOcc = nbMaskingOcc;
            }
        }

        if (selMask == NULL) {
            // Making the maximum number of replacements for OPINI
            if (secProp == OPINI) {
                std::set<int32_t> internalSharesIndexes;
                for (const auto & [s, shares] : node->shareOcc) {
                    for (const auto & [sh, val] : shares) {
                        int32_t num = Sharing::getShareNum(*sh);
                        if (not outputIndexes->contains(num)) {
                            internalSharesIndexes.insert(num);
                        }
                    }
                }
                if ((int32_t) internalSharesIndexes.size() > maxShareOcc) {
                    if (verbose) {
                        std::cout << "# No mask can be taken" << std::endl;
                    }
                    if (noFalsePositive) {
                        if (verbose) {
                            std::cout << "# NoFalsePositive enabled, calling enumeration" << std::endl;
                        }
                        return isOPINIWithExevStep(*node, maxShareOcc, *outputIndexes, *additionalInputIndexes);
                    }
                    else {
                        return false;
                    }
                }

                // We now need to check that we can also simulate the output share indexes with the same indexes as those used for input shares
                for (int num : internalSharesIndexes) {
                    additionalInputIndexes->insert(num);
                }
                return true;
            }

            if (verbose) {
                std::cout << "# No mask can be taken" << std::endl;
            }
            if (noFalsePositive) {
                if (verbose) {
                    std::cout << "# NoFalsePositive enabled, calling enumeration" << std::endl;
                }
                if (secProp == TPS) {
                    return isTPSWithExev(*node);
                }
                else if (secProp == NI) {
                    return isNIWithExev(*node, maxShareOcc);
                }
                else if (secProp == PINI) {
                    return isPINIWithExev(*node, maxShareOcc, *outputIndexes);
                }
                else if (secProp == RNI) {
                    return isRNIWithExev(*node, diff);
                }
            }
            return false;
        }

        if (verbose) {
            std::cout << "# Choosing mask " << *selMask << " (number of parent nodes: " << (minMaskingOcc + minOtherOcc) << ")" << std::endl;
        }

        uint64_t minCount = std::numeric_limits<uint64_t>::max();
        Node * selCtrBase = NULL;
        NodeMap<NodeMap<std::pair<uint64_t, int32_t>>> & occs = maskingMaskOcc[selMask];
        for (const auto & [ctrBase, val] : occs) { // val is occs[ctrBase]
            if (val.at(ctrBase).first < minCount) {
                minCount = val.at(ctrBase).first;
                selCtrBase = ctrBase;
            }
        }
        if (selCtrBase == NULL) {
            for (const auto & [ctrBase, val] : occs) { // val is occs[ctrBase]
                selCtrBase = ctrBase;
                break;
            }
        }


        if (verbose) {
            std::cout << "# Choosing following ctr base with " << minCount << " occurrences: " << *selCtrBase << std::endl;
        }

        int32_t maxHeight = -1;
        Node * selCtr = NULL;
        if (minCount == std::numeric_limits<uint64_t>::max()) {
            selCtr = selCtrBase;
        }
        else {
            for (const auto & [ctr, val] : occs[selCtrBase]) { // val is occs[selCtrBase][ctr]
                int32_t height = val.second;
                if (val.first == minCount && height > maxHeight) {
                    maxHeight = height;
                    selCtr = ctr;
                }
            }
        }
        assert(selCtr != NULL);
        
        if (verbose) {
            std::cout << "# Choosing following ctr with a height of " << maxHeight << ": " << *selCtr << std::endl;
        }

        // The three choices above (mask, ctr base, ctr) are deterministic: maskingMaskOcc
        // is ordered by node number (NodeNumLess), not by address

        // If the mask has other occurrences than in selCtr, they must be replaced by the inverse function
        Node * maskInverse = selCtr;
        if (minMaskingOcc + minOtherOcc > 1) {
            maskInverse = &getMaskInverse(*selCtr, *selMask);
        }

        masksTaken.insert(selMask);
        node = &getReplacedGraph(*node, *selMask, *selCtr, *maskInverse, secProp);

        if (verbose) {
            std::cout << "# Replacing " << *selCtr << " with " << *selMask << std::endl;
            if (minMaskingOcc + minOtherOcc > 1) {
                std::cout << "# and other occurrences of " << *selMask << " with " << *maskInverse << std::endl;
            }
        }

        // Simplify
        node = &simplify(*node);
        #if VERIF_REMOVE_CST_IN_ADD
        node = &removeConstOperandsFromPlus(*node);
        #endif
    }
}


static bool checkPropertyWrapper(Node & nodeIn, SecurityProperty secProp, PropParams & params, bool bitDecompose, bool noFalsePositive, bool verbose) {
    Node * n = &simplify(nodeIn, bitDecompose);
    Node::setModeTemporaryNodes();
    bool res = checkProperty(*n, secProp, params, noFalsePositive, verbose);
    Node::setModePermanentNodes();
    return res;
}


static bool checkPropertyWrapper(std::vector<Node *> & nodesIn, SecurityProperty secProp, PropParams & params, bool bitDecompose, bool noFalsePositive, bool verbose) {
    std::vector<Node *> nodes;
    for (const auto & n : nodesIn) {
        nodes.push_back(&simplify(*n, bitDecompose));
    }

    Node::setModeTemporaryNodes();
    Node & c = simplify(Concat(nodes));
    bool res = checkProperty(c, secProp, params, noFalsePositive, verbose);
    Node::setModePermanentNodes();
    return res;
}


bool tps(Node & nodeIn, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, TPS);
    PropParams dummy;
    return checkPropertyWrapper(nodeIn, TPS, dummy, bitDecompose, false, verbose);
}


bool tps(std::vector<Node *> & nodes, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, TPS);
    }
    PropParams dummy;
    return checkPropertyWrapper(nodes, TPS, dummy, bitDecompose, false, verbose);
}


bool tpsNoFalsePositive(Node & nodeIn, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, TPS);
    PropParams dummy;
    return checkPropertyWrapper(nodeIn, TPS, dummy, bitDecompose, true, verbose);
}


bool tpsNoFalsePositive(std::vector<Node *> & nodes, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, TPS);
    }
    PropParams dummy;
    return checkPropertyWrapper(nodes, TPS, dummy, bitDecompose, true, verbose);
}



bool ni(Node & nodeIn, int maxShareOcc, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, NI);
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    return checkPropertyWrapper(nodeIn, NI, pp, bitDecompose, false, verbose);
}


bool ni(std::vector<Node *> & nodes, int maxShareOcc, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, NI);
    }
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    return checkPropertyWrapper(nodes, NI, pp, bitDecompose, false, verbose);
}


bool niNoFalsePositive(Node & nodeIn, int maxShareOcc, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, NI);
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    return checkPropertyWrapper(nodeIn, NI, pp, bitDecompose, true, verbose);
}


bool niNoFalsePositive(std::vector<Node *> & nodes, int maxShareOcc, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, NI);
    }
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    return checkPropertyWrapper(nodes, NI, pp, bitDecompose, true, verbose);
}



bool rni(Node & nodeIn, int diff, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, RNI);
    PropParams pp;
    pp.diff = diff;
    return checkPropertyWrapper(nodeIn, RNI, pp, bitDecompose, false, verbose);
}


bool rni(std::vector<Node *> & nodes, int diff, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, RNI);
    }
    PropParams pp;
    pp.diff = diff;
    return checkPropertyWrapper(nodes, RNI, pp, bitDecompose, false, verbose);
}


bool rniNoFalsePositive(Node & nodeIn, int diff, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, RNI);
    PropParams pp;
    pp.diff = diff;
    return checkPropertyWrapper(nodeIn, RNI, pp, bitDecompose, true, verbose);
}


bool rniNoFalsePositive(std::vector<Node *> & nodes, int diff, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, RNI);
    }
    PropParams pp;
    pp.diff = diff;
    return checkPropertyWrapper(nodes, RNI, pp, bitDecompose, true, verbose);
}


bool pini(Node & nodeIn, int maxShareOcc, std::set<int> & outputIndexes, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, PINI);
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    pp.outputIndexes = &outputIndexes;
    return checkPropertyWrapper(nodeIn, PINI, pp, bitDecompose, false, verbose);
}


bool pini(std::vector<Node *> & nodes, int maxShareOcc, std::set<int> & outputIndexes, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, PINI);
    }
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    pp.outputIndexes = &outputIndexes;
    return checkPropertyWrapper(nodes, PINI, pp, bitDecompose, false, verbose);
}


bool piniNoFalsePositive(Node & nodeIn, int maxShareOcc, std::set<int> & outputIndexes, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, PINI);
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    pp.outputIndexes = &outputIndexes;
    return checkPropertyWrapper(nodeIn, PINI, pp, bitDecompose, true, verbose);
}


bool piniNoFalsePositive(std::vector<Node *> & nodes, int maxShareOcc, std::set<int> & outputIndexes, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, PINI);
    }
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    pp.outputIndexes = &outputIndexes;
    return checkPropertyWrapper(nodes, PINI, pp, bitDecompose, true, verbose);
}


static bool opini_internal(std::vector<Node *> & nodes, int maxShareOcc, const std::set<int> & outputIndexesIn, std::vector<std::vector<Node *>> & allOutputsLeakages, bool bitDecompose, bool verbose, bool noFalsePositive) {
    // Local copy: the output indexes added during the iterations must not be visible from the caller
    std::set<int> outputIndexes = outputIndexesIn;
    PropParams pp;
    pp.maxShareOcc = maxShareOcc;
    pp.outputIndexes = &outputIndexes;
    
    std::set<int> additionalInputIndexes;
    pp.additionalInputIndexes = &additionalInputIndexes;

    std::vector<Node *> probesLeakagesWithNewOutputs;
    probesLeakagesWithNewOutputs = nodes;
    while (true) {
        bool res = checkPropertyWrapper(probesLeakagesWithNewOutputs, OPINI, pp, bitDecompose, noFalsePositive, verbose);
        if (!res) {
            // When no mask can be taken, the symbolic check adds to the output indexes the indexes
            // of all the shares present, not only those of the effective shares: a later iteration
            // can then fail with a reduced number of shares allowed. With noFalsePositive,
            // the whole check is made again with enumeration only, which adds the exact indexes.
            if (noFalsePositive && probesLeakagesWithNewOutputs.size() != nodes.size()) {
                if (verbose) {
                    std::cout << "# NoFalsePositive enabled, checking OPINI again with enumeration only" << std::endl;
                }
                return isOPINIWithExev(nodes, maxShareOcc, outputIndexesIn, allOutputsLeakages);
            }
            return false;
        }
        else if (additionalInputIndexes.size() == 0) {
            return true;
        }
        pp.maxShareOcc = pp.maxShareOcc - (int32_t) additionalInputIndexes.size();
        for (int idx : additionalInputIndexes) {
            //std::cout << "# debug: additionalIndex: " << idx << std::endl;
            outputIndexes.insert(idx);
            for (const auto & output : allOutputsLeakages) {
                probesLeakagesWithNewOutputs.push_back(output.at(idx));
            }
        }
        additionalInputIndexes.clear();
    }
}


bool opini(Node & nodeIn, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputsLeakages, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, OPINI);
    std::vector<Node *> nodes;
    nodes.push_back(&nodeIn);
    return opini_internal(nodes, maxShareOcc, outputIndexes, allOutputsLeakages, bitDecompose, verbose, false);
}


bool opini(std::vector<Node *> & nodes, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputsLeakages, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, OPINI);
    }
    return opini_internal(nodes, maxShareOcc, outputIndexes, allOutputsLeakages, bitDecompose, verbose, false);
}


bool opiniNoFalsePositive(Node & nodeIn, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputsLeakages, bool bitDecompose, bool verbose) {
    secPropValidity(nodeIn, OPINI);
    std::vector<Node *> nodes;
    nodes.push_back(&nodeIn);
    return opini_internal(nodes, maxShareOcc, outputIndexes, allOutputsLeakages, bitDecompose, verbose, true);
}


bool opiniNoFalsePositive(std::vector<Node *> & nodes, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputsLeakages, bool bitDecompose, bool verbose) {
    for (const auto & n : nodes) {
        secPropValidity(*n, OPINI);
    }
    return opini_internal(nodes, maxShareOcc, outputIndexes, allOutputsLeakages, bitDecompose, verbose, true);
}

} // namespace vmsi


