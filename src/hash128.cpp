/*
Copyright (C) 2026, Sorbonne Universite, LIP6
This file is part of the VerifMSI++ project, under the GPL v3.0 license
See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
SPDX-License-Identifier: GPL-3.0-only
Author(s): Quentin L. Meunier
*/

#include <algorithm>
#include <cstring>

#include "hash128.hpp"


namespace vmsi {

static const uint64_t c1 = 0x87c37b91114253d5ULL;
static const uint64_t c2 = 0x4cf5ad432745937fULL;


static inline uint64_t rotl64(uint64_t x, int32_t r) {
    return (x << r) | (x >> (64 - r));
}


static inline uint64_t fmix64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}


Hash128::Hash128(): h1(0), h2(0), totalLen(0), bufLen(0) {
}


void Hash128::processBlock(const uint8_t * block) {
    uint64_t k1;
    uint64_t k2;
    std::memcpy(&k1, block, 8);
    std::memcpy(&k2, block + 8, 8);

    k1 *= c1;
    k1 = rotl64(k1, 31);
    k1 *= c2;
    h1 ^= k1;
    h1 = rotl64(h1, 27);
    h1 += h2;
    h1 = h1 * 5 + 0x52dce729;

    k2 *= c2;
    k2 = rotl64(k2, 33);
    k2 *= c1;
    h2 ^= k2;
    h2 = rotl64(h2, 31);
    h2 += h1;
    h2 = h2 * 5 + 0x38495ab5;
}


void Hash128::update(const uint8_t * data, size_t length) {
    totalLen += length;
    if (bufLen > 0) {
        size_t n = std::min(length, 16 - bufLen);
        std::memcpy(buf + bufLen, data, n);
        bufLen += n;
        data += n;
        length -= n;
        if (bufLen < 16) {
            return;
        }
        processBlock(buf);
        bufLen = 0;
    }
    while (length >= 16) {
        processBlock(data);
        data += 16;
        length -= 16;
    }
    if (length > 0) {
        std::memcpy(buf, data, length);
        bufLen = length;
    }
}


void Hash128::update(const std::string & data) {
    update(reinterpret_cast<const uint8_t *>(data.data()), data.size());
}


void Hash128::digest(uint64_t * hash) {
    // Tail (bufLen < 16 bytes), zero-padded
    if (bufLen > 0) {
        uint8_t tail[16] = {0};
        std::memcpy(tail, buf, bufLen);
        uint64_t k1;
        uint64_t k2;
        std::memcpy(&k1, tail, 8);
        std::memcpy(&k2, tail + 8, 8);
        if (bufLen > 8) {
            k2 *= c2;
            k2 = rotl64(k2, 33);
            k2 *= c1;
            h2 ^= k2;
        }
        k1 *= c1;
        k1 = rotl64(k1, 31);
        k1 *= c2;
        h1 ^= k1;
    }

    h1 ^= totalLen;
    h2 ^= totalLen;
    h1 += h2;
    h2 += h1;
    h1 = fmix64(h1);
    h2 = fmix64(h2);
    h1 += h2;
    h2 += h1;

    hash[0] = h1;
    hash[1] = h2;
}

} // namespace vmsi
