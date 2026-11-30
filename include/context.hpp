/*
Copyright (C) 2026, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/


#ifndef _context_hpp_
#define _context_hpp_

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "config.hpp"
#include "node.hpp"
#include "sharing.hpp"


namespace vmsi {

class ArrayExp;
class HWElement;


// Internal state of a module (tps, concrev, simp_rules), defined in the module's .cpp file
struct ModuleState {
    virtual ~ModuleState() = default;
};


// State of a verification session: all the nodes, symbols, arrays and gates created,
// and the internal caches. The constant data (operator sets, options) remain static members.
struct Context {
    // Nodes (hash-consing and symbols)
    std::unordered_map<std::tuple<uint64_t, uint64_t, uint64_t, uint64_t>, Node *, HashTuple> cache;
    std::set<Node *> opNodes;
    std::set<Node *> toDelete;
    bool modeTempNode = false;
    // KEEP_NODES or DELETE_NODES (config.hpp): with DELETE_NODES, the nodes created in
    // temporary mode (during the verification of a tuple) are deleted afterwards
    int32_t memoryStrategy = MEMORY_STRATEGY;
    std::unordered_map<int32_t, std::unordered_map<uint64_t, Node *>> cst2node;
    std::unordered_map<std::tuple<uint64_t, uint64_t, uint64_t, uint64_t>, Node *, HashTuple> bigCst2node;
    std::map<std::string, Node *> str2node;
    std::map<std::string, Node *> symb2node;
    std::map<std::string, Node *> symbolsByName;
    std::set<Node *> secretShared;
    int32_t nodeNum = 0;

    // Shares, secrets and bits
    // share -> (secret, share index, pseudo-share equivalent)
    std::unordered_map<const Node *, ShareInfo> shares;
    // secret -> shares (real shares only)
    std::unordered_map<const Node *, std::vector<Node *>> secretShares;
    // bit symbol -> (original symbol, bit index)
    std::unordered_map<const Node *, BitInfo> bits;

    // Arrays
    std::map<std::string, ArrayExp *> allArrays;
    std::set<ArrayExp *> registeredArrays;
    std::map<std::string, ArrayExp *> registeredArraysByName;
    std::map<uint64_t, ArrayExp *> registeredArraysByAddr;

    // Gates
    std::set<HWElement *> allHWElements;
    int32_t hwNodeNum = 0;
    int32_t nbNIcalls = 0;

    // Internal caches of the modules (created on first use)
    std::unique_ptr<ModuleState> tpsState;
    std::unique_ptr<ModuleState> concrevState;
    std::unique_ptr<ModuleState> simpRulesState;

    Context() = default;
    Context(const Context &) = delete;
    Context & operator=(const Context &) = delete;

    // Frees all the nodes, arrays and gates of this context
    void clear();
    ~Context();
};


extern Context * currentContext;

// Current context: used by all the functions of the library
inline Context & ctx() {
    return *currentContext;
}

// Sets the memory strategy (KEEP_NODES or DELETE_NODES) of the current context.
// Must be called before any node is created in the context, so that the two
// strategies are never mixed.
void setMemoryStrategy(int32_t strategy);

// Makes c the current context and returns the previous one.
// Nodes, arrays and gates must only be used with the context in which they were created.
Context * setContext(Context * c);

} // namespace vmsi

#endif
