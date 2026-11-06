# Sources

pasogo-emu is MIT-licensed (`LICENSE`) and contains no third-party code.

- The VG230's registers (memory mapping, the keyboard scanner, the BIOS time base, GPIO, the RTC
  and its CMOS RAM, the power manager, the CGA LCD controller and its VG230 extensions): Vadem's
  *VG230 Single-Chip PC Platform General Description*, as kept by bitsavers
  (`components/amphus_vadem/VG230/VG230_General_Description.pdf`).
- The V30's instructions and cycle counts: NEC's uPD70108/70116 (V20/V30) documentation.
- The PasoGo's own wiring (the keypad, the buzzer, the SRAM on PC Card A, the screen mode) and its
  BIOS services: the cartridges' code, read and run (`docs/HARDWARE.md`).
- The console's board (the parts, the clock, the LCD's measured frame rate) and the cartridge
  list: the notes in MAME's `pasogo` driver and software list (`src/mame/koei/pasogo.cpp`,
  `hash/pasogo.xml`), read as documentation; no code from them.

`src/png.c` and `src/zip.c` are bpc-emu's PNG writer and zip reader (same author, MIT).
