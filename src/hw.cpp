/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/

#include <iostream>
#include <sstream>
#include <fstream>
#include <cassert>
#include <functional>
#include <algorithm>
#include <set>


#include "context.hpp"
#include "hw.hpp"
#include "config.hpp"
#include "node.hpp"
#include "sharing.hpp"
#include "simplify.hpp"
#include "check_leakage.hpp"
#include "tps.hpp"
#include "utils_private.hpp"


namespace vmsi {

HWElement::HWElement() {
    num = ctx().hwNodeNum;
    ctx().hwNodeNum += 1;
    ctx().allHWElements.insert(this);
}


HWElement::~HWElement() {
    //std::cout << "# Deleting HWElement " << num << std::endl;
    //std::cout << "#          symbExp: " << *symbExp << std::endl;
}


void HWElement::cleanup() {
    for (const auto & hwe : ctx().allHWElements) {
        delete hwe;
    }
    ctx().allHWElements.clear();
    ctx().hwNodeNum = 0;
    ctx().nbNIcalls = 0;
}


static void dumpCircuitGates(const char * filename, std::set<HWElement *> & hwElems) {
    std::string content = "digraph g {\n";
    content += "    rankdir=\"LR\";";
    for (const auto & hwe : hwElems) {
        std::string s;
        if (hwe->nature == GATE) {
            if (hwe->op == BOR) {
                s = std::string("OR Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == BAND) {
                s = std::string("AND Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == BXOR) {
                s = std::string("XOR Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == BNOT) {
                s = std::string("NOT Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == EXTRACT) {
                s = std::string("EXTRACT Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == CONCAT) {
                s = std::string("CONCAT Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == LSHL) {
                s = std::string("LSHL Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == LSHR) {
                s = std::string("LSHR Gate (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
            }
            else if (hwe->op == INPUT) {
                Node & n = *hwe->symbExp;
                if (n.nature == SYMB) {
                    s = std::string("Symbol: ") + *n.symb + " [" + n.symbType + "]" + " (" + std::to_string(hwe->num) + ")\n/" + std::to_string(n.width) + "/";
                }
                else if (n.nature == CONST) {
                    s = std::string("Const: ") + n.printCst() + "  (" + std::to_string(hwe->num) + ")\n/" + std::to_string(n.width) + "/";
                }
                else {
                    s = std::string("Exp: ") + n.toString() + " (" + std::to_string(hwe->num) + ")\n/" + std::to_string(n.width) + "/";
                }
            }
            else {
                assert(false);
            }
        }
        else if (hwe->nature == REGISTER) {
            s = std::string("Register (") + std::to_string(hwe->num) + ")\n/" + std::to_string(hwe->symbExp->width) + "/";
        }
        else {
            assert(false);
        }
            
        std::string shape = hwe->nature == REGISTER ? "rectangle" : "oval";
        content += "   N" + std::to_string(hwe->num) + " [shape=" + shape + ", label=\"" + s + "\"];\n";
        for (const auto & a : hwe->inputs) {
            content += "   edge[tailclip=true];\n";
            content += "   N" + std::to_string(a->num) + " -> N" + std::to_string(hwe->num) + "\n";
        }
    }

    content += "}";
    std::ofstream out(filename);
    out << content;
    out.close();
}




HWElement & HWElement::InputGate(Node & input) {
    HWElement * e = new HWElement();
    e->nature = GATE;
    e->op = INPUT;
    e->symbExp = &input;
    e->leakageOut.insert(&input);

    return *e;
}


HWElement & HWElement::Gate(NodeOp op, std::vector<HWElement *> & inputs) {
    HWElement * e = new HWElement();
    e->nature = GATE;
    e->op = op;
    int32_t width = inputs[0]->symbExp->width;
    for (const auto & inp : inputs) {
        if (inp->symbExp->width != width) {
            std::cerr << "*** Error in Gate constructor: all inputs should have the same width" << std::endl;
            std::cerr << "    Input Gates are:" << std::endl;
            for (const auto & in : inputs) {
                std::cerr << "    " << *in << std::endl;
            }
            exit(EXIT_FAILURE);
        }
        e->inputs.push_back(inp);
    }
    //e->symbExp = &simplify(Node::makeBitwiseNode(op, input0.symbExp, input1.symbExp));
    std::vector<Node *> symbExps;
    for (const auto & inp : inputs) {
        symbExps.push_back(inp->symbExp);
    }
    e->symbExp = &simplify(Node::OpNode(op, symbExps), true);
    for (const auto & inp : e->inputs) {
        for (const auto & lo : inp->leakageOut) {
            e->leakageOut.insert(lo);
        }
    }
    return *e;
}




HWElement & HWElement::Register(HWElement & input) {
    HWElement * e = new HWElement();
    e->nature = REGISTER;
    e->op = NOP;
    e->inputs.push_back(&input);
    e->symbExp = input.symbExp;
    e->leakageOut.insert(input.symbExp);
    return *e;
}


std::string HWElement::toString() const {
    if (nature == GATE) {
        std::string s =  std::string("Gate ") + Node::op2strOp(op) + " (" + std::to_string(num) + ")\n";
        s += std::string("   Symbolic Exp: ") + symbExp->toString() + "\n";
        std::string loStr;
        for (bool first{true}; const auto & lo : leakageOut) {
            loStr += (first ? first = false, "" : ", ") + lo->toString();
        }
        s += std::string("   Leakage out: ") + loStr + "\n";
        std::string inStr;
        for (bool first{true}; const auto & in : inputs) {
            inStr += (first ? first = false, "" : ", ") + std::string("Gate ") + std::to_string(in->num);
        }
        s += std::string("   Inputs: ") + inStr + "\n";
        return s;
    }
    else if (nature == REGISTER) {
        std::string s = std::string("Register (") + std::to_string(num) + ")\n";
        s += std::string("   Symbolic Exp: ") + symbExp->toString() + "\n";
        std::string loStr;
        for (bool first{true}; const auto & lo : leakageOut) {
            loStr += (first ? first = false, "" : ", ") + lo->toString();
        }
        s += std::string("   Leakage out:  ") + loStr + "\n";
        s += std::string("   Input:        Gate/Reg ") + std::to_string(inputs[0]->num) + "\n";
        return s;
    }
    else {
        assert(false);
    }
}


std::ostream& operator<<(std::ostream &strm, const HWElement & e) {
    return strm << e.toString();
}



HWElement & andGate(std::vector<HWElement *> & children) {
    return HWElement::Gate(BAND, children);
}


HWElement & orGate(std::vector<HWElement *> & children) {
    return HWElement::Gate(BOR, children);
}


HWElement & xorGate(std::vector<HWElement *> & children) {
    return HWElement::Gate(BXOR, children);
}


HWElement & concatGate(std::vector<HWElement *> & children) {
    return HWElement::Gate(CONCAT, children);
}


HWElement & andGate(HWElement & child0, HWElement & child1) {
    std::vector<HWElement *> children {&child0, &child1};
    return HWElement::Gate(BAND, children);
}


HWElement & orGate(HWElement & child0, HWElement & child1) {
    std::vector<HWElement *> children {&child0, &child1};
    return HWElement::Gate(BOR, children);
}


HWElement & xorGate(HWElement & child0, HWElement & child1) {
    std::vector<HWElement *> children {&child0, &child1};
    return HWElement::Gate(BXOR, children);
}


HWElement & notGate(HWElement & child) {
    std::vector<HWElement *> children {&child};
    return HWElement::Gate(BNOT, children);
}


HWElement & LShLGate(HWElement & child, int32_t shval) {
    HWElement * e = new HWElement();
    e->nature = GATE;
    e->op = LSHL;
    e->inputs.push_back(&child);

    e->symbExp = &simplify(*child.symbExp << shval, true);
    for (const auto & inp : e->inputs) {
        for (const auto & lo : inp->leakageOut) {
            e->leakageOut.insert(lo);
        }
    }
    return *e;
}


HWElement & LShRGate(HWElement & child, int32_t shval) {
    HWElement * e = new HWElement();
    e->nature = GATE;
    e->op = LSHR;
    e->inputs.push_back(&child);

    e->symbExp = &simplify(LShR(*child.symbExp, shval), true);
    for (const auto & inp : e->inputs) {
        for (const auto & lo : inp->leakageOut) {
            e->leakageOut.insert(lo);
        }
    }
    return *e;
}


HWElement & AShRGate(HWElement & child, int32_t shval) {
    HWElement * e = new HWElement();
    e->nature = GATE;
    e->op = ASHR;
    e->inputs.push_back(&child);

    e->symbExp = &simplify(*child.symbExp >> shval, true);
    for (const auto & inp : e->inputs) {
        for (const auto & lo : inp->leakageOut) {
            e->leakageOut.insert(lo);
        }
    }
    return *e;
}


HWElement & extractGate(int32_t msb, int32_t lsb, HWElement & child) {
    HWElement * e = new HWElement();
    e->nature = GATE;
    e->op = EXTRACT;
    e->inputs.push_back(&child);

    e->symbExp = &simplify(Extract(msb, lsb, *child.symbExp), true);
    for (const auto & inp : e->inputs) {
        for (const auto & lo : inp->leakageOut) {
            e->leakageOut.insert(lo);
        }
    }
    return *e;
}


HWElement & gmulGadget(HWElement & n0, HWElement & n1) {

    HWElement & cstgfIrr = inputGate(constant(Node::gfIrr, 8));
    HWElement * aExt = &n0;
    HWElement * bExt = &n1;
    HWElement * pExt = &inputGate(constant(0, 8));

    for (int i = 0; i < 8; i += 1) {
        HWElement & a = *aExt;
        HWElement & b = *bExt;
        HWElement & p = *pExt;

        HWElement & b0 = extractGate(0, 0, b);
        std::vector<HWElement *> b0WordVect {&b0, &b0, &b0, &b0, &b0, &b0, &b0, &b0};
        HWElement & b0Word = concatGate(b0WordVect);
        HWElement & a0 = andGate(a, b0Word);
        HWElement & newP = xorGate(a0, p);

        HWElement & a7 = extractGate(7, 7, a);
        std::vector<HWElement *> a7WordVect {&a7, &a7, &a7, &a7, &a7, &a7, &a7, &a7};
        HWElement & a7Word = concatGate(a7WordVect);
        HWElement & a1 = LShLGate(a, 1);
        HWElement & newA = xorGate(a1, andGate(a7Word, cstgfIrr));

        if (i != 7) {
            HWElement & newB = LShRGate(b, 1);
            aExt = &newA;
            bExt = &newB;
        }
        pExt = &newP;
   }
    
    return *pExt;
}


// Useless but for homogeneity
HWElement & inputGate(Node & child) {
    return HWElement::InputGate(child);
}

HWElement & Register(HWElement & child) {
    return HWElement::Register(child);
}



// Display functions
static std::string vecGatesNumStr(const std::vector<HWElement *> & t) {
    std::ostringstream ss;
    for (bool first{true}; const auto & g : t) {
        ss << (first ? first = false, "" : ", ") << g->num;
    }
    return ss.str();
}

static std::string setGatesNumStr(const std::set<HWElement *> & t) {
    std::ostringstream ss;
    for (bool first{true}; const auto & g : t) {
        ss << (first ? first = false, "" : ", ") << g->num;
    }
    return ss.str();
}

static std::string vecExpsStr(const std::vector<Node *> & t) {
    std::ostringstream ss;
    for (bool first{true}; const auto & e : t) {
        ss << (first ? first = false, "" : ", ") << e->toString();
    }
    return ss.str();
}

[[maybe_unused]] static std::string setExpsStr(const std::set<Node *> & t) {
    std::ostringstream ss;
    for (bool first{true}; const auto & e : t) {
        ss << (first ? first = false, "" : ", ") << e->toString();
    }
    return ss.str();
}




void getReachableGates(HWElement * g, std::set<HWElement *> & rg) {
    // If g was already in rg, its inputs have already been visited
    if (!rg.insert(g).second) {
        return;
    }
    for (const auto & child : g->inputs) {
        getReachableGates(child, rg);
    }
}


void dumpCircuit(const char * filename, std::vector<HWElement *> & outputs) {
    std::set<HWElement *> reachableGates;
    for (const auto & gate : outputs) {
        getReachableGates(gate, reachableGates);
    }
    dumpCircuitGates(filename, reachableGates);
}


// barthe Opt
static bool bartheOpt(std::set<HWElement *> & gatesToVerify, int32_t order, bool withGlitches, SecurityProperty secProp, int32_t * nbCheck) {
    std::map<Node *, std::string> expNames;
    int32_t expNum = 0;
    std::set<Node *> reducedGatesExp;
    for (const auto & g : gatesToVerify) {
        if (withGlitches) {
            for (const auto & leakExp : g->leakageOut) {
                reducedGatesExp.insert(leakExp);
            }
        }
        else {
            reducedGatesExp.insert(g->symbExp);
            expNames.insert_or_assign(g->symbExp, std::string("e") + std::to_string(expNum));
            expNum += 1;
        }
    }

    auto checkProp = [secProp](Node & e, int32_t order) {
        if (secProp == TPS) {
            return checkTpsVal(e);
        }
        else {
            return checkNIVal(e, order);
        }
    };


    auto choose = [](std::set<Node *> & e, int32_t nb, std::set<Node *> & s) {
        int32_t cnt = 0;
        for (const auto & elem : e) {
            s.insert(elem);
            cnt += 1;
            if (cnt == nb) {
                break;
            }
        }
    };

    auto chooseSingle = [](std::set<Node *> & e) -> Node & {
        for (const auto & elem : e) {
            return *elem;
        }
        assert(false);
    };


    /* Modifies y and e */
    std::function<void(std::set<Node *> & y, std::set<Node *> & e)> extend;
    extend = [&chooseSingle, &checkProp, order, &extend](std::set<Node *> & y, std::set<Node *> & e) {
        if (e.size() == 0) {
            return;
        }
        Node & elem = chooseSingle(e);
        y.insert(&elem);
        std::vector<Node *> yVec(y.begin(), y.end());
        Node & conc = Concat(yVec);
        bool res = checkProp(conc, order);
        ctx().nbNIcalls += 1;
        e.erase(&elem);
        if (res) {
            extend(y, e);
        }
        else {
            y.erase(&elem);
            extend(y, e);
        }
    };

    auto tupleEnumBis = [](std::set<Node *> & expsSet, int32_t order, std::vector<std::vector<Node *>> & tuples) {
        // same idea as tupleEnum but with the following differences:
        // - it does not enumerates on gates, but directly on symb exps
        // - there is no partial tuples
        std::vector<Node *> expsVec(expsSet.begin(), expsSet.end());
        Node ** t = new Node * [order];

        std::function<void(int32_t i, int32_t nbTaken)> tupleEnumBisRec;
        tupleEnumBisRec = [order, t, &tuples, &expsVec, &tupleEnumBisRec](int32_t i, int32_t nbTaken) {
            if (nbTaken == order) {
                tuples.emplace_back(t, t + order);
                return;
            }

            for (int32_t idx = i; idx < (int32_t) expsVec.size(); idx += 1) {
                t[nbTaken] = expsVec[idx];
                tupleEnumBisRec(idx + 1, nbTaken + 1);
            }
        };

        tupleEnumBisRec(0, 0);
        delete [] t;
    };

    std::function<bool(std::set<Node *> & x, int32_t d, std::set<Node *> & e, int32_t depth)> check;
    check = [&check, &expNames, &extend, &choose, &checkProp, &tupleEnumBis, order](std::set<Node *> & x, int32_t d, std::set<Node *> & e, int32_t depth) {
        auto localPrint = [depth](std::string param) {
            std::cout << "# ";
            for (int32_t i = 0; i < depth; i += 1) {
                std::cout << "   ";
            }
            std::cout << param << std::endl;
        };

        auto printExps = [&localPrint, &expNames](std::string str, std::set<Node *> & x) {
            std::string s0 = str;
            s0 += " = [";
            for (bool first{true}; const auto & u : x) {
                s0 += (first ? first = false, "" : ", ") + expNames.at(u);
            }
            s0 += "]";
            localPrint(s0);
            //s0 = "";
            //for (int32_t i = 0; i < (int32_t) str.size(); i += 1) {
            //    s0 += " ";
            //}
            //s0 += " = [";
            //for (bool first{true}; const auto & u : x) {
            //    s0 += (first ? first = false, "" : ", ") + u->toString();
            //}
            //s0 += "]";
            //localPrint(s0);
        };


        localPrint(std::string("check (d = ") + std::to_string(d) + ")");
        printExps("x", x);
        printExps("e", e);

        assert((int32_t) x.size() + d == order);
        if (d <= (int32_t) e.size()) {
            std::set<Node *> y;
            choose(e, d, y);
            printExps("y", y);
            std::set<Node *> z(x);
            z.insert(y.begin(), y.end());
            printExps("(x, y)", z);
            std::vector<Node *> zVec(z.begin(), z.end());
            Node & conc = Concat(zVec);
            bool h = checkProp(conc, order);
            ctx().nbNIcalls += 1;
            if (!h) {
                localPrint("# checkProp(x, y) returned false");
                return false;
            }

            std::set<Node *> eMinusy;
            std::set_difference(e.begin(), e.end(), y.begin(), y.end(), std::inserter(eMinusy, eMinusy.end()));
            // Here z is extended, i.e. z is yc
            // yc = extend(z, e - y);
            printExps("eMinusy", eMinusy);
            extend(z, eMinusy);
            std::set<Node *> & yc = z;
            localPrint("calling extend");
            printExps("yc", yc);
            std::set<Node *> & eMinusyc = eMinusy;
            // eMinusyc = e - yc;
            std::set_difference(e.begin(), e.end(), yc.begin(), yc.end(), std::inserter(eMinusyc, eMinusyc.end()));
            printExps("eMinusyc", eMinusyc);
            std::set<Node *> ycMinusx;
            //ycMinusx = yc - x;
            std::set_difference(yc.begin(), yc.end(), x.begin(), x.end(), std::inserter(ycMinusx, ycMinusx.end()));
            printExps("ycMinusx", ycMinusx);
            bool res = check(x, d, eMinusyc, depth + 1);
            if (!res) {
                localPrint("# Not res (main check), return false");
                return false;
            }
            std::vector<std::vector<Node *>> tuples;
            for (int32_t i = 1; i < d; i += 1) {
                tupleEnumBis(ycMinusx, i, tuples);
                for (const auto & t : tuples) {
                    std::set<Node *> xUniont(x);
                    xUniont.insert(t.begin(), t.end());
                    bool res = check(xUniont, d - i, eMinusyc, depth + 1);
                    if (!res) {
                        localPrint("# Not res (check in for loop), return false");
                        return false;
                    }
                }
                tuples.clear();
            }
            return true;
        }
        else {
            return true;
        }
    };

    std::cout << "# reducedGatesExp:" << std::endl;
    for (const auto & exp : reducedGatesExp) {
        std::cout << "#   Exp: " << exp->toString() << std::endl;
    }
    std::set<Node *> s;
    bool res = check(s, order, reducedGatesExp, 0);
    std::cout << "# Res for Barthe Algo: " << res << std::endl;
    std::cout << "# Nb. NI calls: " <<  ctx().nbNIcalls << std::endl;
    *nbCheck = ctx().nbNIcalls;
    if (res) {
        return false;
    }
    else {
        return true;
    }
}





// checkSecurity functions
int32_t checkSecurity(int32_t order, bool withGlitches, SecurityProperty secProp, std::vector<HWElement *> & outputs, bool noFalsePositive, bool verbose) {
    int32_t nbCheck;
    return checkSecurity(order, withGlitches, secProp, outputs, noFalsePositive, &nbCheck, verbose);
}


int32_t checkSecurity(int32_t order, bool withGlitches, SecurityProperty secProp, std::vector<std::vector<HWElement *>> & outputList, bool noFalsePositive, bool verbose) {
    int32_t nbCheck;
    return checkSecurity(order, withGlitches, secProp, outputList, noFalsePositive, &nbCheck, verbose);
}


int32_t checkSecurity(int32_t order, bool withGlitches, SecurityProperty secProp, std::vector<HWElement *> & outputs, bool noFalsePositive, int32_t * nbCheck, bool verbose) {
    std::vector<std::vector<HWElement *>> outputList;
    outputList.push_back(outputs);
    return checkSecurity(order, withGlitches, secProp, outputList, noFalsePositive, nbCheck, verbose);
}


static void tupleEnum(std::vector<HWElement *> & gateList, int32_t order, bool withGlitches, bool includePartialTuples, std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>>> & tuples) {

    if (gateList.size() == 0) {
        return;
    }
    // If there are fewer gates than the order, the tuple containing all the gates must be checked
    const int32_t tupleLen = std::min(order, (int32_t) gateList.size());
    HWElement ** t = new HWElement * [tupleLen];

    std::function<void(int32_t i, int32_t nbTaken, std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>>> & tuples)> tupleEnumRec;

    tupleEnumRec = [&tupleEnumRec, &gateList, withGlitches, includePartialTuples, tupleLen, &t](int32_t i, int32_t nbTaken, std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>>> & tuples) {
        auto getLeakExps = [withGlitches](HWElement ** gates, int32_t nbTaken, std::set<Node *> & s) {
            for (int32_t i = 0; i < nbTaken; i += 1) {
                HWElement * gate = gates[i];
                if (withGlitches) {
                    for (const auto & leakExp : gate->leakageOut) {
                        s.insert(leakExp);
                    }
                }
                else {
                    s.insert(gate->symbExp);
                }
            }
        };
    
        if (nbTaken == tupleLen || (includePartialTuples && nbTaken > 0)) {
            std::set<Node *> s;
            getLeakExps(t, nbTaken, s);
            std::vector<Node *> v(s.begin(), s.end());
            std::vector<HWElement *> w(t, t + nbTaken);
            tuples.emplace_back(std::move(v), std::move(w));
            if (nbTaken == tupleLen) {
                return;
            }
        }

        for (int32_t idx = i; idx < (int32_t) gateList.size(); idx += 1) {
            t[nbTaken] = gateList[idx];
            tupleEnumRec(idx + 1, nbTaken + 1, tuples);
        }
    };

    tupleEnumRec(0, 0, tuples);

    delete [] t;
}




static void tupleEnumPINI(std::vector<std::vector<HWElement *>> & outputList, std::vector<HWElement *> & internalGatesList, int32_t order, bool withGlitches, bool includePartialTuples, std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>, int32_t, std::set<int32_t>>> & tuples) {

    std::function<void(int32_t nbOutputIndices)> tupleEnumPINIOutputIndices;
    tupleEnumPINIOutputIndices = [&](int32_t nbOutputIndices) {
        //std::cout << "# nbOutputIndices : " << nbOutputIndices << std::endl;
        int32_t nbShares = (int32_t) outputList[0].size();

        std::function<void(std::vector<int32_t> & outputSharesTaken, int32_t nbInternalProbesToTake)> tupleEnumPINIInternal;
        tupleEnumPINIInternal = [&](std::vector<int32_t> & outputSharesTaken, int32_t nbInternalProbesToTake) {
            //std::cout << "#    outputSharesTaken : ";
            //for (const auto & e : outputSharesTaken) {
            //    std::cout << e << ", ";
            //}
            //std::cout << std::endl;
            //std::cout << "#    nbInternalProbesToTake : " << nbInternalProbesToTake << std::endl;
            int32_t nbProbes = (int32_t) outputSharesTaken.size() * (int32_t) outputList.size() + nbInternalProbesToTake;
            HWElement ** t = new HWElement * [nbProbes];
            int32_t idx = 0;
            for (const auto & i : outputSharesTaken) {
                for (const auto & output : outputList) {
                    t[idx] = output[i];
                    idx += 1;
                }
            }
            assert(idx == (int32_t) outputSharesTaken.size() * (int32_t) outputList.size());

            std::function<void(int32_t nextInternalProbeToTakeIndex, int32_t nbInternalProbesTaken)> tupleEnumPINIInternalRec;
            tupleEnumPINIInternalRec = [&](int32_t nextInternalProbeToTakeIndex, int32_t nbInternalProbesTaken) {

                auto getLeakExps = [withGlitches](HWElement ** gates, int32_t nbInternalProbesTaken, std::set<Node *> & s) {
                    for (int32_t j = 0; j < nbInternalProbesTaken; j += 1) {
                        HWElement * gate = gates[j];
                        if (withGlitches) {
                            for (const auto & leakExp : gate->leakageOut) {
                                s.insert(leakExp);
                            }
                        }
                        else {
                            s.insert(gate->symbExp);
                        }
                    }
                };

                if (nbInternalProbesTaken == nbInternalProbesToTake || (includePartialTuples && nbInternalProbesTaken > 0)) {
                    assert(nbInternalProbesTaken + (int32_t) outputSharesTaken.size() <= order);
                    int32_t nbProbesTaken = (int32_t) outputSharesTaken.size() * (int32_t) outputList.size() + nbInternalProbesTaken;

                    std::set<Node *> s;
                    getLeakExps(t, nbProbesTaken, s);
                    std::vector<Node *> v(s.begin(), s.end());
                    std::vector<HWElement *> w(t, t + nbProbesTaken);
                    std::set<int32_t> outputSharesIndices(outputSharesTaken.begin(), outputSharesTaken.end());
                    tuples.emplace_back(std::move(v), std::move(w), nbInternalProbesTaken, std::move(outputSharesIndices));
                    if (nbInternalProbesTaken == nbInternalProbesToTake) {
                        return;
                    }
                }
                for (int32_t j = nextInternalProbeToTakeIndex; j < (int32_t) internalGatesList.size(); j += 1) {
                    t[idx + nbInternalProbesTaken] = internalGatesList[j];
                    tupleEnumPINIInternalRec(j + 1, nbInternalProbesTaken + 1);
                }
            };

            tupleEnumPINIInternalRec(0, 0);
            
            delete [] t;
        };

        std::vector<int32_t> outputSharesTaken(nbOutputIndices, 0);

        std::function<void(int32_t nbOutputIndices, int32_t i, int32_t nbOutputIndicesTaken)> tupleEnumPINIOutputIndicesRec;
        tupleEnumPINIOutputIndicesRec = [&](int32_t nbOutputIndices, int32_t i, int32_t nbOutputIndicesTaken) {
            if (nbOutputIndicesTaken == nbOutputIndices) {
                // If there are fewer internal gates than the number of internal probes, all the internal gates are taken
                int32_t nbInternalProbes = std::min(order - nbOutputIndices, (int32_t) internalGatesList.size());
                if (nbOutputIndices + nbInternalProbes > 0) {
                    tupleEnumPINIInternal(outputSharesTaken, nbInternalProbes);
                }
                return;
            }

            for (int32_t idx = i; idx < nbShares; idx += 1) {
                outputSharesTaken[nbOutputIndicesTaken] = idx;
                tupleEnumPINIOutputIndicesRec(nbOutputIndices, idx + 1, nbOutputIndicesTaken + 1);
            }
        };

        tupleEnumPINIOutputIndicesRec(nbOutputIndices, 0, 0);
    };

    for (int32_t nbOutputIndices = 0; nbOutputIndices < order + 1; nbOutputIndices += 1) {
        tupleEnumPINIOutputIndices(nbOutputIndices);
    }
}


static bool allInputSharesAreAccessible(std::set<HWElement *> & gatesToVerify, bool verbose) {
    std::set<Node *> reachableInputShares;
    for (const auto & gate : gatesToVerify) {
        if (gate->nature == GATE && gate->op == INPUT && gate->symbExp->nature == SYMB && gate->symbExp->symbType == 'A') {
            reachableInputShares.insert(gate->symbExp);
        }
    }

    //print(' '.join(map(lambda x: '%s' % x.symbExp.symb, reachableInputShares)))
    if (verbose) {
        std::cout << "# Reachable Input Shares: ";
        for (const auto & n : reachableInputShares) {
            std::cout << *n->symb << " ";
        }
        std::cout << std::endl;
    }

    std::set<Node *> reachableInputSharesSecrets;
    for (const auto & n : reachableInputShares) {
        reachableInputSharesSecrets.insert(&Sharing::getSecret(*n));
    }
    //print(' '.join(map(lambda x: '%s' % x[0].symb, reachableInputSharesSecrets)))
    if (verbose) {
        std::cout << "# Reachable Input Shares Secrets: ";
        for (const auto & s : reachableInputSharesSecrets) {
            std::cout << *s->symb << " ";
        }
        std::cout << std::endl;
    }

    bool allInputShares = true;
    for (const auto & s : reachableInputSharesSecrets) {
        int32_t numShares = 0; // Number of accessible different input shares corresponding to the secret
        for (const auto & n : reachableInputShares) {
            if (&Sharing::getSecret(*n) == s) {
                numShares += 1;
            }
        }
        if (numShares != Sharing::getNbShares(*s)) {
            allInputShares = false;
            break;
        }
    }

    return allInputShares;
}


static void removeIncludedProbes(std::set<HWElement *> & gatesToVerify, std::set<HWElement *> & outputs, SecurityProperty secProp, bool verbose) {
    // Removing probes on wires whose leakage is included in the leakage of another probe
    std::set<HWElement *> toRemove;
    for (const auto & gate : gatesToVerify) {
        for (const auto & g : gatesToVerify) {
            if (g == gate) {
                continue;
            }
            
            if (toRemove.contains(g)) {
                continue;
            }

            // if (gate->leakageOut.issubset(g->leakageOut))
            if (std::includes(g->leakageOut.begin(), g->leakageOut.end(), gate->leakageOut.begin(), gate->leakageOut.end())) {
                if ((secProp == SNI or secProp == PINI or secProp == OPINI) and outputs.contains(gate)) {
                    if (verbose) {
                        std::cout << "# NOT Removing included probe for gate " << gate->num << ": " << *gate->symbExp << " (output and " << secProp2str(secProp) << ")" << std::endl;
                    }
                }
                else {
                    toRemove.insert(gate);
                    if (verbose) {
                        std::cout << "# Removing included probe for gate " << gate->num << ": " << *gate->symbExp << std::endl;
                    }
                }
                break;
            }
        }
    }
    for (const auto & g : toRemove) {
        gatesToVerify.erase(g);
    }
}


// Remove probes corresponding to input shares
static void removeInputSharesProbes(std::set<HWElement *> & gatesToVerify, std::set<HWElement *> & outputs, SecurityProperty secProp, bool verbose) {
    std::set<HWElement *> gatesToVerifyCopy = gatesToVerify;

    for (const auto & g : gatesToVerifyCopy) {
        if (g->symbExp->nature == SYMB && g->symbExp->symbType == 'A') {
            if ((secProp == SNI or secProp == PINI or secProp == OPINI) and outputs.contains(g)) {
                if (verbose) {
                    std::cout << "# NOT Removing input share probe for gate " << g->num << ": " << *g->symbExp << " (output and " << secProp2str(secProp) << ")" << std::endl;
                }
            }
            else {
                gatesToVerify.erase(g);
                if (verbose) {
                    std::cout << "# Removing input share probe for gate " << g->num << ": " << *g->symbExp << std::endl;
                }
            }
        }
    }
}


// Remove the gate / probe if it contains an expression with only one input share index (ai.bi) and no random
static void removeAiBiProbes(std::set<HWElement *> & gatesToVerify, std::set<HWElement *> & outputs, SecurityProperty secProp, bool verbose) {
    std::set<HWElement *> gatesToVerifyCopy = gatesToVerify;

    for (const auto & g : gatesToVerifyCopy) {
        int index = -1;
        bool singleIndex = true;
        for (const auto & [secret, val] : g->symbExp->shareOcc) {
            if (val.size() > 1) {
                singleIndex = false;
                break;
            }
            else {
                if (index == -1) {
                    index = Sharing::getShareNum(*val.begin()->first);
                }
                else if (index != Sharing::getShareNum(*val.begin()->first)) {
                    singleIndex = false;
                    break;
                }
            }
        }

        if (singleIndex && g->symbExp->maskingMaskOcc.size() + g->symbExp->otherMaskOcc.size() == 0) {
            if ((secProp == SNI or secProp == PINI or secProp == OPINI) and outputs.contains(g)) {
                if (verbose) {
                    std::cout << "# NOT Removing \"ai.bi\" probe for gate " << g->num << ": " << *g->symbExp << " (output and " << secProp2str(secProp) << ")" << std::endl;
                }
            }
            else {
                gatesToVerify.erase(g);
                if (verbose) {
                    std::cout << "# Removing \"ai.bi\" probe for gate " << g->num << ": " << *g->symbExp << std::endl;
                }
            }
        }
    }
}


// Remove the gate / probe if it contains at most one share per input and no random
static void removeAiBjProbes(std::set<HWElement *> & gatesToVerify, std::set<HWElement *> & outputs, SecurityProperty secProp, bool verbose) {
    std::set<HWElement *> gatesToVerifyCopy = gatesToVerify;

    for (const auto & g : gatesToVerifyCopy) {
        bool moreThanOneShare = false;
        for (const auto & [secret, val] : g->symbExp->shareOcc) {
            if (val.size() > 1) {
                moreThanOneShare = true;
                break;
            }
        }

        if (!moreThanOneShare && g->symbExp->maskingMaskOcc.size() + g->symbExp->otherMaskOcc.size() == 0) {
            if ((secProp == SNI or secProp == PINI or secProp == OPINI) and outputs.contains(g)) {
                if (verbose) {
                    std::cout << "# NOT Removing \"ai.bj\" probe for gate " << g->num << ": " << *g->symbExp << " (output and " << secProp << ")" << std::endl;
                }
            }
            else {
                gatesToVerify.erase(g);
                if (verbose) {
                    std::cout << "# Removing \"ai.bj\" probe for gate " << g->num << ": " << *g->symbExp << std::endl;
                }
            }
        }
    }
}



// Without glitches, the leakage of a gate is its expression: gates with the same
// expression (in practice, the input and output of a register) are equivalent probes.
// Only one of them is kept (an output if one of them is an output, for SNI, PINI and OPINI)
static void removeSameExpProbes(std::set<HWElement *> & gatesToVerify, std::set<HWElement *> & outputs, bool verbose) {
    std::vector<HWElement *> gates(gatesToVerify.begin(), gatesToVerify.end());
    std::sort(gates.begin(), gates.end(), [](HWElement * a, HWElement * b) {
        return a->num < b->num;
    });
    std::map<Node *, std::vector<HWElement *>> byExp;
    for (const auto & g : gates) {
        byExp[g->symbExp].push_back(g);
    }
    int32_t nbRemoved = 0;
    for (const auto & [exp, sameExpGates] : byExp) {
        if (sameExpGates.size() < 2) {
            continue;
        }
        bool hasOutput = false;
        for (const auto & g : sameExpGates) {
            if (outputs.contains(g)) {
                hasOutput = true;
            }
        }
        bool kept = false;
        for (const auto & g : sameExpGates) {
            bool keep;
            if (outputs.contains(g)) {
                keep = true;
            }
            else {
                keep = !hasOutput && !kept;
            }
            if (keep) {
                kept = true;
            }
            else {
                gatesToVerify.erase(g);
                nbRemoved += 1;
            }
        }
    }
    if (verbose) {
        std::cout << "# Removed " << nbRemoved << " probe(s) with the same expression as another probe" << std::endl;
    }
}


// Remove the gate / probe if it has no non-masking randoms, exactly the same masking randoms and the same or a subset of the input shares of another gate
static void removeRedundantProbes(std::set<HWElement *> & gatesToVerify, std::set<HWElement *> & outputs, SecurityProperty secProp, bool verbose) {
    // FIXME: why sorting? the only interest would be not to make all cross comparisons, based on the fact that children nodes are traversed first
    //        i.e. for h, we can start at index j = i + 1 if i is the index of g
    // However, the copy in another container is necessary because we remove elements while traversing them
    std::vector<HWElement *> gatesToVerifyVec(gatesToVerify.begin(), gatesToVerify.end());
    std::sort(gatesToVerifyVec.begin(), gatesToVerifyVec.end(), [](HWElement * a, HWElement * b) {
            return a->num < b->num;
    });
    std::set<HWElement *> withdrawnGates;

    for (const auto & g : gatesToVerifyVec) {
        // For SNI and PINI, we do not want to remove output gates
        if ((secProp == SNI or secProp == PINI or secProp == OPINI) and outputs.contains(g)) {
            continue;
        }

        bool verifyGate = true;
        if (g->symbExp->otherMaskOcc.size() == 0 || (g->symbExp->nature == SYMB && g->symbExp->symbType == 'M')) {
            for (const auto & h : gatesToVerifyVec) {
                if (g == h) {
                    continue;
                }
                if (withdrawnGates.contains(h)) {
                        continue;
                }

                std::set<Node *> gShares;
                for (const auto & [secret, val] : g->symbExp->shareOcc) {
                    for (const auto & [sh, num] : val) {
                        gShares.insert(sh);
                    }
                }
                std::set<Node *> hShares;
                for (const auto & [secret, val] : h->symbExp->shareOcc) {
                    for (const auto & [sh, num] : val) {
                        hShares.insert(sh);
                    }
                }

                if (h->symbExp->otherMaskOcc.size() == 0) {
                    //std::cout << "# test of gate " << g->num << " with gate " << h->num << std::endl;
                    std::set<Node *> gMasks;
                    std::set<Node *> hMasks;
                    std::transform(g->symbExp->maskingMaskOcc.begin(), g->symbExp->maskingMaskOcc.end(), std::inserter(gMasks, gMasks.end()), [](auto pair){ return pair.first; });
                    std::transform(h->symbExp->maskingMaskOcc.begin(), h->symbExp->maskingMaskOcc.end(), std::inserter(hMasks, hMasks.end()), [](auto pair){ return pair.first; });
                    if (gMasks == hMasks && std::includes(hShares.begin(), hShares.end(), gShares.begin(), gShares.end())) {
                        //std::cout << "# Shares of g: " << setExpsStr(gShares) << std::endl;
                        //std::cout << "# Shares of h: " << setExpsStr(hShares) << std::endl;
                        //std::cout << "# Larger Gate: " << h->num << ": " << *h->symbExp << std::endl;
                        verifyGate = false;
                        break;
                    }
                    else if (g->symbExp->nature == SYMB && g->symbExp->symbType == 'M' && h->symbExp->maskingMaskOcc.size() == 1 && h->symbExp->maskingMaskOcc.count(g->symbExp) == 1) {
                        //if (set([g.symbExp]) == set(h.symbExp.maskingMaskOcc.keys()))
                        //std::cout << "# Larger Gate for " << *g->symbExp << ": " << h->num << ": " << *h->symbExp << std::endl;
                        verifyGate = false;
                        break;
                    }
                }
            }
        }

        if (!verifyGate) {
            if (verbose) {
                std::cout << "# Removing gate " << g->num << ": " << *g->symbExp << std::endl;
            }
            gatesToVerify.erase(g);
            withdrawnGates.insert(g);
        }
    }
}



int32_t checkSecurity(int32_t order, bool withGlitches, SecurityProperty secProp, std::vector<std::vector<HWElement *>> & outputList, bool noFalsePositive, int32_t * nbCheck, bool verbose) {

    std::set<HWElement *> outputs;
    for (const auto & v : outputList) {
        for (const auto & hwe : v) {
            outputs.insert(hwe);
        }
    }

    std::set<HWElement *> gatesToVerify;
    for (const auto & gate : outputs) {
        getReachableGates(gate, gatesToVerify);
    }

    secPropValidity(gatesToVerify, secProp);

    bool completeGadget = allInputSharesAreAccessible(gatesToVerify, verbose);
    if (not completeGadget) {
        std::cerr << "# Error: Not all input shares are accessible, cannot verify the gadget" << std::endl;
        exit(EXIT_FAILURE);
    }

    // With n shares, a tuple of n probes (one per share) can always recover the secret:
    // the gadget cannot be secure at an order >= n
    {
        std::set<Node *> secrets;
        for (const auto & gate : gatesToVerify) {
            if (gate->nature == GATE && gate->op == INPUT && gate->symbExp->nature == SYMB && gate->symbExp->symbType == 'A') {
                secrets.insert(&Sharing::getSecret(*gate->symbExp));
            }
        }
        for (const auto & secret : secrets) {
            int32_t nbShares = Sharing::getNbShares(*secret);
            if (order >= nbShares) {
                std::cerr << "# Warning: the verification order (" << order << ") is greater than or equal to the number of shares (" << nbShares << ") of secret " << *secret << ": the gadget cannot be secure at this order" << std::endl;
            }
        }
    }

    if (verbose) {
        std::cout << "# Reachable gates (" << gatesToVerify.size() << "): " << setGatesNumStr(gatesToVerify) << std::endl;
    }

    bool doPartialTuples = false;

    if (withGlitches && HWElement::remProbesOpt) {
        removeIncludedProbes(gatesToVerify, outputs, secProp, verbose);
    }

    if (!withGlitches && HWElement::remProbesOpt) {
        removeSameExpProbes(gatesToVerify, outputs, verbose);
    }

    if ((secProp == NI || secProp == RNI || secProp == SNI || secProp == PINI) && HWElement::remProbesOpt) {
        removeInputSharesProbes(gatesToVerify, outputs, secProp, verbose);
        doPartialTuples = true;
    }

    if ((secProp == NI || secProp == RNI || secProp == SNI || secProp == PINI) && HWElement::remProbesOpt) {
        removeAiBiProbes(gatesToVerify, outputs, secProp, verbose);
        doPartialTuples = true;
    }

    if ((secProp == NI || secProp == RNI || secProp == SNI) && HWElement::remProbesOpt) {
        removeAiBjProbes(gatesToVerify, outputs, secProp, verbose);
        doPartialTuples = true;
    }

    if ((secProp == NI || secProp == RNI || secProp == SNI || secProp == PINI || secProp == OPINI) && HWElement::remRedundantProbesOpt) {
        removeRedundantProbes(gatesToVerify, outputs, secProp, verbose);
        doPartialTuples = true;
    }



    std::vector<HWElement *> gates(gatesToVerify.begin(), gatesToVerify.end());
    std::sort(gates.begin(), gates.end(), [](HWElement * a, HWElement * b) {
        return a->num < b->num;
    });

    if (verbose) {
        std::cout << "# Reduced gates (" << gates.size() << "):   " << vecGatesNumStr(gates) << std::endl;
        if (withGlitches) {
            std::cout << "# (in curly braces the leakage)" << std::endl;
        }
        for (const auto & gate : gates) {
            std::cout << "# Gate " << gate->num << ": " << *gate->symbExp;
            if (withGlitches) {
                bool first = true;
                std::cout << " { ";
                for (const auto & n : gate->leakageOut) {
                    if (!first) {
                        std::cout << ", ";
                    }
                    first = false;
                    std::cout << *n;
                }
                std::cout << " }";
            }
            std::cout << std::endl;
        }

        std::cout << "# Outputs: ";
        for (const auto & output : outputList) {
            std::cout << "[ ";
            for (const auto & outputShare : output) {
                std::cout << outputShare->num << " ";
            }
            std::cout << "] ";
        }
        std::cout << std::endl;
    }


    if ((secProp == NI || secProp == TPS) && HWElement::bartheOpt) {
        return bartheOpt(gatesToVerify, order, withGlitches, secProp, nbCheck);
    }


    std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>>> leakingHwe;

    if (verbose) {
        std::cout << "# Starting tuple enumeration" << std::endl;
    }

    if (secProp != PINI && secProp != OPINI) {
        std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>>> tuples;
        tupleEnum(gates, order, withGlitches, doPartialTuples, tuples);

        if (verbose) {
            std::cout << "# Number of tuples: " << tuples.size() << std::endl;
        }

        for (auto & t : tuples) {
            bool res;
            if (secProp == TPS) {
                if (noFalsePositive) {
                    res = tpsNoFalsePositive(std::get<0>(t), true);
                }
                else {
                    res = tps(std::get<0>(t), true);
                }
            }
            else if (secProp == NI) {
                if (noFalsePositive) {
                    res = niNoFalsePositive(std::get<0>(t), std::get<1>(t).size(), true);
                }
                else {
                    res = ni(std::get<0>(t), std::get<1>(t).size(), true);
                }
            }
            else if (secProp == RNI) {
                if (noFalsePositive) {
                    res = rniNoFalsePositive(std::get<0>(t), (order - std::get<1>(t).size()), true);
                }
                else {
                    res = rni(std::get<0>(t), (order - std::get<1>(t).size()), true);
                }
            }
            else if (secProp == SNI) {
                int32_t nbOutputProbes = 0;
                for (const auto & probe : std::get<1>(t)) {
                    if (outputs.contains(probe)) {
                        nbOutputProbes += 1;
                    }
                }
                if (noFalsePositive) {
                    res = niNoFalsePositive(std::get<0>(t), std::get<1>(t).size() - nbOutputProbes, true);
                }
                else {
                    res = ni(std::get<0>(t), std::get<1>(t).size() - nbOutputProbes, true);
                }
            }
            else {
                assert(false);
            }

            if (!res) {
                if (verbose) {
                    std::cout << "# Leaking expression for component(s) (" << vecGatesNumStr(std::get<1>(t)) << "): " << vecExpsStr(std::get<0>(t)) << std::endl;
                }
                leakingHwe.push_back(std::move(t));
            }
        }
        *nbCheck = tuples.size();
    }
    else {
        assert(secProp == PINI || secProp == OPINI);
        std::vector<std::tuple<std::vector<Node *>, std::vector<HWElement *>, int32_t, std::set<int32_t>>> tuples;
        std::vector<HWElement *> internalGates;
        for (const auto & g : gates) {
            if (not outputs.contains(g)) {
                internalGates.push_back(g);
            }
        }
        tupleEnumPINI(outputList, internalGates, order, withGlitches, doPartialTuples, tuples);

        std::vector<std::vector<Node *>> allOutputLeakages;

        if (secProp == OPINI) {
            auto getLeakExpsNode = [&](HWElement & gate) -> Node & {
                if (withGlitches) {
                    std::set<Node *> s;
                    for (const auto & leakExp : gate.leakageOut) {
                        s.insert(leakExp);
                    }
                    std::vector<Node *> v;
                    for (const auto & e : s) {
                        v.push_back(e);
                    }
                    return Concat(v);
                }
                else {
                    return *gate.symbExp;
                }
            };
 
            allOutputLeakages.resize(outputList.size());
            for (int outputIdx = 0; outputIdx < (int) outputList.size(); outputIdx += 1) {
                allOutputLeakages[outputIdx].resize(outputList[outputIdx].size());
                for (int outputShareIdx = 0; outputShareIdx < (int) outputList[outputIdx].size(); outputShareIdx += 1) {
                    allOutputLeakages[outputIdx][outputShareIdx] = &getLeakExpsNode(*outputList[outputIdx][outputShareIdx]);
                }
            }
        }

        if (verbose) {
            std::cout << "# Number of tuples: " << tuples.size() << std::endl;
        }

        for (auto & t : tuples) {
            bool res;
            std::set<int32_t> outputIndexes = std::get<3>(t);
            if (secProp == PINI) {
                if (noFalsePositive) {
                    res = piniNoFalsePositive(std::get<0>(t), std::get<2>(t), outputIndexes, true);
                }
                else {
                    res = pini(std::get<0>(t), std::get<2>(t), outputIndexes, true);
                }
            }
            else {
                assert(secProp == OPINI);
                if (noFalsePositive) {
                    res = opiniNoFalsePositive(std::get<0>(t), std::get<2>(t), outputIndexes, allOutputLeakages, true);
                }
                else {
                    res = opini(std::get<0>(t), std::get<2>(t), outputIndexes, allOutputLeakages, true);
                }
            }

            if (!res) {
                if (verbose) {
                    std::cout << "# Leaking expression for component(s) (" << vecGatesNumStr(std::get<1>(t)) << "): " << vecExpsStr(std::get<0>(t)) << std::endl;
                }
                leakingHwe.push_back({ std::move(std::get<0>(t)), std::move(std::get<1>(t)) });
            }
        }
        *nbCheck = tuples.size();
    }

    int32_t res = leakingHwe.size();
    if (leakingHwe.size() != 0) {
        std::cout <<  "# Following Components\' outputs are not " << secProp2str(secProp) << " secure at order " << order << " " << (withGlitches ? "with" : "without") << " glitches:" << std::endl;
        for (const auto & hwe : leakingHwe) {
            std::cout << "# Leaking expression for component(s) (" << vecGatesNumStr(std::get<1>(hwe)) << "): " << vecExpsStr(std::get<0>(hwe)) << std::endl;
        }
    }
    else {
        std::cout << "# Circuit is secure in the " << secProp2str(secProp) << " security model at order " << order << " " << (withGlitches ? "with" : "without") << " glitches" << std::endl;
    }

    return res;
}

} // namespace vmsi


