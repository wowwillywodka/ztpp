#include "rom_identity.hpp"
#include "seregaz.hpp"
#include <cstring>

namespace {
// SHA-256 over the complete file, including the header. The Genesis checksum
// and serial are usually unchanged by map editors.
uint32_t rotate(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

void compress(uint32_t* state, const uint8_t* block) {
    static constexpr uint32_t k[] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t w[64];
    for (int i = 0; i < 16; ++i, block += 4)
        w[i] = uint32_t(block[0]) << 24 | uint32_t(block[1]) << 16 | uint32_t(block[2]) << 8 | block[3];
    for (int i = 16; i < 64; ++i) {
        const uint32_t x = w[i-15], y = w[i-2];
        w[i] = w[i-16] + (rotate(x,7) ^ rotate(x,18) ^ (x >> 3)) +
               w[i-7] + (rotate(y,17) ^ rotate(y,19) ^ (y >> 10));
    }
    auto a = state[0], b = state[1], c = state[2], d = state[3];
    auto e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
        const auto t1 = h + (rotate(e,6) ^ rotate(e,11) ^ rotate(e,25)) +
                        ((e & f) ^ (~e & g)) + k[i] + w[i];
        const auto t2 = (rotate(a,2) ^ rotate(a,13) ^ rotate(a,22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

std::string sha256(const uint8_t* bytes, size_t size) {
    uint32_t state[] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const auto full = size / 64 * 64;
    for (size_t i = 0; i < full; i += 64) compress(state, bytes + i);
    uint8_t tail[128]{};
    const size_t remainder = size - full;
    const int length = remainder < 56 ? 64 : 128;
    std::memcpy(tail, bytes + full, remainder);
    tail[remainder] = 0x80;
    const uint64_t bits = uint64_t(size) * 8;
    for (int i = 0; i < 8; ++i) tail[length-1-i] = uint8_t(bits >> (8*i));
    for (int i = 0; i < length; i += 64) compress(state, tail + i);
    std::string hex;
    hex.reserve(64);
    for (auto v : state)
        for (int shift = 28; shift >= 0; shift -= 4)
            hex += "0123456789abcdef"[(v >> shift) & 15];
    return hex;
}
} // namespace

RomIdentity identifyRom(const Rom& rom) {
    RomIdentity id;
    id.build = detectBuildFromHeader(rom.data.data(), rom.size(), rom.size());
    if (!usesZtGameplay(id.build)) return id;
    id.digest = sha256(rom.data.data(), rom.size());
    if ((id.build == Build::ZT && id.digest == "02e98d4dbf68c2279bf1471bfc7df4d6b8dc864435582beea92d2915febd0eeb") ||
        (id.build == Build::ZT_German &&
         (id.digest == "183bd7ac1780c9148d813714379c7e596833e2c182d3e578a6bb3dc8be532128" ||
          id.digest == "8d183612ed033bad2081736ecc2b55b792a29bfd74eeea059914ea4ff5b8cedf")) ||
        (id.build == Build::ZTU && id.digest == "605b57918ef6e7bbdbcc3ab9ca7e9b6c9b49e1aca21ee53d960c92f6037fbc76")) {
        id.kind = RomKind::Original;
    } else if (id.build == Build::ZT && hasZtLevelLayout(rom)) {
        // Only complete, known translations may bypass the first-use warning.
        // A map edit preserves the font bank but changes the profile and consent.
        if (id.digest == "91d743bff0d8b30aea5055e758a00912e0a0b2fb554207017b963fad0e252f99")
            id.translation = ZtTranslation::SeregaZ;
        else if (id.digest == "c5c4c5eccc2bb5c9e2e272b0814d4449ee3b55eb4b8e8e479114d07eec5686c5")
            id.translation = ZtTranslation::Pirate;
        else if (id.digest == "80c4243a26ebfd5707fc26ffce299fc5c94f2f0a5cee143d0399f04307052c05")
            id.translation = ZtTranslation::NewGame;
        else if (id.digest == "9d593c8d9ad0cd76ce92b90f23709bb205d455284ed833fb4ccb42c6fbfe4845")
            id.translation = ZtTranslation::SergeyKPirate;
        if (id.translated()) {
            id.kind = RomKind::Translation;
        } else {
            const auto font = sha256(rom.data.data() + 0x125116, 4800);
            const bool dubbedFont = font == "1449401f0703dd8f0362d2a3e6ea3c67dfe004eb1435dea1d31cd06ab342e61c";
            if (rom.size() == seregaz::size) {
                if (!dubbedFont) return id;
                id.translation = ZtTranslation::SeregaZ;
            } else if (rom.u32(0xc5b3a) == seregaz::samples || dubbedFont) {
                return id; // Truncated image still points outside the cartridge.
            } else if (font == "08ad8a6fba9336aa7e612157e7eadb627cc5c8434819f7aaceaf533bac131d8d")
                id.translation = ZtTranslation::Pirate;
            else if (font == "07c7fd44afb54c23b36acf8f325322c4db6872fe7601169acf7fe9eb1e9d7692")
                id.translation = ZtTranslation::NewGame; // shared SergeyK font
            id.kind = RomKind::LevelHack;
        }
    }
    return id;
}
