#pragma once
// ── SOUND TEST — внутриигровое меню сверки звуков (F2) ────────────────────────────────────────────
// Прокрутка по hex-id таблицы 0xc5eb4 (↑/↓, PgUp/PgDn ±16), проигрывание (Enter/Space, авто при
// листании), СТОП (Backspace/S), подстройка FM-ноты (←/→; дефолт = нота из дизасма p2; R — сброс),
// длительность удержания FM (клавиши [ / ]). Для сверки «что есть какой звук» на слух с оригиналом.
// Подключается ПОСЛЕ FB (main.cpp), ui.hpp (drawTextBig), sound.hpp.
#include "ui.hpp"
#include "sound.hpp"
#include <cstdio>
#include <algorithm>

namespace sndtest {

inline bool& open()   { static bool b = false; return b; }
inline int&  cursor() { static int c = 1; return c; }         // текущий id
inline int*  noteOv() { static int n[0x100]; return n; }      // подстройка ноты по id; -1 = дефолт (p2 из дизасма)
inline bool& inited() { static bool b = false; return b; }
inline void  init()   { if (inited()) return; for (int i = 0; i < 0x100; ++i) noteOv()[i] = -1; inited() = true; }

inline int  count()      { return snd::sfxCount(); }
inline int  tblNote(int id){ return (id >= 0 && id < count()) ? snd::sfxTable()[id].p2 : 0; }
// Дефолт = нота из ROM (p2) + sfxTranspose (GEMS-октава +12) — как реально играет игра; override = абсолютная нота.
inline int  curNote(int id){ init(); int o = noteOv()[id]; return (o < 0) ? (tblNote(id) + snd::sfxTranspose()) : o; }
inline const char* typeName(int t){ switch (t){ case 0:return "MUS"; case 1:return "FM "; case 2:return "DAC"; case 3:return "DAC"; } return "?  "; }

// Подтверждённые на слух ярлыки (пополняется по мере сверки). Пусто = ещё не опознан.
inline const char* label(int id){
    switch (id){                                    // annotated/zt (weapons/objects_items/enemy_ai) + слух юзера
        case 0x19: return "handgun fire";
        case 0x1d: return "shotgun fire";
        case 0x1e: return "laser/pulse fire";
        case 0x27: return "revenant death";
        case 0x29: return "boss1 death";
        case 0x2d: return "enemy death (FH)";
        case 0x2f: return "boss3 death";
        case 0x31: return "boss2 death";
        case 0x67: return "door open/close";
        case 0x68: return "wound (+0x97 noise)";
        case 0x69: return "item COLLECTED";
        case 0x6a: return "medpak pickup";
        case 0x6b: return "confirm select";
        case 0x6c: return "mine / grenade";
        case 0x6d: return "fire extinguisher";
        case 0x6f: return "elevator";
        case 0x70: return "ALARM (long)";
        case 0x71: return "detect beep (x8t)";
        case 0x8a: return "explosion";
        case 0x96: return "rocket / enemy shot";
        case 0x3b: return "gameover explosion";
    }
    return "";
}

void begin();
void stop();
void close();
void drawChannels(FB& fb, Rect panel, int k);

inline void play(){
    int id = cursor(); if (id < 0 || id >= count()) return;
    const snd::SfxDesc& d = snd::sfxTable()[id];
    snd::playSfxNote(id, (d.type == 1) ? curNote(id) : 0);
}
inline void moveCursor(int dd){
    int mx = count(); if (mx < 1) mx = 1;
    int n = cursor() + dd; if (n < 0) n = 0; if (n >= mx) n = mx - 1; cursor() = n;
}
inline void adjNote(int dd){ init(); int id = cursor(); int v = curNote(id) + dd; if (v < 0) v = 0; if (v > 127) v = 127; noteOv()[id] = v; }
inline void resetNote(){ init(); noteOv()[cursor()] = -1; }

void draw(FB& fb);

}  // namespace sndtest
