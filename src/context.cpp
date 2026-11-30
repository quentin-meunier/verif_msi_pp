/*
Copyright (C) 2026, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/


#include "context.hpp"
#include "node.hpp"
#include "hw.hpp"
#include "arrayexp.hpp"
#include "simp_rules.hpp"
#include "tps.hpp"
#include "concrev.hpp"


namespace vmsi {

// Default context, used unless setContext() is called.
// currentContext is constant-initialized (address of a static object).
static Context defaultContext;
Context * currentContext = &defaultContext;


Context * setContext(Context * c) {
    Context * prev = currentContext;
    currentContext = c;
    return prev;
}


void Context::clear() {
    // The cleanup functions of the modules operate on the current context
    Context * prev = setContext(this);
    HWElement::cleanup();
    ArrayExp::cleanup();
    clearSimpRules();
    tpsCleanup();
    concrevCleanup();
    Node::cleanup();
    tpsState.reset();
    concrevState.reset();
    simpRulesState.reset();
    setContext(prev);
}


Context::~Context() {
    // As before the introduction of contexts, the nodes of the default context
    // are not freed at the end of the program (it would only slow down the exit)
    if (this != &defaultContext) {
        clear();
    }
}

} // namespace vmsi
