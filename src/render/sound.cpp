// ztpp — src/render/sound.cpp: реализация звукового движка (YM2612/GEMS + SDL-воспроизведение).
// Тела «действий» вынесены из sound.hpp (состояние/синглтоны/структуры/SFX-карты — там, inline).
#include "sound.hpp"

#include "gems_original.hpp"
#include "seregaz.hpp"
#include "pcm_music.hpp"
#include <algorithm>

namespace snd {
namespace {
bool dual = false, hasDriver = false;
// In Rev A the input and held-view handlers both issue $1E on the first
// update. BlastEm laser-held / pulse-held: ~9 ms apart, then about five
// NTSC fields per update. Keep this timing on the audio clock only.
constexpr int firstRepeat = int(NATIVE_RATE * 0.009 + 0.5);
constexpr int repeatPeriod = int(5.0 * 3420 * 262 / (7 * 144) + 0.5);
struct EnergySound {
    int sample = -1, rate = 0;
    int wait = 0, pending = 0;
} energy;
// Only the main thread replaces this pointer, under the audio device lock.
std::unique_ptr<pcm::Track> track;
int requestedEvent = -1;
int fallbackEvent = -1;
bool transportPaused = false;
int chipCount() { return dual ? 2 : 1; }
int voiceCount() { return chipCount() * 6; }
struct Allocation {
    int priority = 0, lastOwner = -1;
    long released = 0;
};
Allocation slots[FM_VOICES];
int alt = 0;
// In dual mode never advance just one oscillator while programming a patch.
// One address/data pair per native frame, with priority for changed DAC bytes.
struct RegisterBus {
    struct Write { uint8_t port, addr, data; };
    std::array<Write, 4096> fifo{};
    unsigned head = 0, tail = 0;
    int pcm = -1;
    void submit(int port, int addr, int data) {
        if (tail - head < fifo.size())
            fifo[tail++ % fifo.size()] = {uint8_t(port*2), uint8_t(addr), uint8_t(data)};
    }
    void render(ym3438_t& ym, bool active, int sample, long& l, long& r) {
        Write next{};
        bool write = true;
        if (active && ym.dacen && pcm != sample) {
            next = {0, 0x2a, uint8_t(sample)};
            pcm = sample;
        } else if (head != tail) {
            next = fifo[head++ % fifo.size()];
            if (!next.port && next.addr == 0x2b) pcm = -1;
        } else write = false;
        if (write) OPN2_Write(&ym, next.port, next.addr);
        for (int k = 0; k < 24; ++k) {
            if (write && k == 8) OPN2_Write(&ym, next.port + 1, next.data);
            Bit16s b[2];
            OPN2_Clock(&ym, b);
            l += b[0];
            r += b[1];
        }
    }
};
RegisterBus buses[2];
// NTSC Mega Drive master clocks. The audio thread owns the cursor and
// remainder. Main-thread changes are made with the SDL device locked.
constexpr int clocksPerField = 3420 * 262;
constexpr int clocksPerSample = 7 * 144;
struct Speech {
    const VoiceWord* word = nullptr;
    VoiceScene scene = VoiceScene::Direct;
    int remaining = 0;
    int elapsedFields = 0;
} speech;
std::atomic<int> voiceId{0};
void clearSpeechLocked() {
    speech = {};
    voiceId = 0;
}
struct MixerState {
    double phase = 0;
    int gateClock = 0;
    int l0 = 0, r0 = 0, l1 = 0, r1 = 0;
} mixer;
}
ym3438_t& chip(int index) { static ym3438_t chips[2]{}; return chips[index]; }
bool usingRomDriver() { return hasDriver && !dual; }

// FM indices are global. YM register addresses and key codes are local to a chip.
static void wr(int voice, int port, int addr, int data) {
    if (dual) {
        buses[voice / 6].submit(port, addr, data);
        return;
    }
    auto* ym = &chip(voice / 6);
    Bit16s b[2];
    OPN2_Write(ym, port ? 2 : 0, addr);
    for (int i = 0; i < 24; ++i) OPN2_Clock(ym, b);
    OPN2_Write(ym, port ? 3 : 1, data);
    for (int i = 0; i < 24; ++i) OPN2_Clock(ym, b);
}

FmPatch decodeFmPatch(const uint8_t* p) {
    FmPatch fp;
    if (p[0] != 0) return fp;                          // type!=0 → не FM (DAC/PSG/NOISE)
    uint8_t b1 = p[1], b3 = p[3], b4 = p[4];
    fp.lfo = (uint8_t)((((b1 >> 3) & 1) << 3) | (b1 & 7));            // reg22 = LFO_on<<3 | LFO_val
    fp.B0  = (uint8_t)((((b3 >> 3) & 7) << 3) | (b3 & 7));            // FB<<3 | ALG
    fp.B4  = (uint8_t)(((b4 >> 7) << 7) | (((b4 >> 6) & 1) << 6) | (((b4 >> 4) & 3) << 4) | (b4 & 7));
    fp.alg = (uint8_t)(b3 & 7); fp.fb = (uint8_t)((b3 >> 3) & 7);
    for (int i = 0; i < 4; ++i) {
        int slot = ((i << 1) | (i >> 1)) & 3;
        const uint8_t* o = p + 5 + slot * 6;
        uint8_t d0 = o[0], d1 = o[1], d2 = o[2], d3 = o[3], d4 = o[4], d5 = o[5];
        fp.op[i][0] = (uint8_t)((((d0 >> 4) & 7) << 4) | (d0 & 0xF));  // 0x30 DT<<4|MUL
        fp.op[i][1] = (uint8_t)(d1 & 0x7F);                            // 0x40 TL
        fp.op[i][2] = (uint8_t)(((d2 >> 6) << 6) | (d2 & 0x1F));       // 0x50 RS<<6|AR
        fp.op[i][3] = (uint8_t)(((d3 >> 7) << 7) | (d3 & 0x1F));       // 0x60 AM<<7|DR
        fp.op[i][4] = (uint8_t)(d4 & 0x1F);                            // 0x70 D2R
        fp.op[i][5] = (uint8_t)(((d5 >> 4) << 4) | (d5 & 0xF));        // 0x80 SL<<4|RR
        fp.op[i][6] = 0;                                               // 0x90 SSG-EG
    }
    fp.key = (uint8_t)(p[37] & 0xF);
    fp.ok = true;
    return fp;
}

// MIDI-нота → (block,fnum) YM2612 (порт opn2_chip.note_to_fnum_block).
// ⭐GEMS note→fnum ТОЧНО (Z80 $10aa + fnum_table $116a): block=note/12, fnum=T[note%12]. Нота 0..0x5F.
void gemsNoteToFnum(int note, int& block, int& fnum) {
    static const int T[12] = {0x284,0x2AA,0x2D3,0x2FE,0x32B,0x35B,0x38E,0x3C5,0x3FE,0x43B,0x47B,0x4BF};
    if (note < 0) note = 0; if (note > 0x5F) note = 0x5F;
    block = note / 12; if (block > 7) block = 7;
    fnum = T[note % 12];
}
void noteToFnum(double note, int& block, int& fnum) {
    double freq = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    block = 4;
    while (block < 7) { double f = freq * 144.0 * std::pow(2.0, 21 - block) / YM_CLOCK; if (f < 0x800) break; ++block; }
    while (block > 0) { double f = freq * 144.0 * std::pow(2.0, 21 - block) / YM_CLOCK; if (f >= 0x400) break; --block; }
    double f = freq * 144.0 * std::pow(2.0, 21 - block) / YM_CLOCK;
    fnum = (int)std::lround(f); if (fnum < 0) fnum = 0; if (fnum > 0x7FF) fnum = 0x7FF;
}

void loadPatch(int ch, const FmPatch& fp) {
    int part, cofs, keych; chAddr(ch, part, cofs, keych);
    if (fp.lfo & 8) wr(ch, 0, 0x22, fp.lfo);
    wr(ch, part, 0xB0 + cofs, fp.B0);
    wr(ch, part, 0xB4 + cofs, fp.B4);
    for (int op = 0; op < 4; ++op) { int base = opOffset()[op] + cofs;
        for (int r = 0; r < 7; ++r) wr(ch, part, opRegList()[r] + base, fp.op[op][r]); }

}

// ── GEMS-СЕКВЕНСЕР (МУЗЫКА): порт mdgfx/gems_player.py (реалтайм, в аудио-потоке) ──
void gemsLoadPatchVoice(int v, int patchIdx) {
    if (patchIdx < 0 || patchIdx >= (int)patches().size() || !patches()[patchIdx].ok) return;
    loadPatch(v, patches()[patchIdx]);
}
void gemsKeyOffVoice(int v) {
    int part, cofs, keych; chAddr(v, part, cofs, keych); (void)part; (void)cofs;
    wr(v, 0, 0x28, keych);
}
// ⭐ЖЁСТКОЕ ГЛУШЕНИЕ голоса (только СТОП/ПАУЗА): GEMS-патчи с Release Rate=0 НЕ глохнут по key-off —
// оператор висит на sustain вечно («залипшие ноты», юзер: музыка эп3 при паузе/победе над боссом,
// ноты висели на финальной заставке). SL=15/RR=15 всем операторам (0x80+op: D7-4=SL, D3-0=RR) →
// мгновенное затухание, затем key-off. Патч порчен → вызывающий сбрасывает кэш m.voice[].patch.
void gemsHardKillVoice(int v) {
    int part, cofs, keych; chAddr(v, part, cofs, keych);
    for (int op = 0; op < 4; ++op) wr(v, part, 0x80 + opOffset()[op] + cofs, 0xFF);
    wr(v, 0, 0x28, keych);
}
void noiseOnRaw(int patchIdx);   // fwd (тело ниже, у playNoise) — нойз-перкуссия музыки из аудио-потока
static void dacStartRaw(int sample, bool speech = false, int rate = 4, bool retrigger = false);

static void repeatEnergySound() {
    dacStartRaw(energy.sample, false, energy.rate, true);
    energy.wait = repeatPeriod;
}
// PSG ТОН (музыка): note-on — алло 3 голосов (свободный/чужой в release/кража), ADSR из psgInsts()[patch].
void psgMusNoteOn(int chIdx, int note, int patch, int chanVol) {
    PsgTone* T = psgTones();
    int v = -1;
    for (int i = 0; i < 3; ++i) if (T[i].owner == chIdx) { v = i; break; }               // свой голос
    if (v < 0) for (int i = 0; i < 3; ++i) if (!T[i].active) { v = i; break; }           // свободный
    if (v < 0) for (int i = 0; i < 3; ++i) if (T[i].phase >= 4 || T[i].phase == 0) { v = i; break; }   // в release
    if (v < 0) v = 0;                                                                     // кража
    PsgTone& t = T[v];
    t = PsgTone{}; t.active = true; t.owner = chIdx; t.phase = 1; t.att = 255;
    if (patch >= 0 && patch < (int)psgInsts().size()) {
        const PsgInst& pi = psgInsts()[patch];
        t.atk = pi.b[2] ? pi.b[2] : 255;
        t.sus = pi.b[3] << 4; t.tgt = pi.b[4] << 4;         // патч хранит 4-бит уровни → 8-бит внутр. (как noise)
        t.dec = pi.b[5] ? pi.b[5] : 1;   t.rel = pi.b[6] ? pi.b[6] : 8;
    }
    t.volAtt = (chanVol < 0 ? 0 : chanVol > 0x7F ? 0x7F : chanVol) >> 3;                  // аттенюация канала → атт4-сдвиг
    double freq = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    if (freq < 30) freq = 30;
    t.halfPeriod = NATIVE_RATE / (2.0 * freq);
}
void psgMusRelease(int v) { if (v >= 0 && v < 3 && psgTones()[v].active) { psgTones()[v].phase = 4; psgTones()[v].owner = -1; } }
// Освободить FM-голос музыки: key-off + владелец запоминается для own-reuse (ROM: запись хранит +3).
void gemsFreeVoice(GemsMusic& m, int v, bool keyoff) {
    if (m.voice[v].owner < 0) return;
    if (keyoff) gemsKeyOffVoice(v);
    slots[v].lastOwner = m.voice[v].owner;
    m.voice[v].owner = -1; slots[v].priority = 0; slots[v].released = nativeClock();
}
void gemsNoteOffCh(GemsMusic& m, GemsChan& c) {           // PSG-тон (FM гасится ПО ГОЛОСАМ в gemsTick)
    (void)m;
    if (c.psgV >= 0) { psgMusRelease(c.psgV); c.psgV = -1; c.note = -1; }
}
// The single-chip fallback for other ROM layouts retains GEMS scan order.
static constexpr int MUS_PRIO = 1, SFX_PRIO = 1;
static constexpr int order[] = {0, 1, 3, 4, 5, 2};

static void evict(int v) {
    if (music().voice[v].owner >= 0) gemsFreeVoice(music(), v, true);
    if (fmv()[v].active) gemsKeyOffVoice(v);
    fmv()[v] = {};
    music().voice[v] = {};
    slots[v] = {0, -1, nativeClock()};
}

int gemsAllocFm(int reqPrio, int ownerId) {
    const bool effect = ownerId >= GEMS_MAX_CH;
    int best = -1, victim = -1, bestRank = 99, victimRank = 99;
    long oldest = 0;
    for (int i = 0; i < voiceCount(); ++i) {
        const int bank = i / 6, v = bank * 6 + order[i % 6];
        if (v % 6 == 5 && dacv()[bank].active) continue;
        const bool sfx = fmv()[v].active;
        if (!sfx && music().voice[v].owner < 0) {
            // Reserve both DAC-capable channels until all ten other voices are occupied.
            int rank = dual ? (v % 6 == 5 ? 4 : 0) + (bank != int(effect) ? 2 : 0) : 0;
            if (slots[v].lastOwner != ownerId) ++rank;
            if (best < 0 || rank < bestRank || (rank == bestRank && slots[v].released < slots[best].released)) {
                best = v;
                bestRank = rank;
            }
        } else {
            // At saturation effects can displace an old effect, never a music note.
            if (dual && effect && !sfx) continue;
            if (!dual && reqPrio < slots[v].priority) continue;
            int rank = dual ? (sfx ? 0 : 1) : slots[v].priority;
            long age = sfx ? fmv()[v].started : music().voice[v].last;
            if (rank < victimRank || (dual && rank == victimRank && age < oldest)) {
                victimRank = rank;
                oldest = age;
                victim = v;
            }
        }
    }
    if (best >= 0) return best;
    if (victim >= 0) evict(victim);
    return victim;
}

void gemsNoteOn(GemsMusic& m, int chIdx, int note) {
    GemsChan& c = m.ch[chIdx];
    int v = gemsAllocFm(MUS_PRIO, chIdx);
    if (v < 0) return;                                                  // отказ: нота музыки пропускается
    m.voice[v].owner = chIdx; m.voice[v].last = nativeClock(); slots[v].priority = MUS_PRIO; c.voice = v;
    int part, cofs, keych; chAddr(v, part, cofs, keych);
    const FmPatch* fp = (c.patch >= 0 && c.patch < (int)patches().size() && patches()[c.patch].ok) ? &patches()[c.patch] : nullptr;
    if (m.voice[v].patch != c.patch || (fp && (fp->lfo & 8))) { gemsLoadPatchVoice(v, c.patch); m.voice[v].patch = c.patch; m.voice[v].vol = -1; }
    if (fp && m.voice[v].vol != c.volume) {                            // ⭐громкость GEMS: c.volume = АТТЕНЮАЦИЯ (0=полная;
        uint8_t car = algCarriers()[fp->alg];                          //  данные 0x72/05 в треках = 0..40). Z80 15f3 мультипликатив:
        int att = c.volume; if (att < 0) att = 0; if (att > 0x7F) att = 0x7F;   //  loud_final = loud − (loud·2·att>>8); TL = 0x7F − loud_final
        for (int op = 0; op < 4; ++op) if (car & (1 << op)) {
            int loud = 0x7F - fp->op[op][1];
            int lf = loud - ((loud * 2 * att) >> 8); if (lf < 0) lf = 0;
            int tl = 0x7F - lf;
            if (tl > 0x7F) tl = 0x7F; if (tl < 0) tl = 0;
            wr(v, part, 0x40 + opOffset()[op] + cofs, tl);
        }
        m.voice[v].vol = c.volume;
    }
    int block, fnum; gemsNoteToFnum(note, block, fnum);                // ⭐ROM-таблица $116a (transpose не нужен)
    wr(v, part, 0xA4 + cofs, (block << 3) | (fnum >> 8));
    wr(v, part, 0xA0 + cofs, fnum & 0xFF);
    wr(v, 0, 0x28, (((fp ? fp->key : 0xF) & 0xF) << 4) | keych);
    c.note = note;
}
void gemsDelayAdd(GemsChan& c) { c.wait = c.delayv; c.wasdelay = c.wasduration = false; }
// Обработать события канала до паузы (порт _advance).
void gemsAdvance(GemsMusic& m, int chIdx) {
    GemsChan& c = m.ch[chIdx];
    const std::vector<uint8_t>& d = m.seq;
    int guard = 0;
    while (!c.done && c.wait == 0 && guard++ < 10000) {
        if (c.pos < 0 || c.pos >= (int)d.size()) { c.done = true; return; }
        uint8_t b = d[c.pos];
        if (b >= 0xC0) { c.delayv   = c.wasdelay    ? c.delayv * 0x40 + (b - 0xC0)   : (b - 0xC0);   c.wasdelay = true;  c.wasduration = false; ++c.pos; continue; }
        if (b >= 0x80) { c.duration = c.wasduration ? c.duration * 0x40 + (b - 0x80) : (b - 0x80);   c.wasduration = true; c.wasdelay = false;  ++c.pos; continue; }
        if (b < 0x60) {                                                 // НОТА
            ++c.pos;
            if (c.patchType == 0) {                                     // FM: длительность НА ГОЛОСЕ (ROM +4/+5) —
                gemsNoteOn(m, chIdx, b);                                //  перекрывающиеся ноты канала звенят на РАЗНЫХ голосах
                if (c.voice >= 0 && m.voice[c.voice].owner == chIdx)
                    m.voice[c.voice].off = m.tick + (c.duration > 0 ? c.duration : 1);
            } else if (c.patchType == 1) {                              // DAC-ударные: сэмпл = нота − 0x30 (ROM $132e swap)
                int s = (int)b - 0x30; if (s < 0) s += 0x60;
                dacStartRaw(s);
            } else if (c.patchType == 2) {                              // ⭐PSG ТОН (Z80 psg_note_on_common $124c)
                psgMusNoteOn(chIdx, (int)b + musicTranspose(), c.patch, c.volume);
                for (int i = 0; i < 3; ++i) if (psgTones()[i].owner == chIdx) { c.psgV = i; break; }
                c.noteOff = m.tick + (c.duration > 0 ? c.duration : 1);
                c.note = b;
            } else if (c.patchType == 3) {                              // PSG NOISE (перкуссия музыки)
                noiseOnRaw(c.patch);
            }
            gemsDelayAdd(c);
            continue;
        }
        if (b == 0x60) { c.done = true; return; }                       // eos
        if (b == 0x65) {                                                // loopend
            ++c.pos;
            if (c.loopDepth > 0) {
                int& rem = c.loopRem[c.loopDepth - 1];
                if (rem == 0x7F)      c.pos = c.loopRet[c.loopDepth - 1];          // бесконечный луп
                else if (rem > 1)   { --rem; c.pos = c.loopRet[c.loopDepth - 1]; }
                else                  --c.loopDepth;
            }
            c.wasdelay = c.wasduration = false;
            continue;
        }
        int ln = 1;
        switch (b) { case 0x61: case 0x62: case 0x64: case 0x66: case 0x67: case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6E: ln = 2; break;
                     case 0x6C: case 0x6F: case 0x70: case 0x72: ln = 3; break; case 0x71: ln = 5; break; default: ln = 1; }
        uint8_t arg = (ln >= 2 && c.pos + 1 < (int)d.size()) ? d[c.pos + 1] : 0;
        if (b == 0x61) {                                                // patch
            c.patch = arg;
            c.patchType = (arg < patchTypes().size()) ? patchTypes()[arg] : -1;
            c.pos += ln; gemsDelayAdd(c); continue;
        }
        if (b == 0x64) {                                                // loop N (0x7F=∞)
            c.pos += ln;
            if (c.loopDepth < 8) { c.loopRet[c.loopDepth] = c.pos; c.loopRem[c.loopDepth] = arg; ++c.loopDepth; }
            c.wasdelay = c.wasduration = false; continue;
        }
        if (b == 0x68) { m.tempo = arg + 40; c.pos += ln; gemsDelayAdd(c); continue; }   // tempo
        if (b == 0x6D) { c.pos += 1; gemsDelayAdd(c); continue; }   // ⭐Z80 070c: SET3 флага канала, темп НЕ меняет (был «tempo=150» — неверно)
        if (b == 0x6B) {                                                // play: DAC-сэмпл arg напрямую
            dacStartRaw((int)arg);
            c.pos += ln; gemsDelayAdd(c); continue;
        }
        if (b == 0x6F) {                                                // goto (word LE — офсет в банке)
            if (c.pos + 2 < (int)d.size()) c.pos = d[c.pos + 1] | (d[c.pos + 2] << 8); else c.done = true;
            c.wasdelay = c.wasduration = false; continue;
        }
        if (b == 0x72) {                                                // extra: sub5 = громкость канала
            if (c.pos + 2 < (int)d.size() && d[c.pos + 1] == 5) c.volume = d[c.pos + 2];
            c.pos += ln; gemsDelayAdd(c); continue;
        }
        c.pos += ln; gemsDelayAdd(c);                                    // прочее — скип
    }
}
// Один GEMS-тик музыки (вызывается из genNative по темпу).
void gemsTick(GemsMusic& m) {
    // GEMS services duration counters before advancing tracks ($08F7).
    // key-off ПО ГОЛОСАМ (ROM 0806/0828: длительность на записи голоса, канал может уже играть следующую ноту)
    for (int v = 0; v < voiceCount(); ++v) if (m.voice[v].owner >= 0 && m.tick >= m.voice[v].off) gemsFreeVoice(m, v, true);
    for (int i = 0; i < m.nch; ++i) { GemsChan& c = m.ch[i];
        if (c.noteOff >= 0 && m.tick >= c.noteOff) { gemsNoteOffCh(m, c); c.noteOff = -1; } }   // PSG
    for (int i = 0; i < m.nch; ++i) if (!m.ch[i].done) gemsAdvance(m, i);
    for (int i = 0; i < m.nch; ++i) if (m.ch[i].wait > 0) --m.ch[i].wait;
    ++m.tick;
}
// Стоп: снять все ноты музыки (вызывать под LockAudioDevice).
void musicStopLocked() {
    if (usingRomDriver()) {
        auto& m = music();
        if (m.active) original::stop(m.song);
        m.active = m.paused = false;
        m.song = -1;
        return;
    }
    for (int i = 0; i < 3; ++i) { psgTones()[i].active = false; psgTones()[i].owner = -1; }
    GemsMusic& m = music();
    for (int v = 0; v < voiceCount(); ++v) { gemsFreeVoice(m, v, false); slots[v].lastOwner = -1;
        if (!fmv()[v].active) gemsHardKillVoice(v);   // ⭐HARD-KILL: key-off не глушит патчи с RR=0 (залипание)
        m.voice[v].patch = -1; m.voice[v].vol = -1;   //   патч порчен (RR=15) → форс перезагрузки при след. ноте
    }
    for (int i = 0; i < m.nch; ++i) gemsNoteOffCh(m, m.ch[i]);
    m.active = false; m.paused = false; m.song = -1;
}

// The VBlank interrupt decrements the timer. Only the next HUD service
// ($1E2CC / $1EC94, BPL) can advance to another word. Model those visits
// on the audio clock, independent of the port's simulation and rendering.
// Reference intervals are from NTSC BlastEm runs. The real 68k loop can
// vary with scene load, so these reproduce representative visits.
static int nextVoiceService(VoiceScene scene, int expired) {
    auto roundUp = [](int n, int step) { return ((n + step - 1) / step) * step; };
    switch (scene) {
        case VoiceScene::Direct: return expired;
        case VoiceScene::Gameplay: return roundUp(expired, 5);
        case VoiceScene::LiftStart:
            // First two updates at 5 fields, then the moving cabin at 7.
            return expired <= 10 ? roundUp(expired, 5) : 10 + roundUp(expired - 10, 7);
        case VoiceScene::Transit: return roundUp(expired, 7);
        case VoiceScene::Subway: return roundUp(expired, 6);
        case VoiceScene::SubwayFirstDescent:
        case VoiceScene::SubwayFirstAscent: {
            // Alternating short/long service intervals on the first subway
            // stairs. Offsets from the first PlayQueuedSound, in VBlanks.
            static constexpr int down[] = {2,8,14,22,24,31,33,40,42,49,51,58,60,67,69,76,78,85,87,94};
            static constexpr int up[]   = {2,9,11,18,20,27,29,36,38,45,47,55,57,66,68,70,78,80,88,90};
            const auto& visits = scene == VoiceScene::SubwayFirstDescent ? down : up;
            for (int visit : visits) if (visit >= expired) return visit;
            return roundUp(expired, 6);
        }
    }
    return expired;
}

static void issueWordLocked() {
    const auto word = *speech.word;
    if (!word.id) {
        clearSpeechLocked();
        return;
    }
    voiceId = word.id;
    const int next = nextVoiceService(speech.scene, speech.elapsedFields + word.dur + 1);
    speech.remaining += (next - speech.elapsedFields) * clocksPerField;
    speech.elapsedFields = next;
    if (!soundOn() || (!dual && dacGateVbl() > 0) || word.id >= sfxTable().size()) return;
    const auto& d = sfxTable()[word.id];
    if (d.type == 3) dacStartRaw(dacSampleIdx(d), true, d.p2);
}

// ── ГЕНЕРАЦИЯ ОДНОГО НАТИВНОГО СЭМПЛА (аудио-поток) ──
void genNative(int& outL, int& outR) {
    long t = ++nativeClock();
    mixer.gateClock += clocksPerSample;
    if (mixer.gateClock >= clocksPerField) {
        mixer.gateClock -= clocksPerField;
        int gate = dacGateVbl().load();
        while (gate > 0 && !dacGateVbl().compare_exchange_weak(gate, gate - 1)) {}
    }
    if (speech.word) {
        if (speech.remaining <= 0) {
            ++speech.word;
            issueWordLocked();
        }
        if (speech.word) speech.remaining -= clocksPerSample;
    }
    if (energy.wait && --energy.wait == 0 && energy.pending) {
        --energy.pending;
        if (soundOn()) repeatEnergySound();
        else energy = {};
    }
    if (usingRomDriver()) {
        original::render(outL, outR);
        return;
    }
    auto& m = music();
    if (m.active && !m.paused && hasDriver) {
        // Match Rev A's NTSC IRQ and 8.8 tempo accumulator in Dual.
        m.acc += 144 * 7;
        if (m.acc >= 3420 * 262) {
            m.acc -= 3420 * 262;
            m.fraction += (m.tempo * 436) >> 8;
            while (m.fraction >= 256) {
                m.fraction -= 256;
                gemsTick(m);
            }
        }
    } else if (m.active && !m.paused && --m.acc <= 0.0) {
        gemsTick(m);
        m.acc += NATIVE_RATE * 2.5 / std::max(m.tempo, 1);
    }
    for (int i = 0; i < voiceCount(); ++i) {
        FmVoice& v = fmv()[i];
        if (!v.active) continue;
        if (v.keyOff && t >= v.keyOff) { gemsKeyOffVoice(i); v.keyOff = 0; }
        if (t >= v.freeAt) {
            v.active = false;
            slots[i].priority = 0;
            slots[i].released = t;
        }
    }
    long l = 0, r = 0;
    for (int i = 0; i < chipCount(); ++i) {
        auto& d = dacv()[i];
        int sample = 0x80;
        if (d.active && size_t(d.pos) >= d.s->pcm.size()) d.active = false;
        if (d.active) {
            sample = d.s->pcm[size_t(d.pos)];
            d.pos += d.step;
        }
        if (d.enabled != d.active) {
            wr(i * 6, 0, 0x2b, d.active ? 0x80 : 0);
            d.enabled = d.active;
            if (!d.enabled) slots[i * 6 + 5].released = t;
        }
        if (dual) {
            buses[i].render(chip(i), d.active, sample, l, r);
            continue;
        }
        auto* ym = &chip(i);
        Bit16s b[2];
        OPN2_Write(ym, 0, 0x2a);
        for (int k = 0; k < 24; ++k) {
            if (k == 12) OPN2_Write(ym, 1, sample);
            OPN2_Clock(ym, b);
            l += b[0];
            r += b[1];
        }
    }
    // ⭐PSG ТОНА МУЗЫКИ (SN76489 ch0-2 + GEMS ADSR psg_service): меандр, огибающая на noiseEnvHz (60 Гц)
    for (int tv = 0; tv < 3; ++tv) { PsgTone& t = psgTones()[tv];
        if (!t.active) continue;
        t.envAcc += 1.0;
        double envStep = NATIVE_RATE / (noiseEnvHz() > 1.0 ? noiseEnvHz() : 1.0);
        while (t.envAcc >= envStep) {
            t.envAcc -= envStep;
            switch (t.phase) {
                case 1: t.att -= t.atk; if (t.att <= t.tgt) { t.att = t.tgt; t.phase = 2; } break;      // ATTACK
                case 2: if (t.att < t.sus) { t.att += t.dec; if (t.att >= t.sus) { t.att = t.sus; t.phase = 3; } }
                        else if (t.att > t.sus) { t.att -= t.dec; if (t.att <= t.sus) { t.att = t.sus; t.phase = 3; } }
                        else t.phase = 3; break;                                                        // DECAY
                case 3: break;                                                                          // SUSTAIN
                case 4: t.att += t.rel; if (t.att >= 255) { t.att = 255; t.phase = 0; t.active = false; } break;  // RELEASE
                default: break;
            }
            if (t.att < 0) t.att = 0; if (t.att > 255) t.att = 255;
        }
        if (!t.active) continue;
        t.acc += 1.0;
        while (t.acc >= t.halfPeriod) { t.acc -= t.halfPeriod; t.cur = -t.cur; }
        int a4 = ((int)t.att >> 4) + t.volAtt; if (a4 > 15) a4 = 15;
        long amp = (long)(t.cur * noisePeak() * psgAmp(a4));
        l += amp; r += amp;
    }
    // PSG NOISE (SN76489 + GEMS ADSR): настоящий LFSR-шум, программная огибающая ведёт 4-бит аттенюацию
    { NoiseVoice& n = noiseV();
      if (n.active) {
          n.envAcc += 1.0;
          double envStep = NATIVE_RATE / (noiseEnvHz() > 1.0 ? noiseEnvHz() : 1.0);
          while (n.envAcc >= envStep) {
              n.envAcc -= envStep;
              switch (n.phase) {
                  case 1: n.att -= n.atk; if (n.att <= n.tgt) { n.att = n.tgt; n.phase = 2; } break;   // ATTACK
                  case 2: if (n.att < n.sus) { n.att += n.dec; if (n.att >= n.sus) { n.att = n.sus; n.phase = 3; } }
                          else if (n.att > n.sus) { n.att -= n.dec; if (n.att <= n.sus) { n.att = n.sus; n.phase = 3; } }
                          else n.phase = 3; break;                                                     // DECAY -> SUSTAIN
                  case 3: break;                                                                       // SUSTAIN (держит)
                  case 4: n.att += n.rel; if (n.att >= 255) { n.att = 255; n.phase = 0; } break;       // RELEASE -> idle
                  default: break;
              }
              if (n.att < 0) n.att = 0; if (n.att > 255) n.att = 255;
              if ((n.att >> 4) >= 15 && n.phase >= 2) n.active = false;   // перкуссия отзвучала → голос свободен
          }
          if (n.active) {
              n.shiftAcc += 1.0;
              while (n.shiftAcc >= n.shiftPeriod) { n.shiftAcc -= n.shiftPeriod;
                  int b0 = n.lfsr & 1, b3 = (n.lfsr >> 3) & 1;
                  uint16_t fb = (uint16_t)(n.white ? (b0 ^ b3) : b0);       // белый: бит0^бит3 (Sega) / период.: бит0
                  n.lfsr = (uint16_t)((n.lfsr >> 1) | (fb << 15));
                  n.cur = (n.lfsr & 1) ? 1 : -1;
              }
              long amp = (long)(n.cur * noisePeak() * psgAmp(n.att >> 4));
              l += amp; r += amp;
          }
          if (++n.life > (long)(NATIVE_RATE * 2)) n.active = false;         // предохранитель 2 с
      } }
    if (l > 32767) l = 32767; if (l < -32768) l = -32768;
    if (r > 32767) r = 32767; if (r < -32768) r = -32768;
    outL = (int)l; outR = (int)r;
}

// SDL callback: ресемпл NATIVE→devRate (линейный) + громкость/мьют.
void mix(void*, Uint8* stream, int len) {
    int16_t* out = (int16_t*)stream;
    int frames = len / (int)(2 * sizeof(int16_t));            // стерео S16
    const double master = soundOn() ? soundVolume().load() : 0.0;
    double vol = master * (dual ? 9.9 : 14.0);
    auto& phase = mixer.phase;
    auto& n0L = mixer.l0;
    auto& n0R = mixer.r0;
    auto& n1L = mixer.l1;
    auto& n1R = mixer.r1;
    const double ratio = NATIVE_RATE / (double)devRate();

    for (int f = 0; f < frames; ++f) {
        while (phase >= 1.0) { n0L = n1L; n0R = n1R; genNative(n1L, n1R); phase -= 1.0; }
        double fr = phase;
        int L = (int)((n0L * (1.0 - fr) + n1L * fr) * vol);
        int R = (int)((n0R * (1.0 - fr) + n1R * fr) * vol);
        int peak = std::max(std::abs(L), std::abs(R));
        if (dual && peak > 28000) {
            double gain = (28000.0 + 4767.0 * std::tanh((peak - 28000) / 4767.0)) / peak;
            L = int(L * gain);
            R = int(R * gain);
        }
        if (L > 32767) L = 32767; if (L < -32768) L = -32768;
        if (R > 32767) R = 32767; if (R < -32768) R = -32768;
        out[2 * f] = (int16_t)L; out[2 * f + 1] = (int16_t)R;
        phase += ratio;
    }
    if (track && !transportPaused) track->mix(out, frames, master * pcmMusicVolume().load());
}

// ⭐ПЕРФ-ДИАГНОСТИКА СТАТТЕРОВ: SDL_LockAudioDevice из главного потока ЖДЁТ конца аудио-коллбека
// (Nuked-OPN2 рендерит буфер несколько мс) — при коллизии главный поток встаёт. Меряем худшее ожидание
// за кадр; main забирает через takeAudioLockWaitMs() (перф-оверлей `perfstat`).
static double s_lockWaitMs = 0.0;
double takeAudioLockWaitMs() { double v = s_lockWaitMs; s_lockWaitMs = 0.0; return v; }
static void lockDev() {
    Uint64 t0 = SDL_GetPerformanceCounter();
    SDL_LockAudioDevice(dev());                       // сам лок — только здесь (⚠ не lockDev: была авто-замена → бесконечная рекурсия)
    double ms = (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
    if (ms > s_lockWaitMs) s_lockWaitMs = ms;
}

// ── ВОСПРОИЗВЕДЕНИЕ ──
// Two independent DACs. Speech always replaces its previous word, but an
// effect may only replace another effect. Prefer a free FM6 before evicting FM.
static void dacStartRaw(int s, bool speech, int rate, bool retrigger) {
    if (s < 0 || s >= count() || samples()[s].pcm.empty()) return;
    if (usingRomDriver()) {
        original::pcm((s + 48) % 96, rate);
        return;
    }
    int pick = -1, best = 99;
    for (int i = 0; i < chipCount(); ++i) {
        const auto& d = dacv()[i];
        if (d.active && d.speech && !speech && dual) continue;
        // Both ZT energy cues restart the same stream. A free second DAC
        // must stay available for independent effects or speech.
        if (retrigger && d.active && !d.speech && d.s == &samples()[s]) {
            pick = i;
            break;
        }
        int fm = i * 6 + 5;
        int rank = (i != (speech ? 0 : 1)) + (music().voice[fm].owner >= 0 ? 4 : fmv()[fm].active ? 2 : 0);
        if (d.active) rank = d.speech ? -1 : 8;
        if (pick < 0 || rank < best || (rank == best && d.started < dacv()[pick].started)) {
            best = rank;
            pick = i;
        }
    }
    if (pick < 0) return;
    auto& d = dacv()[pick];
    if (!d.active) {
        evict(pick * 6 + 5);
        // DAC shares FM6 panning. Restore both speakers after any panned FM patch.
        wr(pick * 6, 1, 0xb6, 0xc0);
    }
    d.s = &samples()[s];
    d.pos = 0;
    d.step = (rate == 4 || rate <= 0) ? d.s->rate / NATIVE_RATE : 1.0 / rate;
    d.active = true;
    d.speech = speech;
    d.started = nativeClock();
}

int currentVoiceId() { return voiceId.load(); }

void startVoice(const VoiceWord* words, VoiceScene scene) {
    if (!words || !words->id || !voiceOn() || !soundOn() || !dev() || voiceBusy()) return;
    lockDev();
    speech = {words, scene};
    issueWordLocked();
    SDL_UnlockAudioDevice(dev());
}

void stopVoice() {
    if (!dev() || !voiceBusy()) return;
    lockDev();
    clearSpeechLocked();
    SDL_UnlockAudioDevice(dev());
}

void playZtEnergyShot(Ev event, EnergyCue cue) {
    if (!dev() || (event != SFX_LASER && event != SFX_PULSE)) return;
    const int id = evMap()[event];
    if (id < 0 || id >= sfxCount()) return;
    const auto& desc = sfxTable()[id];
    if (desc.type != 2) {
        playSfxForce(id, 0x0f);
        return;
    }
    // Apply the 68k voice/VBlank gates when the game issues the event.
    // Only the DAC start is deferred, never the game or HUD state.
    const int sample = dacSampleIdx(desc);
    lockDev();
    if (!dual) {
        clearSpeechLocked();
        dacGateVbl() = 0x0f;
    }
    if (!soundOn()) {
        energy = {};
    } else if (cue == EnergyCue::Press) {
        energy = {sample, desc.p2, firstRepeat, 0};
        dacStartRaw(sample, false, desc.p2, true);
    } else if (!energy.wait || energy.sample != sample) {
        energy = {sample, desc.p2};
        repeatEnergySound();
    } else {
        // Preserve the three finite pulse repeats even on a catch-up frame.
        // Continuous laser requests coalesce, so releasing cannot leave a backlog.
        energy.pending = std::min(energy.pending + 1, event == SFX_PULSE ? 3 : 1);
    }
    SDL_UnlockAudioDevice(dev());
}

static void playSample(int id, bool speech, int rate, bool retrigger = false) {
    if (!soundOn() || !dev()) return;
    lockDev();
    dacStartRaw(id, speech, rate, retrigger);
    SDL_UnlockAudioDevice(dev());
}
void play(int id) { playSample(id, false, 4); }

// Other builds and the sound test issue direct events without the Rev A
// held-view timing. Keep the same single-stream rule for their energy sample.
static bool playDacEvent(int id, const SfxDesc& d) {
    const int sample = dacSampleIdx(d);
    if (sample < 0 || sample >= count()) return false;
    const bool retrigger = d.type == 2 && (id == evMap()[SFX_LASER] || id == evMap()[SFX_PULSE]);
    playSample(sample, d.type == 3, d.p2, retrigger);
    return true;
}

// ЯДРО без лока (зов из аудио-потока секвенсером ИЛИ под локом из playNoise)
void playNoise(int patchIdx) {
    if (!soundOn() || !dev()) return;
    lockDev();
    if (usingRomDriver()) original::instrument(patchIdx < 0 ? 55 : patchIdx, 0);
    else noiseOnRaw(patchIdx);
    SDL_UnlockAudioDevice(dev());
}
void noiseOnRaw(int patchIdx) {
    NoiseVoice& n = noiseV();
    n = NoiseVoice{};                                        // сброс к дефолтам (atk/dec/sus/rel = «выстрел»)
    n.active = true; n.lfsr = 0x8000; n.phase = 1; n.att = 255;
    uint8_t ctrl = 0x06;                                     // дефолт: белый шум, NF=2
    if (patchIdx >= 0 && patchIdx < (int)psgInsts().size()) {
        const PsgInst& pi = psgInsts()[patchIdx];
        ctrl  = pi.b[1];
        if (pi.b[2]) n.atk = pi.b[2];
        n.sus = pi.b[3] << 4;
        n.tgt = pi.b[4] << 4;
        if (pi.b[5]) n.dec = pi.b[5];
        if (pi.b[6]) n.rel = pi.b[6];
    }
    n.white = ((ctrl >> 2) & 1) != 0;                        // FB бит2 (1=белый / 0=периодический)
    // SN76489: NF=0/1/2 → LFSR-клок = мастер(3.58МГц)/{512,1024,2048}; NF=3 = tone2-driven (фолбэк).
    // ⭐ВЕРИФИЦИРОВАНО захватом: гуншот NF=2 → /2048 = 1748 Гц.
    double shiftHz;
    if (noiseRateOv() > 0)      shiftHz = NATIVE_RATE / (double)noiseRateOv();
    else { int nf = ctrl & 3;   double divider = (nf < 3) ? (512.0 * (1 << nf)) : 1024.0;  // nf=3 tone2-driven: фолбэк
           shiftHz = 3579545.0 / divider; }
    n.shiftPeriod = NATIVE_RATE / shiftHz; if (n.shiftPeriod < 1.0) n.shiftPeriod = 1.0;
}
void playFm(int patchIdx, int note, double hold, double tail) {
    if (!soundOn() || !dev() || patchIdx < 0 || patchIdx >= (int)patches().size()) return;
    const FmPatch& fp = patches()[patchIdx]; if (!fp.ok) return;
    lockDev();
    if (usingRomDriver()) {
        original::instrument(patchIdx, std::clamp(note - 12, 0, 95));
        SDL_UnlockAudioDevice(dev());
        return;
    }
    int owner = GEMS_MAX_CH + patchIdx;
    if (!dual) {
        alt ^= 1;
        owner = 13 + alt;
        for (int i = 0; i < 6; ++i)
            if (fmv()[i].active && slots[i].lastOwner == owner) evict(i);
    }
    int pick = gemsAllocFm(SFX_PRIO, owner);
    if (pick < 0) { SDL_UnlockAudioDevice(dev()); return; }
    FmVoice& v = fmv()[pick]; v.ch = pick;
    int part, cofs, keych; chAddr(pick, part, cofs, keych);
    slots[pick].priority = SFX_PRIO;
    slots[pick].lastOwner = owner;
    music().voice[pick].patch = -1; music().voice[pick].vol = -1;   // инвалидировать патч-кеш музыки (канал перегружен)
    loadPatch(v.ch, fp);
    int block, fnum;
    if (hasDriver) gemsNoteToFnum(note - 12, block, fnum);
    else noteToFnum(note, block, fnum);
    wr(pick, part, 0xA4 + cofs, (block << 3) | (fnum >> 8));
    wr(pick, part, 0xA0 + cofs, fnum & 0xFF);
    wr(pick, 0, 0x28, ((fp.key & 0xF) << 4) | keych);              // key-on (маска операторов из патча)
    long t = nativeClock();
    v.active = true; v.patch = patchIdx; v.started = t;
    v.keyOff = t + (long)(hold * NATIVE_RATE);
    v.freeAt = v.keyOff;                                      // ⭐канал СВОБОДЕН с key-off (ROM: релиз дозванивает,
                                                              // канал доступен; hold+tail блокировал → музыка глохла)
    SDL_UnlockAudioDevice(dev());
}

// ── МУЗЫКА ──
int musicEvent() { return requestedEvent; }
bool playingPcm() { return bool(track); }
int musicCurrent() {
    if (track) return sfxTable()[requestedEvent].p1;
    return music().active ? music().song : -1;
}

void musicStop() {
    requestedEvent = -1;
    if (!dev()) return;
    lockDev();
    auto old = std::move(track);
    musicStopLocked();
    SDL_UnlockAudioDevice(dev());
}
// ⭐ПАУЗА (ROM GEMS cmd 0x0C pause-all / 0x0D resume-all, 68k-обёртки c6344/c633a: пауза игры):
// секвенции замирают (SET4), звучащие ноты глушатся, позиции/тик сохранены — resume продолжает с места.
void musicSetPaused(bool p) {
    if (!dev()) return;
    lockDev();
    transportPaused = p;
    if (p) energy = {};
    GemsMusic& m = music();
    if (usingRomDriver()) {
        original::pause(p);
        m.paused = p;
    } else if (m.active && m.paused != p) {
        m.paused = p;
        if (p) {
            // ⭐ЖЁСТКИЙ key-off ВСЕХ голосов (как musicStopLocked): gemsFreeVoice выходит рано при owner<0,
            // поэтому голос с потерянным/украденным owner дронил бы на паузе. Страховка: key-off всех FM-голосов,
            // не занятых активным SFX, + принудительный сброс PSG-тонов (release оставлял «хвост» звучать).
            for (int v = 0; v < voiceCount(); ++v) { gemsFreeVoice(m, v, false);
                if (!fmv()[v].active) gemsHardKillVoice(v);       // ⭐HARD-KILL (RR=0-патчи не глохнут key-off'ом)
                m.voice[v].patch = -1; m.voice[v].vol = -1; }     //   форс перезагрузки патча на resume
            for (int i = 0; i < m.nch; ++i) gemsNoteOffCh(m, m.ch[i]);
            for (int i = 0; i < 3; ++i) { psgTones()[i].active = false; psgTones()[i].owner = -1; }
        }
    }
    SDL_UnlockAudioDevice(dev());
}
static bool startLocked(int song, int tempo) {
    auto& m = music();
    if (song < 0 || song >= musicSongCount() || size_t(song*2+1) >= m.seq.size()) return false;
    int st = m.seq[song * 2] | (m.seq[song * 2 + 1] << 8);
    int stride = m.ptr3 ? 3 : 2;
    if (size_t(st) >= m.seq.size()) return false;
    int nch = m.seq[st];
    if (!nch || nch > GEMS_MAX_CH || st + 1 + nch * stride > int(m.seq.size())) return false;
    if (tempo <= 0) {
        tempo = 120;
        for (const auto& event : sfxTable())
            if (event.type == 0 && event.p1 == song) { tempo = event.p2; break; }
    }
    musicStopLocked();
    if (usingRomDriver()) {
        original::sequence(song, tempo);
    } else {
        for (int c = 0; c < nch; ++c) {
            m.ch[c] = GemsChan{};
            size_t a = st + 1 + c * stride;
            m.ch[c].pos = m.seq[a] | (m.seq[a + 1] << 8) | (m.ptr3 ? (int(m.seq[a + 2]) << 16) : 0);
            m.ch[c].done = false;
        }
    }
    m.nch = nch;
    m.tempo = tempo;
    m.acc = 0; m.fraction = 0; m.tick = 0; m.song = song; m.active = true;
    return true;
}

bool musicPlay(int song, int tempo) {
    if (!dev()) return false;
    lockDev();
    bool started = startLocked(song, tempo);
    std::unique_ptr<pcm::Track> old;
    if (started) {
        old = std::move(track);
        requestedEvent = -1; // raw GEMS playback from console / sound test
    }
    SDL_UnlockAudioDevice(dev());
    return started;
}

// Opening and priming a decoder can involve disk I/O. Both happen outside
// the SDL callback and device lock, as does releasing the previous stream.
static bool playMusicEvent(int id, bool allowPcm, bool keepFallback = false, int fm = -1) {
    if (!dev() || id < 0 || id >= int(sfxTable().size()) || fm >= int(sfxTable().size())) return false;
    requestedEvent = id;
    fallbackEvent = fm < 0 ? id : fm;
    if (!musicEnabled()) return false;
    auto next = allowPcm ? pcm::Track::open(id, devRate()) : nullptr;
    // A settings change without a matching file leaves the FM position intact.
    if (keepFallback && !next && !track && music().active) return true;
    const auto& d = sfxTable()[fallbackEvent];
    lockDev();
    if (next) musicStopLocked();
    track.swap(next);
    bool started = track || startLocked(d.p1, d.p2);
    if (!track && started && transportPaused) {
        music().paused = true;
        if (usingRomDriver()) original::pause(true);
    }
    SDL_UnlockAudioDevice(dev());
    return started;
}

// Underground's last-member branch enters briefing handler 0 ($9B490, music $01).
// Preserve the port's separate gameover file when PCM replacement is enabled.
bool playUndergroundDefeatMusic() {
    return playMusicEvent(0x87, pcmMusic(), false, 1);
}

void pumpMusic() {
    if (track && !transportPaused && !track->pump())
        playMusicEvent(requestedEvent, false, false, fallbackEvent);
}

void setMusicOptions(bool enabled, bool pcmEnabled) {
    musicOn() = musicEnabled() = enabled;
    pcmMusic() = pcmEnabled;
    const int event = requestedEvent;
    if (!enabled) {
        musicStop();
        requestedEvent = event;
    } else if (event >= 0) {
        playMusicEvent(event, pcmEnabled, true, fallbackEvent);
    }
}

static void resetHardware() {
    energy = {};
    for (int i = 0; i < 2; ++i) {
        OPN2_Reset(&chip(i));
        buses[i] = {};
        dacv()[i] = {};
    }
    for (int v = 0; v < FM_VOICES; ++v) {
        slots[v] = {};
        fmv()[v] = {};
        music().voice[v] = {};
    }
    for (int i = 0; i < 3; ++i) psgTones()[i] = {};
    noiseV() = {};
    mixer = {};
    alt = 0;
    music().nch = 0;
    music().song = -1;
    music().active = music().paused = false;
    clearSpeechLocked();
    dacGateVbl() = 0;
    if (usingRomDriver()) original::reset();
}

void setDual(bool enabled) {
    dualYm2612() = enabled;
    if (dual == enabled) return;
    if (dev()) lockDev();
    const auto& m = music();
    int song = m.active ? m.song : -1;
    int tempo = m.tempo;
    bool paused = m.paused;
    dual = enabled;
    resetHardware();
    if (song >= 0 && startLocked(song, tempo) && paused) {
        music().paused = true;
        if (usingRomDriver()) original::pause(true);
    }
    if (dev()) SDL_UnlockAudioDevice(dev());
}

ChannelMonitor channelMonitor() {
    ChannelMonitor out{};
    if (dev()) lockDev();
    for (int v = 0; v < voiceCount(); ++v) {
        auto& d = dacv()[v / 6];
        if (usingRomDriver()) out[v] = original::channel(v);
        else if (v % 6 == 5 && d.active) out[v] = d.speech ? 4 : 3;
        else if (fmv()[v].active) out[v] = 2;
        else if (music().voice[v].owner >= 0) out[v] = 1;
    }
    if (dev()) SDL_UnlockAudioDevice(dev());
    return out;
}

bool renderMusicWav(int song, double seconds, const char* path) {
    GemsMusic& m = music();
    if (dev() || !startLocked(song, -1)) return false;
    long frames = (long)(seconds * NATIVE_RATE);
    std::vector<int16_t> pcm; pcm.reserve(frames);
    long psgOn = 0;
    for (long i = 0; i < frames; ++i) {
        int L, R; genNative(L, R);
        int v = L * (dual ? 6 : 8); if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        pcm.push_back((int16_t)v);
        if (i % 4410 == 0) for (int t = 0; t < 3; ++t) if (psgTones()[t].active) ++psgOn;
    }
    m.active = false;
    FILE* f = std::fopen(path, "wb"); if (!f) return false;
    uint32_t dlen = (uint32_t)(pcm.size() * 2), rate = (uint32_t)NATIVE_RATE;
    uint32_t riff = 36 + dlen; uint16_t fmt16 = 1, ch1 = 1, bits = 16; uint32_t brate = rate * 2; uint16_t balign = 2;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    uint32_t fsz = 16; std::fwrite(&fsz, 4, 1, f); std::fwrite(&fmt16, 2, 1, f); std::fwrite(&ch1, 2, 1, f);
    std::fwrite(&rate, 4, 1, f); std::fwrite(&brate, 4, 1, f); std::fwrite(&balign, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&dlen, 4, 1, f); std::fwrite(pcm.data(), 2, pcm.size(), f);
    std::fclose(f);
    std::fprintf(stderr, "music %d: %.1fs → %s (psg-active samples: %ld)\n", song, seconds, path, psgOn);
    return true;
}

// ── SFX по игровому id ──
bool playSfx(int id) {
    if (id < 0 || id >= (int)sfxTable().size()) return false;
    const SfxDesc& d = sfxTable()[id];
    if (d.type == 0) {                                     // МУЗЫКА: секвенция p1, ТЕМП p2 (cmd5/0e1d)
        return playMusicEvent(id, pcmMusic());
    }
    if (d.type == 1 && usingRomDriver()) {
        if (!dev() || !soundOn()) return false;
        lockDev();
        original::instrument(d.p1, d.p2);
        SDL_UnlockAudioDevice(dev());
        return true;
    }
    if (d.type == 1) {                                     // FM-СИНТ: загрузить патч p1, играть нотой p2
        if (d.p1 < (int)patches().size() && patches()[d.p1].ok) { playFm(d.p1, d.p2 + sfxTranspose(), sfxHold(), sfxTail()); return true; }  // нота = p2 (для 0x68 гуншот p2=0)
        if (d.p1 < (int)patchTypes().size() && patchTypes()[d.p1] == 3) { playNoise(d.p1); return true; }  // NOISE (PSG SN76489)
        if (d.p1 < patchTypes().size() && patchTypes()[d.p1] == 1) {
            play((d.p2 + 48) % 96);
            return true;
        }
        return false;
    }
    // ⭐DAC-ГЕЙТЫ 68k-диспетчера (ZT c6284/c62c0, ZTU 96c24/96c60 — VERIFIED 2026-07-24): type2
    // блокируется РЕПЛИКОЙ (-$58EA) И таймером (-$58E8); type3 (голос-слова) — только таймером.
    // Заблокированный звук ОТБРАСЫВАЕТСЯ (не в очередь, не кража). Пробившийся — крадёт (Z80 12f9).
    if (!dual && d.type == 2 && (voiceBusy() || dacGateVbl() > 0)) return false;
    if (!dual && d.type == 3 && dacGateVbl() > 0) return false;
    if (d.type != 2 && d.type != 3) return false;
    return playDacEvent(id, d);
}
// ⭐Классы ROM-сайтов DAC (скан `move #N,-$58E8(a6)` по обоим ROM, 2026-07-24):
// вежливый (враги, d740-сайты 13xxx/16xxx): play гейтится, arm N БЕЗУСЛОВНО (даже если отброшен/чужой этаж);
// форс (оружие игрока, 12xxx: `clr -58EA; clr -58E8; play; arm N`): обрывает реплику U-RON и гейт.
bool playSfxPolite(int id, int armVbl) {
    bool r = playSfx(id);
    if (!dual && armVbl > 0) dacGateVbl() = armVbl;
    return r;
}
bool playSfxForce(int id, int armVbl) {
    if (!dual) { stopVoice(); dacGateVbl() = 0; } // clr -58EA/-58E8: менеджер сообщений увидит обрыв
    bool r = playSfx(id);
    if (!dual && armVbl > 0) dacGateVbl() = armVbl;
    return r;
}

// ЛИФТ: 0x6f ОДНОЙ ДЛИННОЙ нотой (гудение на всю поездку). Патч 0x1a имеет долгую volume-огибающую.
void playElevatorHum() {
    if (0x6f >= (int)sfxTable().size() || !dev()) return;
    const SfxDesc& d = sfxTable()[0x6f];
    if (d.type == 1 && d.p1 < (int)patches().size() && patches()[d.p1].ok)
        playFm(d.p1, d.p2 + sfxTranspose(), 3.0, 0.8);        // hold 3с — долгое гудение одной нотой
}

// SOUND TEST: играть звук по id с ЯВНОЙ нотой (только type1 FM); type2/3 → DAC-сэмпл p1; type0 — запуск трека.
void playSfxNote(int id, int note) {
    if (id < 0 || id >= (int)sfxTable().size() || !dev()) return;
    const SfxDesc& d = sfxTable()[id];
    if (d.type == 0) { musicPlay(d.p1, d.p2); return; }
    if (d.type == 1) {                                     // FM-синт: патч p1, ЯВНАЯ нота
        if (d.p1 < (int)patches().size() && patches()[d.p1].ok) { playFm(d.p1, note, sfxHold(), sfxTail()); return; }
        if (d.p1 < (int)patchTypes().size() && patchTypes()[d.p1] == 3) { playNoise(d.p1); return; }  // NOISE (PSG)
        play((d.p2 + 48) % 96);
        return;
    }
    playDacEvent(id, d);
}
// SOUND TEST: заглушить все SFX-голоса (FM key-off + DAC-стоп). Музыку не трогаем.
void stopAllSfx() {
    if (!dev()) return;
    lockDev();
    energy = {};
    if (usingRomDriver()) original::stopEffects();
    else {
        for (int i = 0; i < voiceCount(); ++i)
            if (fmv()[i].active) evict(i);
        for (int i = 0; i < chipCount(); ++i) dacv()[i].active = false;
    }
    noiseV().active = false;
    clearSpeechLocked(); dacGateVbl() = 0;               // ⭐DAC-гейты не переживают переход (заставки/смена уровня)
    SDL_UnlockAudioDevice(dev());
}

// ── ЗАГРУЗКА: таблица DAC-сэмплов + банк FM-патчей + секвенции + SFX-таблица + чип/аудио ──
void load(const Rom& rom, size_t sampBase, size_t patchBase, size_t seqBase, size_t sfxBase, int sfxEntries) {
    // Билд без вскрытых GEMS-банков → звук выключен (иначе мусор с ROM-офсета 0).
    if (dev()) {
        SDL_CloseAudioDevice(dev());
        dev() = 0;
    }
    track.reset();
    requestedEvent = -1;
    transportPaused = false;
    hasDriver = false;
    inited() = false;
    if (!sampBase && !patchBase && !seqBase && !sfxBase) {
        samples().clear(); patches().clear(); patchTypes().clear(); psgInsts().clear();
        music().seq.clear(); sfxTable().clear();
        resetHardware();
        return;
    }
    // 1) DAC-сэмплы (записи 12 байт). Пустые слоты-заглушки (start=0,dlen=0) ЗАНИМАЮТ индекс (тишина),
    //    но НЕ обрывают таблицу. ZT: пустые на 73 и 75; всего 93 слота (91 сэмпл).
    //    June не передаёт PCM-банк GEMS: пропускаем только этот слой, оставляя FM и музыку активными.
    samples().clear();
    size_t prevEnd = 0;
    for (int i = 0; sampBase && i < 128; ++i) {
        size_t o = sampBase + (size_t)i * 12; if (o + 12 > rom.size()) break;
        uint32_t start = ((uint32_t)rom.u8(o + 3) << 16) | rom.u8(o + 1) | ((uint32_t)rom.u8(o + 2) << 8);
        int dlen = rom.u8(o + 6) | (rom.u8(o + 7) << 8);
        uint8_t flags = rom.u8(o);
        if (start == 0 && dlen == 0) { samples().push_back(Sample{}); continue; }   // пустой слот: тишина, индекс сохранён
        size_t addr = sampBase + start;
        if (!(start >= 0x100 && start < 0x180000 && dlen >= 0x40 && dlen <= 0xFFFF && addr + dlen <= rom.size())) break;
        if (prevEnd && addr != prevEnd) break;
        Sample s; int div = 144 * (flags & 0x0F); s.rate = div ? (YM_CLOCK / div) : 10500.0;
        s.pcm.resize(dlen); for (int j = 0; j < dlen; ++j) s.pcm[j] = rom.u8(addr + j);
        samples().push_back(std::move(s)); prevEnd = addr + dlen;
    }
    // 2) FM-патчи (банк GEMS: [word: 2*count][word: off]… → запись: type+данные)
    patches().clear(); patchTypes().clear(); psgInsts().clear();
    uint32_t first = (patchBase && patchBase + 2 <= rom.size())
                   ? rom.u8(patchBase) | (rom.u8(patchBase + 1) << 8) : 0;
    int np = (int)(first / 2);
    if (np > 0 && np < 512) for (int i = 0; i < np; ++i) {
        uint32_t off = rom.u8(patchBase + i * 2) | (rom.u8(patchBase + i * 2 + 1) << 8);
        size_t a = patchBase + off;
        uint8_t buf[39] = {0};
        if (a + 39 <= rom.size()) for (int j = 0; j < 39; ++j) buf[j] = rom.u8(a + j);
        patches().push_back(decodeFmPatch(buf));            // не-FM → ok=false (пропустится при playFm)
        patchTypes().push_back(buf[0]);                     // тип: 0 FM / 1 DAC / 2 PSG / 3 NOISE
        PsgInst pi; for (int j = 0; j < 7; ++j) pi.b[j] = buf[j]; psgInsts().push_back(pi);  // сырые байты для PSG/NOISE ADSR
    }
    // 2c) банк СЕКВЕНЦИЙ (музыка): окно 64К от seqBase
    { // seqBase per-build (ZT 0x5B0CC — find_gems_banks; ZTU 0x2A288 — GEMS-init @0x96492)
      music().seq.clear();
      if (seqBase && seqBase < rom.size()) {
          size_t n = rom.size() - seqBase; if (n > 0x10000) n = 0x10000;
          music().seq.resize(n);
          for (size_t j = 0; j < n; ++j) music().seq[j] = rom.u8(seqBase + j);
      }
      // ⭐ШИРИНА ptr КАНАЛОВ ПЕСНИ: 2 байта (ZT/BZT) или 3 (GEMS-флаг «3»: ZTU-драйвер — другая
      // сборка GEMS, диффом Z80-блоба ZT $58F78 vs ZTU 0x27FBC совпадает лишь 22%). Авто-детект =
      // mdgfx/gems_music.py::detect_ptr3: верная ширина даёт МОНОТОННО растущие ptr внутри песни.
      { const std::vector<uint8_t>& q = music().seq;
        auto u16 = [&](size_t a) { return (int)q[a] | ((int)q[a + 1] << 8); };
        int nsongs = q.size() > 2 ? u16(0) / 2 : 0;
        auto bad = [&](int stride) {
            int score = 0;
            for (int s = 0; s < nsongs && s < 6; ++s) {
                size_t st = (size_t)u16((size_t)s * 2);
                if (st + 1 >= q.size()) { score += 5; continue; }
                int nc = q[st];
                if (nc < 1 || nc > 16) { score += 5; continue; }
                long prev = -1;
                for (int c = 0; c < nc; ++c) {
                    size_t a = st + 1 + (size_t)c * stride;
                    if (a + stride > q.size()) { score += 5; break; }
                    long p = u16(a) | (stride == 3 ? ((long)q[a + 2] << 16) : 0);
                    if (p < prev) ++score;
                    prev = p;
                }
            }
            return score;
        };
        music().ptr3 = nsongs > 0 && bad(3) < bad(2);
      } }
    // 2b) SFX-дескрипторы (таблица per-build, 3 байта/запись) — авторитетная карта id→(type,patch,note)
    sfxTable().clear();
    // ⭐0xA5 записей: ZTU вставил 3 SFX на 0x9A..0x9C, сдвинув DAC-реплики до 0xA4 («REMAINING»=0xA2,
    // «SECURED»=0xA3, «ZERO»=0xA4 — ROM-дифф 2026-07-24); June, напротив, имеет только 0xA2,
    // затем начинается код инициализации по 0x6466A.
    for (int i = 0; sfxBase && i < sfxEntries; ++i) { size_t o = sfxBase + (size_t)i * 3; if (o + 3 > rom.size()) break;
        SfxDesc d; d.type = rom.u8(o); d.p1 = rom.u8(o + 1); d.p2 = rom.u8(o + 2); sfxTable().push_back(d); }
    const bool dubbed = sampBase == seregaz::samples && sfxBase == seregaz::sfx;
    const size_t shift = sampBase == 0x5e51c - ztGermanDataShift ? ztGermanDataShift : 0;
    hasDriver = patchBase == 0x5a804 - shift && seqBase == 0x5b0cc - shift &&
                (dubbed || (sampBase == 0x5e51c - shift && sfxBase == 0xc5eb4 - shift)) &&
                original::load(rom, int(sampBase));
    if (hasDriver && !dubbed && sfxTable().size() > 0xa2) sfxTable().resize(0xa2);
    OPN2_SetChipType(ym3438_mode_ym2612);
    dual = dualYm2612();
    resetHardware();
    inited() = true;
    // 4) SDL аудио (стерео S16 @44100); чип тактируется в колбэке
    SDL_AudioSpec want{}, have{};
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512; want.callback = mix;
    if (!SDL_GetCurrentAudioDriver()) return;
    dev() = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (dev()) { devRate() = have.freq;
        SDL_PauseAudioDevice(dev(), 0);
    }
}

}  // namespace snd
