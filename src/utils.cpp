/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/


#include <algorithm>
#include <cassert>
#include <sys/time.h>

#include "context.hpp"
#include "utils.hpp"
#include "node.hpp"
#include "arrayexp.hpp"
#include "sharing.hpp"
#include "simplify.hpp"
#include "check_leakage.hpp"
#include "config.hpp"
#include "hw.hpp"
#include "simp_rules.hpp"
#include "tps.hpp"
#include "concrev.hpp"


namespace vmsi {

bool bitExpEnable() {
    return BIT_EXP_ENABLE;
}



void registerArray(std::string name, int32_t inWidth, int32_t outWidth, uint64_t addr, int32_t size, std::function<Node &(Node &)> func, void * content, int32_t elemSize, bool isPermutation) {

    if (addr != 0) {
        if (ctx().registeredArraysByAddr.contains(addr)) {
            std::cerr << "*** Error: Array with base address 0x" << std::hex << addr << std::dec << " already registered" << std::endl;
            exit(EXIT_FAILURE);
        }
        // Address ranges [addr, addr + size[ must not overlap, otherwise getArrayAndOffset may select the wrong array
        for (const auto & [otherAddr, other] : ctx().registeredArraysByAddr) {
            uint64_t end = addr + (uint64_t) std::max(size, 1);
            uint64_t otherEnd = otherAddr + (uint64_t) std::max(other->size, 1);
            if (addr < otherEnd and otherAddr < end) {
                std::cerr << "*** Error: Address range of array " << name << " [0x" << std::hex << addr << ", 0x" << end << "[ overlaps with array " << other->name << " [0x" << otherAddr << ", 0x" << otherEnd << "[" << std::dec << std::endl;
                exit(EXIT_FAILURE);
            }
        }
    }

    if (ctx().registeredArraysByName.contains(name)) {
        std::cerr << "*** Error: Array with name " << name << " already registered" << std::endl;
        exit(EXIT_FAILURE);
    }

    if (inWidth != 8 && inWidth != 16 && inWidth != 32 && inWidth != 64) {
        std::cerr << "*** Error: Only supported values for inWidth are 8, 16, 32 and 64" << std::endl;
        exit(EXIT_FAILURE);
    }

    if (outWidth != 8 && outWidth != 16 && outWidth != 32 && outWidth != 64) {
        std::cerr << "*** Error: Only supported values for outWidth are 8, 16, 32 and 64" << std::endl;
        exit(EXIT_FAILURE);
    }

    ArrayExp * arr = new ArrayExp(name, inWidth, outWidth, addr, size, func, content, elemSize, isPermutation);

    if (addr != 0x0) {
        ctx().registeredArraysByAddr.emplace(addr, arr);
    }
    ctx().registeredArraysByName.emplace(name, arr);
    ctx().registeredArrays.insert(arr);
}



static ArrayExp * findArrayByAddr(uint64_t addr) {
    auto it = ctx().registeredArraysByAddr.find(addr);
    if (it == ctx().registeredArraysByAddr.end()) {
        std::cerr << "*** Error: No array registered at address 0x" << std::hex << addr << std::dec << std::endl;
        exit(EXIT_FAILURE);
    }
    return it->second;
}


static ArrayExp * findArrayByName(const std::string & name) {
    auto it = ctx().registeredArraysByName.find(name);
    if (it == ctx().registeredArraysByName.end()) {
        std::cerr << "*** Error: No array registered with name " << name << std::endl;
        exit(EXIT_FAILURE);
    }
    return it->second;
}


ArrayExp & getArrayByAddr(uint64_t addr) {
    return *findArrayByAddr(addr);
}


ArrayExp & getArrayByName(std::string name) {
    return *findArrayByName(name);
}


int32_t getArraySizeByAddr(uint64_t addr) {
    return findArrayByAddr(addr)->size;
}


int32_t getArraySizeByName(std::string name) {
    return findArrayByName(name)->size;
}


std::function<Node &(Node &)> & getArrayFuncByAddr(uint64_t addr) {
    return findArrayByAddr(addr)->func;
}

std::function<Node &(Node &)> & getArrayFuncByName(std::string name) {
    return findArrayByName(name)->func;
}



ArrayExp & getArrayAndOffset(Node & addr, Node ** offset) {
    ArrayExp * arr = NULL;
    std::vector<Node *> newChildren;

    if (addr.nature == OP && addr.op == PLUS) {
        for (const auto & child : *addr.children) {
            if (child->nature == CONST) {
                assert(child->nlimbs == 1);
                arr = &getArrayByAddr(child->cst[0]);
            }
            else {
                newChildren.push_back(child);
            }
        }
    }
    if (arr != NULL) {
        Node * offNode;
        if (newChildren.size() == 1) {
            offNode = newChildren[0];
        }
        else {
            offNode = &Node::OpNode(PLUS, newChildren);
        }
        if (arr->elemSize != 1) {
            int32_t shiftVal;
            switch (arr->elemSize) {
                case 1:
                    shiftVal = 0;
                    break;
                case 2:
                    shiftVal = 1;
                    break;
                case 4:
                    shiftVal = 2;
                    break;
                case 8:
                    shiftVal = 3;
                    break;
                default:
                    assert(false);
            }
            offNode = &simplify(LShR(*offNode, shiftVal));
        }

        if (offNode->width < arr->inWidth) {
            offNode = &ZeroExt(arr->inWidth - offNode->width, *offNode);
        }
        else if (offNode->width > arr->inWidth) {
            // FIXME: verify that all removed bits are 0?
            offNode = &Extract(arr->inWidth - 1, 0, *offNode);
        }
        *offset = offNode;
        return *arr;
    }

    // FIXME: in case symbolic array of 32-bit integers is at adress 0x1000,
    // and offset is (k ^ m) + 4, array will be searched at address 0x1004 and it will fail
    // This case can be implemented if encountered, but it is very unlikely
    std::cerr << "*** Error: symbolic address for symbolic array access does not contain array base address (address is " << std::hex << addr << std::dec << ")" << std::endl;
    exit(EXIT_FAILURE);
}
        



void checkResults(Node & res, Node & ref) {
    return checkResults(res, ref, false);
}


void checkResults(Node & res, Node & ref, bool usbv) {
    int32_t nbBits = ref.width;
    
    if (nbBits != res.width) {
        std::cout << "KO (nbBits on res: " << res.width << " -- expected " << nbBits << ")" << std::endl;
    }

    Node & res_s = simplify(res, usbv);
    Node & ref_s = simplify(ref, usbv);

    std::cout << "res : " << res_s << " [" << std::dec << res_s.width << "]" << std::endl;
    std::cout << "ref : " << ref_s << " [" << std::dec << ref_s.width << "]" << std::endl;

    if (nbBits != res.width || nbBits != ref.width) {
        std::cout << "KO (nbBits after simplify: res: " << res.width << " - ref: " << ref.width << " - expected: " << nbBits << ")" << std::endl;
    }
    
    if (equivalence(res_s, ref_s)) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }
}


