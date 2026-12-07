#include "verif_msi_pp.hpp"
#include "hash128.hpp"


// Hashes data, split in two calls to update() at position cut
static bool checkHash(const std::string & data, size_t cut, uint64_t exp0, uint64_t exp1) {
    Hash128 hasher;
    hasher.update(reinterpret_cast<const uint8_t *>(data.data()), cut);
    hasher.update(reinterpret_cast<const uint8_t *>(data.data()) + cut, data.size() - cut);
    uint64_t h[2];
    hasher.digest(h);
    return h[0] == exp0 && h[1] == exp1;
}


int main() {
    // Reference values of MurmurHash3_x64_128 with seed 0
    const std::string fox = "The quick brown fox jumps over the lazy dog";
    bool ok = checkHash("", 0, 0x0ULL, 0x0ULL);
    ok = ok && checkHash("a", 1, 0x85555565f6597889ULL, 0xe6b53a48510e895aULL);
    ok = ok && checkHash("verif_msi_pp", 5, 0xe81af46f37256649ULL, 0xe1a0ef7c8715774cULL);
    ok = ok && checkHash("0123456789abcdef", 16, 0x4be06d94cf4ad1a7ULL, 0x87c35b5c63a708daULL);
    for (size_t cut = 0; cut <= fox.size(); cut += 1) {
        ok = ok && checkHash(fox, cut, 0xe34bbc7bbc071b6cULL, 0x7a433ca9c49a9347ULL);
    }

    // Hash-consing: the same expression gives the same node, regardless of
    // the order of the children of commutative operators
    Node & a = symbol("a", 'P', 8);
    Node & b = symbol("b", 'P', 8);
    Node & c = symbol("c", 'P', 8);
    ok = ok && &((a ^ b) & c) == &(c & (b ^ a));
    ok = ok && &(a ^ b) != &(a ^ c);
    ok = ok && &(a ^ b) != &(a & b);
    ok = ok && &Const(3, 8) == &Const(3, 8);
    ok = ok && &Const(3, 8) != &Const(3, 9);

    if (ok) {
        std::cout << "OK" << std::endl;
    }
    else {
        std::cout << "KO" << std::endl;
    }

    return 0;
}
