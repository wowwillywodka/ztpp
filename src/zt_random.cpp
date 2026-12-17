#include "zt_random.hpp"

// Rev A $A5C. A single stream advances on simulation events, never on redraws.
static uint32_t state;

void seedZtRandom(uint32_t seed) {
    state = seed;
}

uint32_t ztRandomNext() {
    state = state * 0xbb40e673u + 1;
    return state;
}