Node & symbol(std::string symb, char symbType, int32_t width) {
    Node & s = Symb(symb.c_str(), symbType, width, 0, NULL, NULL);
    ctx().symbolsByName.emplace(symb, &s);
    return s;
}


Node & getSymbolByName(std::string symb) {
    auto it = ctx().symbolsByName.find(symb);
    if (it == ctx().symbolsByName.end()) {
        std::cerr << "*** Error: No symbol named " << symb << std::endl;
        exit(EXIT_FAILURE);
    }
    return *it->second;
}


Node & constant(int64_t val, int32_t width) {
    return Const((uint64_t) val, width);
}


bool litteralInteger(Node & e, uint64_t * val) {
    if (e.nature == CONST && e.nlimbs == 1) {
        *val = e.cst[0];
        return true;
    }
    else {
        Node & s = simplify(e);
        if (s.nature == CONST && s.nlimbs == 1) {
            *val = s.cst[0];
            return true;
        }
        else {
            return false;
        }
    }
}


void checkTpsResult(Node & exp, bool expected) {
    bool res = checkTpsVal(exp);
    if (res == expected) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }
}


void checkNIResult(Node & exp, int maxShares, bool expected) {
    bool res = checkNIVal(exp, maxShares);
    if (res == expected) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }
}


void checkMaskOcc(
    Node & n,
    std::pair<Node *, Node *> expPreservedMask,
    const std::map<Node *, Node *> & expCurrentlyMasking,
    const NodeMap<NodeMap<NodeMap<std::pair<uint64_t, int32_t>>>> & expMaskingMaskOcc,
    const std::map<Node *, std::set<Node *>> & expOtherMaskOcc
) {
    bool ok = true;

    if (n.preservedMask != expPreservedMask) {
        ok = false;
    }

    if (n.currentlyMasking != expCurrentlyMasking) {
        ok = false;
    }

    if (n.maskingMaskOcc.size() != expMaskingMaskOcc.size()) {
        ok = false;
    }
    else {
        for (const auto & [m, expCtrBaseMap] : expMaskingMaskOcc) {
            if (!n.maskingMaskOcc.contains(m)) {
                ok = false;
                break;
            }
            if (n.maskingMaskOcc[m].size() != expCtrBaseMap.size()) {
                ok = false;
                break;
            }
            for (const auto & [ctrBase, expCtrMap] : expCtrBaseMap) {
                if (!n.maskingMaskOcc[m].contains(ctrBase)) {
                    ok = false;
                    break;
                }
                if (n.maskingMaskOcc[m].at(ctrBase) != expCtrMap) {
                    ok = false;
                    break;
                }
            }
        }
    }

    if (n.otherMaskOcc.size() != expOtherMaskOcc.size()) {
        ok = false;
    }
    else {
        #if SEL_MSK_W_NON_MSKNG_OCC
        for (const auto & [m, expParents] : expOtherMaskOcc) {
            if (!n.otherMaskOcc.contains(m)) {
                ok = false;
                break;
            }
            if (n.otherMaskOcc[m] != expParents) {
                ok = false;
                break;
            }
        }
        #else
        for (const auto & [m, expParents] : expOtherMaskOcc) {
            if (!n.otherMaskOcc.contains(m)) {
                ok = false;
                break;
            }
        }
        #endif
    }

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }
}



