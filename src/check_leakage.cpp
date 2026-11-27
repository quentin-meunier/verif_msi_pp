/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/

#include <set>
#include <cassert>

#include "check_leakage.hpp"
#include "node.hpp"
#include "utils.hpp"
#include "tps.hpp"
#include "simplify.hpp"


namespace vmsi {

// Checks a property on e with check(false), i.e. at word level, then with check(true), i.e. with
// bit decomposition, if the word level check fails or if e has no word operation
// (and bit expressions are enabled). The flag wordAnalysisHasFailedOnSubExp is set when the
// word level check fails, so that it is not tried again on expressions containing e
template <class F>
static bool checkWithBitExpFallback(Node & e, F check, bool * usedBitExpRet) {
    bool res;
    bool usedBitExp;

    if (e.hasWordOp) {
        res = false;
        usedBitExp = false;
        if (!e.wordAnalysisHasFailedOnSubExp) {
            res = check(false);
            if (!res) {
                e.wordAnalysisHasFailedOnSubExp = true;
            }
        }

        if (!res && bitExpEnable()) {
            usedBitExp = true;
            res = check(true);
        }
    }
    else {
        if (bitExpEnable()) {
            usedBitExp = true;
            res = check(true);
        }
        else {
            usedBitExp = false;
            res = check(false);
        }
    }

    if (usedBitExpRet != NULL) {
        *usedBitExpRet = usedBitExp;
    }
    return res;
}


bool checkTpsVal(Node & e, bool * usedBitExpRet) {
    return checkWithBitExpFallback(e, [&](bool bd) { return tps(e, bd); }, usedBitExpRet);
}

bool checkNIVal(Node & e, int maxShareOcc, bool * usedBitExpRet) {
    return checkWithBitExpFallback(e, [&](bool bd) { return ni(e, maxShareOcc, bd); }, usedBitExpRet);
}

bool checkRNIVal(Node & e, int diff, bool * usedBitExpRet) {
    return checkWithBitExpFallback(e, [&](bool bd) { return rni(e, diff, bd); }, usedBitExpRet);
}

bool checkPINIVal(Node & e, int maxShareOcc, std::set<int> & outputIndexes, bool * usedBitExpRet) {
    return checkWithBitExpFallback(e, [&](bool bd) { return pini(e, maxShareOcc, outputIndexes, bd); }, usedBitExpRet);
}

bool checkOPINIVal(Node & e, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputLeakages, bool * usedBitExpRet) {
    return checkWithBitExpFallback(e, [&](bool bd) { return opini(e, maxShareOcc, outputIndexes, allOutputLeakages, bd); }, usedBitExpRet);
}



// Checks a property on each bit of e (simplified with single bit variables)
template <class F>
static bool checkEachBit(Node & e, F check) {
    assert(e.width > 0);
    for (int32_t i = 0; i < e.width; i += 1) {
        Node & b = simplify(Extract(i, i, e), true);
        if (!check(b)) {
            return false;
        }
    }
    return true;
}


bool checkTpsValBit(Node & e) {
    return checkEachBit(e, [&](Node & b) { return tps(b); });
}

bool checkNIValBit(Node & e, int maxShareOcc) {
    return checkEachBit(e, [&](Node & b) { return ni(b, maxShareOcc); });
}

bool checkRNIValBit(Node & e, int diff) {
    return checkEachBit(e, [&](Node & b) { return rni(b, diff); });
}

bool checkPINIValBit(Node & e, int maxShareOcc, std::set<int> & outputIndexes) {
    return checkEachBit(e, [&](Node & b) { return pini(b, maxShareOcc, outputIndexes); });
}

bool checkOPINIValBit(Node & e, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputLeakages) {
    return checkEachBit(e, [&](Node & b) { return opini(b, maxShareOcc, outputIndexes, allOutputLeakages); });
}



// Same as checkWithBitExpFallback for a transition between e0 and e1: check(n, false) and
// check(n, true) are called with n = {e0, e1}
template <class F>
static bool checkTransWithBitExpFallback(Node & e0, Node & e1, F check, bool * usedBitExpRet) {
    bool res;
    bool usedBitExp;

    std::vector<Node *> n = {&e0, &e1};

    if (e0.hasWordOp || e1.hasWordOp) {
        res = false;
        usedBitExp = false;
        if (!(e0.wordAnalysisHasFailedOnSubExp || e1.wordAnalysisHasFailedOnSubExp)) {
            res = check(n, false);
            // FIXME: if only transition and no value, how to make the flag
            //        become true? check each exp independently?
            //        if (!res) {
            //            e0.wordAnalysisHasFailedOnSubExp = true;
            //            e1.wordAnalysisHasFailedOnSubExp = true;
            //        }
        }

        if (!res && bitExpEnable()) {
            usedBitExp = true;
            res = check(n, true);
        }
    }
    else {
        if (bitExpEnable()) {
            usedBitExp = true;
            res = check(n, true);
        }
        else {
            usedBitExp = false;
            res = check(n, false);
        }
    }

    if (usedBitExpRet != NULL) {
        *usedBitExpRet = usedBitExp;
    }
    return res;
}


bool checkTpsTrans(Node & e0, Node & e1, bool * usedBitExpRet) {
    return checkTransWithBitExpFallback(e0, e1, [&](std::vector<Node *> & n, bool bd) { return tps(n, bd); }, usedBitExpRet);
}

bool checkNITrans(Node & e0, Node & e1, int maxShareOcc, bool * usedBitExpRet) {
    return checkTransWithBitExpFallback(e0, e1, [&](std::vector<Node *> & n, bool bd) { return ni(n, maxShareOcc, bd); }, usedBitExpRet);
}

bool checkRNITrans(Node & e0, Node & e1, int diff, bool * usedBitExpRet) {
    return checkTransWithBitExpFallback(e0, e1, [&](std::vector<Node *> & n, bool bd) { return rni(n, diff, bd); }, usedBitExpRet);
}

bool checkPINITrans(Node & e0, Node & e1, int maxShareOcc, std::set<int> & outputIndexes, bool * usedBitExpRet) {
    return checkTransWithBitExpFallback(e0, e1, [&](std::vector<Node *> & n, bool bd) { return pini(n, maxShareOcc, outputIndexes, bd); }, usedBitExpRet);
}

bool checkOPINITrans(Node & e0, Node & e1, int maxShareOcc, std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputLeakages, bool * usedBitExpRet) {
    return checkTransWithBitExpFallback(e0, e1, [&](std::vector<Node *> & n, bool bd) { return opini(n, maxShareOcc, outputIndexes, allOutputLeakages, bd); }, usedBitExpRet);
}

} // namespace vmsi


