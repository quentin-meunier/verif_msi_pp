
#include <pybind11/pybind11.h>
#include <pybind11/functional.h>
#include <pybind11/stl.h>
#include <verif_msi_pp.hpp>

#include <optional>
#include <map>


namespace py = pybind11;


Node & bindConcat(py::args & args) {
    std::vector<Node *> pyArgs;
    for (const auto & arg : args) {
        pyArgs.push_back(&py::cast<Node &>(arg));
    }
    return Concat(pyArgs);
}


Node & bindGMul(py::args & args) {
    std::vector<Node *> pyArgs;
    for (const auto & arg : args) {
        pyArgs.push_back(&py::cast<Node &>(arg));
    }
    return GMul(pyArgs);
}


py::tuple bindCompareExpsWithExev(Node & e0, Node & e1) {
    std::map<Node *, Node *> res;
    uint64_t v0;
    uint64_t v1;
    bool equal = compareExpsWithExev(e0, e1, res, &v0, &v1);
    if (equal) {
        return py::make_tuple(py::none(), py::none(), py::none());
    }
    else {
        py::dict pyres;
        for (const auto & [k, v] : res) {
            pyres[py::cast(k, py::return_value_policy::reference)] = py::cast(v, py::return_value_policy::reference);
        }
        return py::make_tuple(pyres, v0, v1);
    }
}


// Returns a dict {symbol: value} such that e is equal to value, or None if there is none
py::object bindFindInputsForValueWithExev(Node & e, Node & value) {
    std::map<Node *, Node *> inputs;
    if (!findInputsForValueWithExev(e, value, inputs)) {
        return py::none();
    }
    py::dict pyres;
    for (const auto & [k, v] : inputs) {
        pyres[py::cast(k, py::return_value_policy::reference)] = py::cast(v, py::return_value_policy::reference);
    }
    return pyres;
}


py::tuple bindCompareExpsWithRandev(Node & e0, Node & e1, int32_t nbEval) {
    std::map<Node *, Node *> res;
    uint64_t v0;
    uint64_t v1;
    bool equal = compareExpsWithRandev(e0, e1, nbEval, res, &v0, &v1);
    if (equal) {
        return py::make_tuple(py::none(), py::none(), py::none());
    }
    else {
        py::dict pyres;
        for (const auto & [k, v] : res) {
            pyres[py::cast(k, py::return_value_policy::reference)] = py::cast(v, py::return_value_policy::reference);
        }
        return py::make_tuple(pyres, v0, v1);
    }
}


py::tuple bindGetDistribWithExev(Node & e) {
    bool rud;
    bool retval = getDistribWithExev(e, &rud);
    return py::make_tuple(retval, rud);
}


void bindDumpCircuit(const char * filename, py::args & outputs) {
    std::vector<HWElement *> cppOutputs;
    for (const auto & output : outputs) {
        cppOutputs.push_back(&py::cast<HWElement &>(output));
    }
    dumpCircuit(filename, cppOutputs);
}


// checkSecurity(order, withGlitches, secProp, *outputs, noFalsePositive=False, verbose=False)
py::tuple bindCheckSecurity(int32_t order, bool withGlitches, const std::string & secProp, py::args & outputs, const py::kwargs & kwargs) {
    bool noFalsePositive = false;
    bool verbose = false;
    for (const auto & [key, value] : kwargs) {
        std::string k = py::cast<std::string>(key);
        if (k == "noFalsePositive") {
            noFalsePositive = py::cast<bool>(value);
        }
        else if (k == "verbose") {
            verbose = py::cast<bool>(value);
        }
        else {
            throw py::type_error("checkSecurity() got an unexpected keyword argument '" + k + "' (expected: noFalsePositive, verbose)");
        }
    }
    SecurityProperty sp = PROP_NONE;
    int32_t nbCheck;
    if (secProp == "tps") {
        sp = TPS;
    }
    else if (secProp == "ni") {
        sp = NI;
    }
    else if (secProp == "sni") {
        sp = SNI;
    }
    else if (secProp == "rni") {
        sp = RNI;
    }
    else if (secProp == "pini") {
        sp = PINI;
    }
    else if (secProp == "opini") {
        sp = OPINI;
    }
    else {
        throw py::value_error("Unknown security property '" + secProp + "' (expected: tps, ni, sni, rni, pini or opini)");
    }
    std::vector<std::vector<HWElement *>> cppOutputList;
    if (outputs.size() > 0 && py::isinstance<py::list>(outputs[0])) {
        // Python call looked like checkSecurity(..., outputA, outputB, outputC)
        for (const auto & output : outputs) {
            std::vector<HWElement *> outputShares;
            for (const auto & share : output.cast<py::list>()) {
                outputShares.push_back(&py::cast<HWElement &>(share));
            }
            cppOutputList.push_back(outputShares);
        }
    }
    else {
        // Python call looked like checkSecurity(..., share1, share2, share3)
        std::vector<HWElement *> outputShares;
        for (const auto & share : outputs) {
            outputShares.push_back(&py::cast<HWElement &>(share));
        }
        cppOutputList.push_back(outputShares);
    }

    int32_t nbLeak;
    nbLeak = checkSecurity(order, withGlitches, sp, cppOutputList, noFalsePositive, &nbCheck, verbose);
    return py::make_tuple(nbLeak, nbCheck);
}


