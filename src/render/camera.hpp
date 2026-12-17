// ztpp — src/render/camera.hpp: состояние камеры/игрока (вынесено из raycaster.hpp).
// POD: позиция/направление/этаж + ZT-инерция (DAB8) + межэтажные переходы + целочисленное
// авторитетное состояние (fixedmove, как МД). Отдельный заголовок — чтобы top-down карты/HUD
// зависели от Camera без тяжёлого рейкастера.
#pragma once

struct WalkingBob {
    double yaw = 0; // Fractional only between gameplay ticks.
    int pitch = 0;
    int offsetX(int pixelsPerUnit) const;
};

struct Camera {
    double px = 1.5, py = 1.5;
    double dirX = 1.0, dirY = 0.0;
    double planeX = 0.0, planeY = 0.66;
    int    floor = 0;
    int liftVblanks = -1;   // Rev A NTSC time since departure, -1 outside a ride
    // ZT-ИНЕРЦИЯ движения (DAB8): три плавно разгоняемых значения (eased) — угл.скорость / вперёд / стрейф.
    double turnVel = 0.0, fwdVel = 0.0, strafeVel = 0.0;
    // Межэтажные переходы (см. rcUpdateTransit): питч вида + автомат лифта.
    double pitch = 0;       // вертикальный сдвиг вида (ZT-ед., ±64≈одна высота стены); = -cabin
    double cabin = 0;       // счётчик кабины/наклона лестницы (ZT $FF116E, -64..+64)
    int shaftMarker = -1;   // Render-only low-bit correction between two native shaft profiles.
    int    elevState = 0;   // ROM $FF1170: 0 idle | +1 UP(floor--) | -1 DOWN(floor++) | ±2 приехал-стоп. Вне rcUpdateTransit читается только !=0
    double ang512 = 0;      // НЕПРЕРЫВНЫЙ аккумулятор угла в ROM-единицах (512=окружность); dir берётся ОТ ОКРУГЛЁННОГО
    // ── ЦЕЛОЧИСЛЕННОЕ СОСТОЯНИЕ (fixedmove, как МД DAB8): авторитетно, из него выводятся float px/py/dir ──
    int  angI = -1;         // угол 0..511 (МД -$71fc; a0=−Y). −1 = не синхронизировано с float
    double yawFraction = 0; // Render-only remainder from angI, including the body turn.
    double spriteAlpha = 1; // Position within the latest simulation step, for rendering only.
    int  pxI = 0, pyI = 0;  // позиция в 8.8 fixed (МД -$7214/-$7212 = X·256/Y·256)
    int  turnV = 0, fwdV = 0, strafeV = 0;  // целые скорости (МД -$7182/-$717e/-$717a)
    unsigned walkPhase = 0; // Low nine bits select the walking camera step at EC1C.
    bool walkBob = false;
    bool diagonalInput = false; // Independent forward + strafe controls, including coast.
    WalkingBob bob; // Rendered EC1C offsets, separate from turns and stair height.
};
