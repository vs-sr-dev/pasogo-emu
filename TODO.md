# TODO

## Next

- Play each cartridge through by hand in the window: Tsuyoku Naru Tesuji's score kept in the
  SRAM after a problem solved (problem 1's answer is accepted, checked headless), a record
  replayed in Igo Meikyokushuu, a game recorded and resumed in Denshi Goban.
- What GPIO2 (index 33 bit 2) drives. (The buzzer's pitch: A#7 by ear from a recording; a
  measurement would settle it.)
- The power switch: what the BIOS reads for it (PMU supply bits, index C1) and what a program
  does when it goes off; the PMU's OFF and SUSPEND commands (logged, never seen yet).
- KOEI-OS: its `INT 21h` functions, written down (for homebrew).

## Later

- Cycle counts against the real console (a menu takes about a second to draw here): DRAM
  refresh, the LCD's fetches (index 07 VIDSPD), the V30HL's own table.
- Text mode on the panel (the BIOS is in it before a program sets the graphics mode; nothing
  is drawn then on the cartridges known).
- The keyboard NMIs and the PMU's NMI (the vector fetched from ROM), if anything uses them.
- Homebrew: a minimal cartridge image (BIOS-less: our own reset code at F000, or KOEI-OS with
  our own `SHELL.SYS` program) to show what else the machine can run.
- Release packaging, an icon.