py::tuple bindGetRealShares(Node & s, int nbShares) {
    auto tup = py::tuple(nbShares);
    std::vector<Node *> shares = getRealShares(s, nbShares);
    for (int32_t i = 0; i < nbShares; i += 1) {
        tup[i] = shares[i];
    }
    return tup;
}


py::tuple bindGetPseudoShares(Node & s, int nbShares) {
    py::tuple tup(nbShares);
    std::vector<Node *> shares = getPseudoShares(s, nbShares);
    for (int32_t i = 0; i < nbShares; i += 1) {
        tup[i] = shares[i];
    }
    return tup;
}


py::object bindLitteralInteger(Node & e) {
    uint64_t val;
    bool isLitteral = litteralInteger(e, &val);
    if (isLitteral) {
        return py::cast(val);
    }
    else {
        return py::none();
    }
}


static std::vector<uint8_t *> pyAllocatedArrays;


void bindRegisterArray(std::string & name, int32_t inWidth, int32_t outWidth, py::object addr, int32_t size, std::function<Node &(Node &)> & func, std::optional<py::list> content, bool isPermutation) {

    int32_t elemSize = 0;
    uint8_t * cppContent = NULL;
    if (content.has_value()) {
        int32_t nbElems = (int32_t) content.value().size();
        if (nbElems == 0) {
            throw py::value_error("registerArray: content of array '" + name + "' is empty (pass None for an array without content)");
        }
        elemSize = size / nbElems;
        if (size != elemSize * nbElems or (elemSize != 1 and elemSize != 2 and elemSize != 4 and elemSize != 8)) {
            throw py::value_error("registerArray: size (" + std::to_string(size) + " bytes) of array '" + name + "' is not 1, 2, 4 or 8 times its number of elements (" + std::to_string(nbElems) + ")");
        }
        cppContent = (uint8_t *) malloc(size);
        int32_t i = 0;
        for (const auto & v : content.value()) {
            if (elemSize == 1) {
                cppContent[i] = py::cast<uint8_t>(v);
            }
            else if (elemSize == 2) {
                ((uint16_t *) cppContent)[i] = py::cast<uint16_t>(v);
            }
            else if (elemSize == 4) {
                ((uint32_t *) cppContent)[i] = py::cast<uint32_t>(v);
            }
            else if (elemSize == 8) {
                ((uint64_t *) cppContent)[i] = py::cast<uint64_t>(v);
            }
            else {
                assert(false);
            }
            i += 1;
        }
    }

    uint64_t cppAddr;
    if (addr.is(py::none())) {
        cppAddr = 0x0;
    }
    else {
        cppAddr = py::cast<uint64_t>(addr);
    }

    registerArray(name, inWidth, outWidth, cppAddr, size, func, cppContent, elemSize, isPermutation);
    if (cppContent != NULL) {
        pyAllocatedArrays.push_back(cppContent);
    }
}


void bindVerifMSICleanup() {
    for (uint8_t * ptr : pyAllocatedArrays) {
        free(ptr);
    }
    pyAllocatedArrays.clear();
    verifMSICleanup();
}


