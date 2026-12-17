// Rev A GEMS host. Addresses in this file are Z80 RAM unless marked as ROM.
#include "gems_original.hpp"
#include "sound.hpp"
#include "seregaz.hpp"
#include <algorithm>
#include <array>
#include <initializer_list>
extern "C" {
#include "z80/z80.h"
}

namespace snd::original {
namespace {
constexpr int driver = 0x58f78, patchesBase = 0x5a804, sequenceEnd = 0x5e51c;
constexpr int mainLoop = 0x08f7, producer = 0x36, consumer = 0x37;
constexpr unsigned frameCycles = 3420 * 262 / 15;
std::vector<uint8_t> banks, sampleBank;
int sampleBase = 0, bankShift = 0;

struct Machine {
    z80 cpu{};
    uint8_t ram[8192]{};
    unsigned bank = 0;
    int clockDebt = 0, irq = frameCycles;
    int lastNote[2]{}, slot = 0;
    int noiseVolume = 15, noiseControl = 0, noiseClock = 0;
    uint16_t shift = 0x8000;
    // Buffer bursts from a single game tick without overwriting unread Z80 commands.
    std::array<uint8_t, 4096> pending{};
    unsigned head = 0, tail = 0;
    bool started = false;

    void push(std::initializer_list<int> bytes) {
        if (tail - head + bytes.size() > pending.size()) return;
        for (int b : bytes) pending[tail++ % pending.size()] = uint8_t(b);
    }
    void publish() {
        auto& w = ram[producer];
        while (head != tail && ((w + 1) & 63) != ram[consumer]) {
            ram[0x1b40 + (w & 63)] = pending[head++ % pending.size()];
            w = (w + 1) & 63;
        }
    }
} board;

uint8_t read(void*, uint16_t addr) {
    if (addr < 0x4000) return board.ram[addr & 8191];
    if (addr >= 0x8000) {
        const unsigned address = (board.bank << 15) | (addr & 32767);
        const size_t pos = address - (driver - bankShift);
        if (pos < banks.size()) return banks[pos];
        const size_t sample = address - sampleBase;
        return sample < sampleBank.size() ? sampleBank[sample] : 0xff;
    }
    if (addr <= 0x4003) return OPN2_Read(&chip(), addr & 3);
    return 0;
}

void write(void*, uint16_t addr, uint8_t value) {
    if (addr < 0x4000) board.ram[addr & 8191] = value;
    else if (addr <= 0x4003) OPN2_Write(&chip(), addr & 3, value);
    else if ((addr & 0xff00) == 0x6000)
        board.bank = (board.bank >> 1) | ((value & 1u) << 8);
    else if (addr == 0x7f11) {
        // Both PSG patches in Rev A are noise. The driver writes their envelope.
        if ((value & 0xf0) == 0xf0) board.noiseVolume = value & 15;
        if ((value & 0xf0) == 0xe0) {
            board.noiseControl = value & 7;
            board.shift = 0x8000;
            board.noiseClock = 0;
        }
    }
}

int noise() {
    int period = 512 << std::min(board.noiseControl & 3, 2);
    board.noiseClock += 24 * 42;
    if (board.noiseClock >= period * 15) {
        board.noiseClock -= period * 15;
        unsigned bit = board.shift & 1;
        if (board.noiseControl & 4) bit ^= (board.shift >> 3) & 1;
        board.shift = (board.shift >> 1) | (bit << 15);
    }
    return int(noisePeak() * psgAmp(board.noiseVolume)) * ((board.shift & 1) ? 1 : -1);
}
} // namespace

bool load(const Rom& rom, int samplesBase) {
    banks.clear();
    sampleBank.clear();
    bankShift = samplesBase == sequenceEnd - ztGermanDataShift ? ztGermanDataShift : 0;
    if (samplesBase != sequenceEnd - bankShift && samplesBase != seregaz::samples) return false;
    const size_t bankEnd = samplesBase == seregaz::samples ? seregaz::size : 0xc5b38 - bankShift;
    if (rom.size() < bankEnd) return false;
    // Only execute the known Rev A driver. Other builds have different RAM maps.
    uint32_t crc = 0xffffffffu;
    for (int p = driver; p < patchesBase; ++p) {
        crc ^= rom.u8(p - bankShift);
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    if (~crc != 0x5c7ef44fu) return false;
    banks.assign(rom.data.begin() + driver - bankShift, rom.data.begin() + sequenceEnd - bankShift);
    sampleBase = samplesBase;
    sampleBank.assign(rom.data.begin() + sampleBase, rom.data.begin() + bankEnd);
    return true;
}

void reset() {
    board = Machine{};
    std::copy_n(banks.data(), patchesBase - driver, board.ram);
    z80_init(&board.cpu);
    board.cpu.read_byte = read;
    board.cpu.write_byte = write;
    board.cpu.port_in = [](z80*, uint8_t) -> uint8_t { return 0xff; };
    board.cpu.port_out = [](z80*, uint8_t, uint8_t) {};
    // InitializeGemsBanks and ConfigureGemsVoices ($0C60C2).
    board.push({0xff, 11});
    for (int base : {patchesBase - bankShift, 0x5b0c0 - bankShift, 0x5b0cc - bankShift, sampleBase})
        board.push({base, base >> 8, base >> 16});
    board.push({0xff,0x1a,15,4, 0xff,0x1c,15, 0xff,2,15,0x12, 0xff,0x1c,14, 0xff,0x1c,13});
}

void sequence(int song, int tempo) { board.push({0xff,5,tempo, 0xff,16,song}); }
void stop(int song) { board.push({0xff,18,song}); }
void pause(bool paused) { board.push({0xff,paused ? 12 : 13}); }
void instrument(int patch, int note) {
    int slot = board.slot, ch = 13 + slot;
    board.push({0xff,1,ch,board.lastNote[slot], 0xff,2,ch,patch, 0xff,0,ch,note});
    board.lastNote[slot] = note;
    board.slot ^= 1;
}
void pcm(int note, int rate) {
    board.push({0xff,0x1a,15,rate, 0xff,0,15,note});
}
void stopEffects() {
    // A non-matching sequence ID invokes SilenceInactiveChannelVoices
    // for the reserved channels, including one-shot DACs that ignore note-off.
    stop(0xfe);
}

void render(int& left, int& right) {
    auto& cpu = board.cpu;
    if (board.started && board.head != board.tail) board.publish();
    left = right = 0;
    // One Nuked-OPN2 clock = 42 master cycles, one Z80 T-state = 15.
    for (int i = 0; i < 24; ++i) {
        board.clockDebt -= 42;
        while (board.clockDebt <= 0) {
            if (!board.started && cpu.pc == mainLoop) {
                board.started = true;
                board.publish();
            }
            unsigned long before = cpu.cyc;
            z80_step(&cpu);
            int elapsed = int(cpu.cyc - before);
            board.clockDebt += elapsed * 15;
            board.irq -= elapsed;
            if (board.irq <= 0) {
                z80_gen_int(&cpu, 0xff);
                board.irq += frameCycles;
            } else if (board.irq < int(frameCycles) - 228) cpu.int_pending = false;
        }
        Bit16s b[2];
        OPN2_Clock(&chip(), b);
        left += b[0];
        right += b[1];
    }
    int psg = noise();
    left += psg;
    right += psg;
}

uint8_t channel(int index) {
    static constexpr int order[] = {0,1,5,2,3,4};
    const uint8_t* v = board.ram + 0x1795 + 7 * order[index];
    if (!board.started) return 0;
    if (index == 5 && chip().dacen) return 3;
    return (v[0] & 0x80) ? 0 : (v[3] < 13 ? 1 : 2);
}
} // namespace snd::original