uint64_t getTime() {
    struct timeval fullTime;
    gettimeofday(&fullTime, NULL);
	return (fullTime.tv_usec + (uint64_t) fullTime.tv_sec * 1000000) / 1000;
}


static std::vector<Node *> getPseudoSharesInternal(Node & s, int nbShares) {
    std::vector<Node *> res;
    for (int32_t i = 0; i < nbShares - 1; i += 1) {
        std::string str(*s.symb);
        std::string ht_char("#");
        if (str.find('#') != std::string::npos) {
            str.replace(str.find(ht_char), ht_char.length(), "@" + std::to_string(i) + ht_char);
        }
        else {
            str = str + "@" + std::to_string(i);
        }

        Node & a = SymbInternal(str, 'M', s.width);
        res.push_back(&a);
    }
    res.push_back(&s);
    Node & a0 = Node::OpNode(BXOR, res);
    res.pop_back();
    res.insert(res.begin(), &a0);
    return res;
}


std::vector<Node *> getRealShares(Node & s, int nbShares) {
    if (s.nature != SYMB || s.symbType != 'S') {
        std::cerr << "*** Error: first parameter of function getRealShares() can only be a secret variable" << std::endl;
        exit(EXIT_FAILURE);
    }
    if (ctx().secretShared.contains(&s)) {
        std::cerr << "*** Error: Secret variable " << s << " has already been split into shares" << std::endl;
        exit(EXIT_FAILURE);
    }
    ctx().secretShared.insert(&s);
    std::vector<Node *> pseudoShares = getPseudoSharesInternal(s, nbShares);
    std::vector<Node *> res;
    for (int32_t i = 0; i < nbShares; i += 1) {
        std::string str(*s.symb);
        std::string ht_char("#");
        if (str.find('#') != std::string::npos) {
            str.replace(str.find(ht_char), ht_char.length(), "[" + std::to_string(i) + "]" + ht_char);
        }
        else {
            str = str + "[" + std::to_string(i) + "]";
        }

        Node & a = SymbInternal(str, 'A', s.width, i, &s, pseudoShares[i]);
        ctx().symbolsByName.emplace(str, &a);
        res.push_back(&a);
    }
    Sharing::registerSecretShares(s, res);
    return res;
}