py::tuple bindGetArrayAndOffset(Node & addr) {
    Node * offset;
    ArrayExp & arr = getArrayAndOffset(addr, &offset);
    Node & off = *offset;
    return py::make_tuple(py::cast(&arr, py::return_value_policy::reference), py::cast(&off, py::return_value_policy::reference));
}


HWElement & bindAndGate(py::args & args) {
    std::vector<HWElement *> pyArgs;
    for (const auto & arg : args) {
        pyArgs.push_back(&py::cast<HWElement &>(arg));
    }
    return andGate(pyArgs);
}


HWElement & bindOrGate(py::args & args) {
    std::vector<HWElement *> pyArgs;
    for (const auto & arg : args) {
        pyArgs.push_back(&py::cast<HWElement &>(arg));
    }
    return orGate(pyArgs);
}


HWElement & bindXorGate(py::args & args) {
    std::vector<HWElement *> pyArgs;
    for (const auto & arg : args) {
        pyArgs.push_back(&py::cast<HWElement &>(arg));
    }
    return xorGate(pyArgs);
}


py::tuple bindCheckTpsVal(Node & e) {
    bool usedBitExp;
    bool res = checkTpsVal(e, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0; // no more implemented in C++
    return retval;
}


py::tuple bindCheckNIVal(Node & e, int maxShareOcc) {
    bool usedBitExp;
    bool res = checkNIVal(e, maxShareOcc, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0; // no more implemented in C++
    return retval;
}


py::tuple bindCheckRNIVal(Node & e, int diff) {
    bool usedBitExp;
    bool res = checkRNIVal(e, diff, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0; // no more implemented in C++
    return retval;
}


py::tuple bindCheckPINIVal(Node & e, py::args & args) {
    bool usedBitExp;
    int32_t maxShareOcc = py::cast<int32_t>(args[0]);
    std::set<int> outputIndexes;
    for (const auto & arg : args[1]) {
        outputIndexes.insert(py::cast<int>(arg));
    }
    bool res = checkPINIVal(e, maxShareOcc, outputIndexes, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0; // no more implemented in C++
    return retval;
}


py::tuple bindCheckOPINIVal(Node & e, py::args & args) {
    bool usedBitExp;
    int32_t maxShareOcc = py::cast<int32_t>(args[0]);
    std::set<int> outputIndexes;
    for (const auto & arg : args[1]) {
        outputIndexes.insert(py::cast<int>(arg));
    }
    std::vector<std::vector<Node *>> allOutputLeakages = args[2].cast<std::vector<std::vector<Node *>>>();

    bool res = checkOPINIVal(e, maxShareOcc, outputIndexes, allOutputLeakages, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0; // no more implemented in C++
    return retval;
}


py::tuple bindCheckTpsTrans(Node & e0, Node & e1) {
    bool usedBitExp;
    bool res = checkTpsTrans(e0, e1, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0;
    return retval;
}


py::tuple bindCheckNITrans(Node & e0, Node & e1, int maxShareOcc) {
    bool usedBitExp;
    bool res = checkNITrans(e0, e1, maxShareOcc, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0;
    return retval;
}


py::tuple bindCheckRNITrans(Node & e0, Node & e1, int diff) {
    bool usedBitExp;
    bool res = checkRNITrans(e0, e1, diff, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0;
    return retval;
}


py::tuple bindCheckPINITrans(Node & e0, Node & e1, py::args & args) {
    bool usedBitExp;
    int32_t maxShareOcc = py::cast<int32_t>(args[0]);
    std::set<int> outputIndexes;
    for (const auto & arg : args[1]) {
        outputIndexes.insert(py::cast<int>(arg));
    }
    bool res = checkPINITrans(e0, e1, maxShareOcc, outputIndexes, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0;
    return retval;
}


py::tuple bindCheckOPINITrans(Node & e0, Node & e1, py::args & args) {
    bool usedBitExp;
    int32_t maxShareOcc = py::cast<int32_t>(args[0]);
    std::set<int> outputIndexes;
    for (const auto & arg : args[1]) {
        outputIndexes.insert(py::cast<int>(arg));
    }
    std::vector<std::vector<Node *>> allOutputLeakages = args[2].cast<std::vector<std::vector<Node *>>>();

    bool res = checkOPINITrans(e0, e1, maxShareOcc, outputIndexes, allOutputLeakages, &usedBitExp);
    py::tuple retval(3);
    retval[0] = res;
    retval[1] = usedBitExp;
    retval[2] = 0; // no more implemented in C++
    return retval;
}


bool bindPini(Node & e, int maxShareOcc, py::args & args) {
    std::set<int> outputIndexes;
    for (const auto & arg : args) {
        outputIndexes.insert(py::cast<int>(arg));
    }
    return pini(e, maxShareOcc, outputIndexes, false);
}


Node & bindGetSymbolByName(std::string & name) {
    return getSymbolByName(name);
}


PYBIND11_MODULE(_core, m) {
    m.doc() = "_core plugin";
    py::class_<Node>(m, "Node")
        .def("__xor__", &Node::operator^, py::return_value_policy::reference)
        .def("__and__", &Node::operator&, py::return_value_policy::reference)
        .def("__or__", &Node::operator|, py::return_value_policy::reference)
        .def("__invert__", &Node::operator~, py::return_value_policy::reference)
        .def("__add__", &Node::operator+, py::return_value_policy::reference)
        .def("__sub__", py::overload_cast<Node &>(&Node::operator-), py::return_value_policy::reference)
        .def("__neg__", py::overload_cast<>(&Node::operator-), py::return_value_policy::reference)
        .def("__lshift__", py::overload_cast<int>(&Node::operator<<), py::return_value_policy::reference)
        .def("__lshift__", py::overload_cast<Node &>(&Node::operator<<), py::return_value_policy::reference)
        .def("__rshift__", py::overload_cast<int>(&Node::operator>>), py::return_value_policy::reference)
        .def("__rshift__", py::overload_cast<Node &>(&Node::operator>>), py::return_value_policy::reference)
        .def("__mul__", &Node::operator*, py::return_value_policy::reference)
        .def("__str__", &Node::toString)
        .def("expPrint", &Node::expPrint);
    py::class_<HWElement>(m, "HWElement")
        .def("__str__", &HWElement::toString)
        .def("getSymbExp", &HWElement::getSymbExp, py::return_value_policy::reference);
    py::class_<ArrayExp>(m, "ArrayExp")
        .def("__getitem__", &ArrayExp::operator[], py::return_value_policy::reference)
        .def("kind", &ArrayExp::kindStr)
        .def_readonly("maskPreserving", &ArrayExp::maskPreserving);

    m.def("LShR", py::overload_cast<Node &, int>(&LShR), "Desc.", py::return_value_policy::reference);
    m.def("LShR", py::overload_cast<Node &, Node &>(&LShR), "Desc.", py::return_value_policy::reference);
    m.def("RotateRight", py::overload_cast<Node &, int>(&RotateRight), "Desc.", py::return_value_policy::reference);
    m.def("RotateRight", py::overload_cast<Node &, Node &>(&RotateRight), "Desc.", py::return_value_policy::reference);
    m.def("Concat", &bindConcat, "Desc.", py::return_value_policy::reference);
    m.def("Extract", py::overload_cast<int, int, Node &>(&Extract), "Desc.", py::return_value_policy::reference);
    m.def("Extract", py::overload_cast<Node &, Node &, Node &>(&Extract), "Desc.", py::return_value_policy::reference);
    m.def("ZeroExt", py::overload_cast<int, Node &>(&ZeroExt), "Desc.", py::return_value_policy::reference);
    m.def("ZeroExt", py::overload_cast<Node &, Node &>(&ZeroExt), "Desc.", py::return_value_policy::reference);
    m.def("SignExt", py::overload_cast<int, Node &>(&SignExt), "Desc.", py::return_value_policy::reference);
    m.def("SignExt", py::overload_cast<Node &, Node &>(&SignExt), "Desc.", py::return_value_policy::reference);
    m.def("GMul", &bindGMul, "Desc.", py::return_value_policy::reference);
    m.def("GPow", &GPow, "Desc.", py::return_value_policy::reference);
    m.def("GLog", &GLog, "Desc.", py::return_value_policy::reference);

    m.def("checkTpsVal", &bindCheckTpsVal, "Desc.");
    m.def("checkNIVal", &bindCheckNIVal, "Desc.");
    m.def("checkRNIVal", &bindCheckRNIVal, "Desc.");
    m.def("checkPINIVal", &bindCheckPINIVal, "Desc.");
    m.def("checkOPINIVal", &bindCheckOPINIVal, "Desc.");
    m.def("checkTpsTrans", &bindCheckTpsTrans, "Desc.");
    m.def("checkNITrans", &bindCheckNITrans, "Desc.");
    m.def("checkRNITrans", &bindCheckRNITrans, "Desc.");
    m.def("checkPINITrans", &bindCheckPINITrans, "Desc.");
    m.def("checkOPINITrans", &bindCheckOPINITrans, "Desc.");

    m.def("compareExpsWithExev", &bindCompareExpsWithExev, "Desc.");
    m.def("compareExpsWithRandev", &bindCompareExpsWithRandev, "Desc.");
    m.def("findInputsForValueWithExev", &bindFindInputsForValueWithExev, "Values of the inputs of e such that e == value (exhaustive search), or None", py::arg("e"), py::arg("value"));
    m.def("getDistribWithExev", &bindGetDistribWithExev, "Desc.");

    m.def("andGate", &bindAndGate, py::return_value_policy::reference);
    m.def("orGate", &bindOrGate, py::return_value_policy::reference);
    m.def("xorGate", &bindXorGate, py::return_value_policy::reference);
    m.def("notGate", &notGate, py::return_value_policy::reference);
    m.def("inputGate", &inputGate, py::return_value_policy::reference);
    m.def("Register", &Register, py::return_value_policy::reference);
    m.def("dumpCircuit", &bindDumpCircuit, "Desc.");
    m.def("checkSecurity", &bindCheckSecurity, "Desc.");

    m.def("getBitDecomposition", &getBitDecomposition, "Desc.", py::return_value_policy::reference);
    m.def("simplify", py::overload_cast<Node &, bool>(&simplify), "Desc.", py::arg("Node"), py::arg("useSingleBitVariables") = false, py::return_value_policy::reference);
    // m.def("simplifyCore", &simplifyCore, "Desc.", py::return_value_policy::reference);
    m.def("equivalence", &equivalence, "Desc.");

    m.def("tps", py::overload_cast<Node &, bool, bool>(&tps), "Desc.", py::arg("nodeIn"), py::arg("bitDecompose") = false, py::arg("verbose") = false);
    m.def("ni", py::overload_cast<Node &, int, bool, bool>(&ni), "Desc.", py::arg("nodeIn"), py::arg("maxShareOcc"), py::arg("bitDecompose") = false, py::arg("verbose") = false);
    m.def("rni", py::overload_cast<Node &, int, bool, bool>(&rni), "Desc.", py::arg("nodeIn"), py::arg("diff"), py::arg("bitDecompose") = false, py::arg("verbose") = false);
    m.def("pini", &bindPini, "Desc.");

    m.def("symbol", &symbol, "Desc.", py::return_value_policy::reference);
    m.def("getSymbolByName", &bindGetSymbolByName, "Desc.", py::return_value_policy::reference);
    m.def("constant", &constant, "Desc.", py::return_value_policy::reference);
    m.def("litteralInteger", &bindLitteralInteger, "Desc.");
    m.def("registerArray", &bindRegisterArray, "Desc.", py::arg("name"), py::arg("inWidth"), py::arg("outWidth"), py::arg("addr"), py::arg("size"), py::arg("func"), py::arg("content"), py::arg("isPermutation") = false);
    m.def("getArrayByAddr", &getArrayByAddr, "Desc.", py::return_value_policy::reference);
    m.def("getArrayByName", &getArrayByName, "Desc.", py::return_value_policy::reference);
    m.def("getArrayFuncByAddr", &getArrayFuncByAddr);
    m.def("getArrayFuncByName", &getArrayFuncByName);
    m.def("getArrayAndOffset", &bindGetArrayAndOffset);

    m.def("checkResults", py::overload_cast<Node &, Node &>(&checkResults), "Desc.");
    m.def("checkResults", py::overload_cast<Node &, Node &, bool>(&checkResults), "Desc.");

    m.def("checkTpsResult", &checkTpsResult, "Desc.");
    m.def("checkNIResult", &checkNIResult, "Desc.");
    m.def("getPseudoShares", &bindGetPseudoShares, "Desc.");
    m.def("getRealShares", &bindGetRealShares, "Desc.");

    m.def("printStats", &printStats, "Desc.");
    m.def("verifMSICleanup", &bindVerifMSICleanup, "Desc.");
}
