/*
Copyright (C) 2023, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/


#ifndef _config_hpp_
#define _config_hpp_

#define DELETE_NODES 1
#define KEEP_NODES   2

// Default memory strategy of a context (can be changed with setMemoryStrategy())
#define MEMORY_STRATEGY         KEEP_NODES

#define PROPAGATE_CST_ON_BUILD  true
#define SIMPLIFY_EXTRACT_ON_BUILD true
#define BIT_EXP_ENABLE          true
#define EXTENDED_SIMPLIFY       true
#define BIT_SIMPLIFY_PLUS       false
#define EXTENDED_MERGE_CONCAT   true
#define SEL_MSK_W_NON_MSKNG_OCC true

#define VERIF_REMOVE_CST_IN_ADD true

#define REM_SINGLE_INPUT_PROBES true
#define REM_REDUNDANT_PROBES    false
#define BARTHE_OPT              false

// Exhaustive evaluation (concrev.cpp)
// Max number of mask bits enumerated (2^EXEV_MAX_MASKS evaluations per distribution)
#define EXEV_MAX_MASKS          32
// Dense histogram used if outWidth <= numMasks + EXEV_DENSE_MARGIN, sorted outputs otherwise
#define EXEV_DENSE_MARGIN       2

#endif

