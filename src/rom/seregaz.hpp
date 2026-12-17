#pragma once
#include <cstddef>

struct Rom;

// SeregaZ 30.07.2022 keeps the Rev A driver, music and old English DAC
// data in place. The patched 68k code points to a second set of banks.
namespace seregaz {
constexpr std::size_t size = 0x2b0559;
constexpr std::size_t status = 0x1fe000, floors = 0x1fe06c, items = 0x1fe0ec;
constexpr std::size_t sfx = 0x1fe128, messages = 0x1fe312, samples = 0x1fedc0;
constexpr int eventCount = 0xa3, sampleCount = 94;
bool hasLayout(const Rom& rom);
}