std::vector<Node *> getPseudoShares(Node & s, int nbShares) {
    if (s.nature != SYMB || s.symbType != 'S') {
        std::cerr << "*** Error: first parameter of function getPseudoShares() can only be a secret variable" << std::endl;
        exit(EXIT_FAILURE);
    }
    if (ctx().secretShared.contains(&s)) {
        std::cerr << "*** Error: Secret variable " << s << " has already been split into shares" << std::endl;
        exit(EXIT_FAILURE);
    }
    ctx().secretShared.insert(&s);
    return getPseudoSharesInternal(s, nbShares);
}


static Node & replaceSharesWithSecretsAndMasksRec(Node & node, std::map<Node *, Node *> & m) {
    if (m.contains(&node)) {
        return *m[&node];
    }
    if (node.nature != OP) {
        return node;
    }

    std::vector<Node * > children;

    for (const auto & child : *node.children) {
        if (m.contains(child)) {
            children.push_back(m[child]);
            continue;
        }
        if (child->shareOcc.size() != 0) {
            Node & newChild = replaceSharesWithSecretsAndMasksRec(*child, m);
            children.push_back(&newChild);
            continue;
        }
        children.push_back(child);
    }
    Node & n = Node::OpNode(node.op, children);
    m[&node] = &n;
    return n;
}


Node & replaceSharesWithSecretsAndMasks(Node & e) {
    std::map<Node *, Node *> m;
    for (const auto & [s, v] : e.shareOcc) {
        for (const auto & [sh, w] : v) {
            m[sh] = Sharing::getShareInfo(*sh).pseudoShareEq;
        }
    }

    return replaceSharesWithSecretsAndMasksRec(e, m);
}


int32_t width(Node & e) {
    return e.width;
}

void printStats() {
    std::cout << "# Number of nodes per nature:" << std::endl;
    std::map<NodeOp, int64_t> m;
    for (const auto & n : ctx().opNodes) {
        if (m.contains(n->op)) {
            m[n->op] += 1;
        }
        else {
            m[n->op] = 1;
        }
        //if (n->op == EXTRACT || n->op == CONCAT) {
        //    std::cout << "#     " << *n << std::endl;
        //}
    }
    int nbCstNodes = ctx().bigCst2node.size();
    for (const auto & [w, m] : ctx().cst2node) {
        nbCstNodes += m.size();
    }

    std::cout << "# Symb: " << ctx().symb2node.size() << std::endl;
    std::cout << "# Cst: " << nbCstNodes << std::endl;
    for (const auto & [e, v] : m) {
        std::cout << "# " << Node::op2strOp(e) << ": " << v << std::endl;
    }
}


void verifMSICleanup() {
    ctx().clear();
}


void dumpConfig(std::ostream & os) {
    os << "### VerifMSI++ configuration ###" << std::endl;
    os << "# Compilation flags:" << std::endl;
    os << "# MEMORY_STRATEGY (default): " << ((MEMORY_STRATEGY == KEEP_NODES) ? "KEEP_NODES" : "DELETE_NODES") << std::endl;
    os << "# Memory strategy of the current context: " << ((ctx().memoryStrategy == KEEP_NODES) ? "KEEP_NODES" : "DELETE_NODES") << std::endl;
    os << std::boolalpha;

    os << "# PROPAGATE_CST_ON_BUILD: " << PROPAGATE_CST_ON_BUILD << std::endl;
    os << "# BIT_EXP_ENABLE: " << BIT_EXP_ENABLE << std::endl;
    os << "# EXTENDED_SIMPLIFY: " << EXTENDED_SIMPLIFY << std::endl;
    os << "# BIT_SIMPLIFY_PLUS: " << BIT_SIMPLIFY_PLUS << std::endl;
    os << "# EXTENDED_MERGE_CONCAT: " << EXTENDED_MERGE_CONCAT << std::endl;
    os << "# SEL_MSK_W_NON_MSKNG_OCC: " << SEL_MSK_W_NON_MSKNG_OCC << std::endl;
    os << "# VERIF_REMOVE_CST_IN_ADD: " << VERIF_REMOVE_CST_IN_ADD << std::endl;
    os << "# REM_SINGLE_INPUT_PROBES: " << REM_SINGLE_INPUT_PROBES << std::endl;
    os << "# REM_REDUNDANT_PROBES: " << REM_REDUNDANT_PROBES << std::endl;
    os << "# BARTHE_OPT: " << BARTHE_OPT << std::endl;

    os << std::noboolalpha;
    os << "### End of VerifMSI++ configuration ###" << std::endl;
}

} // namespace vmsi



