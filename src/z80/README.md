[superzazu/z80](https://github.com/superzazu/z80), d64fe10a2274e5e40019b1086bf7d8990cbc5f23.
MIT, see LICENSE. The CPU runs the GEMS driver read from the player's Rev A ROM.

Local change in exec_opcode_cb: BIT n,(HL) does not issue a write on the bus.
GEMS polls the YM2612 timer at $4000, which selects a register on writes.
