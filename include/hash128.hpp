/*
Copyright (C) 2026, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/

#ifndef _hash128_hpp_
#define _hash128_hpp_

#include <cstdint>
#include <cstddef>
#include <string>


namespace vmsi {

// Streaming version of MurmurHash3_x64_128 (Austin Appleby, public domain) with seed 0.
// Gives the same result as the reference function on a little-endian machine,
// whatever the way the data is split between the calls to update().
// Not cryptographic: only used for hash-consing of non-adversarial expressions.
class Hash128 {

  public:
    Hash128();
    void update(const uint8_t * data, size_t length);
    void update(const std::string & data);
    void digest(uint64_t * hash); // hash must have 2 words

  private:
    uint64_t h1;
    uint64_t h2;
    uint64_t totalLen;
    uint8_t buf[16];
    size_t bufLen;

    void processBlock(const uint8_t * block);
};

} // namespace vmsi

#endif
