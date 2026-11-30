/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/


#ifndef _concrev_hpp_
#define _concrev_hpp_

#include "node.hpp"

namespace vmsi {

bool compareExpsWithExev(Node & e0, Node & e1);
bool compareExpsWithExev(Node & e0, Node & e1, std::map<Node *, Node *> & res, uint64_t * v0, uint64_t * v1);
// Exhaustive search of values of the inputs of e such that e is equal to value (a constant
// of the same width as e). Returns true if such values exist, and fills inputs with the
// value of each input symbol (bits not appearing in e after simplification are set to 0)
bool findInputsForValueWithExev(Node & e, Node & value);
bool findInputsForValueWithExev(Node & e, Node & value, std::map<Node *, Node *> & inputs);
bool compareExpsWithRandev(Node & e0, Node & e1, int32_t nbEval);
bool compareExpsWithRandev(Node & e0, Node & e1, int32_t nbEval, std::map<Node *, Node *> & res, uint64_t * v0, uint64_t * v1);
bool getDistribWithExev(Node & e, bool * rud);
bool isTPSWithExev(Node & e);
bool isNIWithExev(Node & e, int32_t maxShareOcc);
bool isRNIWithExev(Node & e, int32_t diff);
bool isPINIWithExev(Node & e, int32_t maxShareOcc, std::set<int> & outputIndexes);
// Complete OPINI check with exhaustive evaluation: the output leakages of the share indexes
// used by the probes are added, and the check is made again, until no index is added
bool isOPINIWithExev(std::vector<Node *> & exps, int32_t maxShareOcc, const std::set<int> & outputIndexes, std::vector<std::vector<Node *>> & allOutputsLeakages);
// One step of the OPINI check (used by checkProperty): the indexes of the effective shares
// which are not in outputIndexes are added to additionalInputIndexes; returns false if there
// are more than maxShareOcc such indexes. Not sufficient alone: the check must then be made
// again with the output leakages of these indexes (see isOPINIWithExev)
bool isOPINIWithExevStep(Node & e, int32_t maxShareOcc, std::set<int> & outputIndexes, std::set<int> & additionalInputIndexes);
Node & getExpValue(Node & node, std::map<Node *, Node *> & m);
// Frees the internal state of the concrete evaluation (to be called before Node::cleanup())
void concrevCleanup();

int32_t getSymbolicBitsNum(Node & n);
int32_t getMaxSymbVarWidth(Node & n);

} // namespace vmsi


#endif

