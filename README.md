Diagnostic builds for testing on the board. Not part of the firmware sources.

duke3d-7c7fa11/: Duke Nukem 3D from DnCraptor/dukenukem3d at 7c7fa11 (Release, GCC 14.2.1, Pico SDK 2.3.1).

doomdiag/DOOMDIAG.EXE: apps/doom (murm386 main) built with DMX_DIAG=1, writes sounddiag.txt.

duke3d-9b368dc/: Duke Nukem 3D, branch claude/adoring-gates-f89n4e (no DMA port I/O from the TSR0 IRQ).

firmware/m2p2p-386-VGA256-HSTX-504-P66-d51559a-sbpump.uf2: SB16 DMA pump for native applications (Duke Nukem 3D sound effects).

duke3d-40ba08a/duke3d.exe: Duke Nukem 3D, sound mixed from the TSR0 IRQ.

duke3d-8c36a12/duke3d.exe: Duke Nukem 3D, IRQ mixer keeps the page the DMA just left.

firmware/m2p2p-386-VGA256-HSTX-504-P66-136f8db-sbpump-ez.uf2: SB16 DMA pump also for EZ applications (Duke Nukem 3D).

firmware/m2p2p-386-VGA256-HSTX-504-P66-fe25853-log.uf2: main fe25853 with XLAT_LOG and PC_SAMPLE (xlat.log, Win+F9 window).

firmware/m2p2p-386-VGA256-HSTX-504-P66-046144a-frame.uf2: main + frame guard across a code-map byte boundary (CheckIt Dhrystone).

firmware/m2p2p-386-VGA256-HSTX-504-P66-dc63b01-log.uf2: XLAT_LOG + PC_SAMPLE with miss reasons (EM/EK lines).

firmware/m2p2p-386-VGA256-HSTX-504-P66-8c62665-mapforget.uf2, m2p2p-386-VGA256-HSTX-504-P66-8c62665-log.uf2: forget the entry-map hint of a cut target with nothing to enter (normal and log).

firmware/m2p2p-386-VGA256-HSTX-504-P66-4cb6560-log.uf2: XLAT_LOG with INT 2Fh E308h window (DHRY16).
dhry16/DHRY16.EXE: Dhrystone 2.1, 16-bit large model (tools/dhry16).

firmware/m2p2p-386-VGA256-HSTX-504-P66-9dcc49c-l1-24k.uf2: OPL_SRAM=OFF XLAT_L1_MAIN_RAM=ON XLAT_SRAM_ARENA_KB=24 (JIT L1 24 KiB).

firmware/m2p2p-386-VGA256-HSTX-504-P66-9dcc49c-l1-24k-oplcore1.uf2: as l1-24k plus ADLIB_CORE1=ON (OPL synthesis on core 1).

firmware/m2p2p-386-VGA256-HSTX-504-P66-96eaa60-xripflash-l1-24k.uf2: XRIP_SRAM=OFF XLAT_SRAM_ARENA_KB=24 (OPL in SRAM, L1 24 KiB in RAM_4_EXT).

firmware/*-96eaa60-l1-12k.uf2, *-l1-16k.uf2: as l1-24k (OPL in flash) with a 12 or 16 KiB L1, to size the L1.

firmware/m2p2p-386-VGA256-HSTX-504-P66-9b494d3-log.uf2: XLAT_LOG with the XRIP opcode histogram (O lines).

jitmem/JITMEM.COM: tools/jitmem (JIT arena size at run time).

firmware/m2p2p-386-VGA256-HSTX-504-P66-f5fd2b7-log.uf2: XLAT_LOG + PC_SAMPLE, XRIP opcodes, core0 stack high-water (STK); OPL in flash as in all log builds.

firmware/m2p2p-386-VGA256-HSTX-504-P66-f1a4a56-x24.uf2: OPL envelope loop deduplicated, XRIP_MAIN_RAM=ON, XLAT_SRAM_ARENA_KB=24 (L1 24 KiB; OPL and XRIP in SRAM).

firmware/m2p2p-386-VGA256-HSTX-504-P66-8a8994b-x24s.uf2: as x24 plus the JIT string helpers in RAM_4_EXT.

firmware/m2p2p-386-VGA256-HSTX-504-P66-ae461b9-at24.uf2: AUDIO_TRACE log build, x24s layout (XRIP in main SRAM, L1 24 KiB, string helpers in RAM_4_EXT; OPL in flash as in all log builds).
firmware/m2p2p-386-VGA256-HSTX-504-P66-ae461b9-at8.uf2: the same counters, main layout (XRIP in RAM_4_EXT, L1 8 KiB; OPL in flash).
firmware/m2p2p-386-VGA256-HSTX-504-P66-ae461b9-x24s-oplflash.uf2: release, x24s layout with the OPL code in flash (OPL_SRAM=OFF).
firmware/m2p2p-386-VGA256-HSTX-504-P66-b733218-ps24.uf2: XLAT_LOG + PC_SAMPLE, the main layout (L1 24 KiB, XRIP in main SRAM), no XRIP opcode histogram.
firmware/m2p2p-386-VGA256-HSTX-504-P66-06043f7-strchunk.uf2: release, main layout, REPE/REPNE CMPS/SCAS in 64-element chunks.
firmware/m2p2p-386-VGA256-HSTX-504-P66-6e5bf3b-austat.uf2: release, main layout, AUDIO_STATS (austat/AUSTAT.COM reads the counters).
firmware/m2p2p-386-VGA256-HSTX-504-P66-af1f015-austat.uf2: as 6e5bf3b-austat, AUSTAT layout 2 (two columns, IRQ 0 latency over 16/50 ms); austat/AUSTAT.COM updated.
firmware/m2p2p-386-VGA256-HSTX-504-P66-f631a1c-austat.uf2: AUDIO_STATS per program (last 4), Win+F10 boot without the USB keyboard wait; austat/AUSTAT.COM layout 3.
firmware/m2p2p-386-VGA256-HSTX-504-P66-b622d71-fast16.uf2: release, fast16 interpreter (SRAM) for real-mode code, XRIP loop in flash, L1 20 KiB; jitmode/JITMODE.COM sets when translated code runs (0 always, 1 never, 2 where faster).
firmware/m2p2p-386-VGA256-HSTX-504-P66-72ae201-fast16-stats.uf2: fast16, L1 24 KiB, FAST16_STATS (jitmode/JITMODE.COM n starts the counters, JITMODE.COM shows them).
firmware/m2p2p-386-VGA256-HSTX-504-P66-24f14b4-fast16-hang.uf2: as 72ae201-fast16-stats; Win+F9 appends the state of the guest to hang.log.
firmware/m2p2p-386-VGA256-HSTX-504-P66-1abc44b-fast16-stats.uf2: as 24f14b4-fast16-hang, with the native_done check of fast16.
firmware/m2p2p-386-VGA256-HSTX-504-P66-edfa259-traces-stats.uf2: fast16 with traces (JITMODE 2, the default), arena 36 KiB, FAST16_STATS; the older real-mode JIT is JITMODE 0, from flash; jitmode/JITMODE.COM updated (shows the traces).
firmware/m2p2p-386-VGA256-HSTX-504-P66-2756b03-fast32-stats.uf2: DOES NOT BOOT (hangs before DOS), use a6eacaf; as edfa259-traces-stats plus fast32 (protected mode, JITMODE 1 and 2) and both floppy drives in INT 13h AH=08h, CMOS and the drive table; jitmode/JITMODE.COM updated (shows fast32).
firmware/m2p2p-386-VGA256-HSTX-504-P66-a6eacaf-fast32-stats.uf2: 2756b03-fast32-stats with the hang at boot fixed.
firmware/m2p2p-386-VGA256-HSTX-504-P66-95c21bb-fast32-stats.uf2: a6eacaf-fast32-stats plus INT 25h of an empty floppy drive through INT 13h (Norton SI, Floppy disks) and the opcode list of JITMODE after long runs.
firmware/m2p2p-386-VGA256-HSTX-504-P66-77f60fa-jit32-stats.uf2: 95c21bb-fast32-stats plus traces of 32-bit protected-mode code (JITMODE 2, the default) and direct VGA writes from them.
firmware/m2p2p-386-VGA256-HSTX-504-P66-79c809c-loops-stats.uf2: 77f60fa-jit32-stats plus address checks before loops, VGA stores inside traces, PUSHAD and POPAD, conventional memory from traces.
firmware/m2p2p-386-VGA256-HSTX-504-P66-39e2623-ownstack-stats.uf2: 79c809c-loops-stats plus fast32 and its traces on another stack segment (Doom's sound handlers), POP to memory in fast16, fast32 and the traces (Norton SI, CPU Speed), fast16_jit.c with -O2 again.
firmware/m2p2p-386-VGA256-HSTX-504-P66-75d1691-irq32-stats.uf2: 39e2623-ownstack-stats plus sound handlers in fast32 with any ES, the interrupt path of DOS/4GW in fast16, stores next to translated code without C; the counters of JITMODE are those of the last program of 3 s or more (needs the new jitmode/JITMODE.COM).
firmware/m2p2p-386-HSTX-504-P66-8cb8ac6-vga512-step32-stats.uf2: 75d1691-irq32-stats plus the VGA512 branch (video adapter VGA 512K, VBE 101h), rare 32-bit instructions and VGA ports without flash code, bursts by time, USB and keyboard poll every 4 ms, counters of the device service (new jitmode/JITMODE.COM, output of 14 lines).
firmware/m2p2p-386-HSTX-504-P66-8cb8ac6-vga512-step32-oplcore1-stats.uf2: the same with ADLIB_CORE1=ON, the OPL synthesis on core 1.
firmware/m2p2p-386-HSTX-504-P66-4990ca2-lend60k-stats.uf2: 8cb8ac6-vga512-step32-oplcore1-stats plus the last 60 KiB of the display memory lent to the 32-bit traces while it is not shown; JITMODE shows it as +60K (new jitmode/JITMODE.COM).
firmware/m2p2p-386-HSTX-504-P66-081e823-jitmem-stats.uf2: 4990ca2-lend60k-stats plus JIT memory by JITMODE: 245 KiB instead of about 890 in JITMODE 2, the rest is XMS; JITMEM shows all of it and whether the JIT is on (new jitmem/JITMEM.COM and jitmode/JITMODE.COM).
firmware/m2p2p-386-HSTX-504-P66-c04b501-heroes2-stats.uf2: 081e823-jitmem-stats plus the traces' 245 KiB out of XMS (JITMEM shows the XMS part, new jitmem/JITMEM.COM) and the vectors 78h-FEh on the common IRET: Heroes of Might and Magic II starts without JITMEM 0 and does not stay in its missing videos.
firmware/m2p2p-386-HSTX-504-P66-cf6406e-tim-stats.uf2: c04b501-heroes2-stats plus the display of The Incredible Machine: port 3C0h reads back in either flip-flop state (the palette and the screen mode reach the output again), and a 400- or 480-line picture ends at the vertical blanking.
firmware/m2p2p-386-HSTX-504-P66-cf6406e-tim-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-f3c02f0-sound-stats.uf2: cf6406e-tim-stats plus the OPL status ports: 38Ah/38Bh no longer look like a second chip, 220h-229h answer only with the Sound Blaster enabled. INSTALL.COM of The Incredible Machine now offers the Sound Blaster (or the AdLib when the Sound Blaster is off) in place of Pro Audio.
firmware/m2p2p-386-HSTX-504-P66-f3c02f0-sound-emm-stats.uf2: the same with EMM=ON.
firmware/m2p2p-386-HSTX-504-P66-0b8e2fa-quake-stats.uf2: f3c02f0-sound-stats plus the fix for JMP through a TSS (CWSDPMI, so Quake and other DJGPP programs start) and a TLB that leads straight to PSRAM while paging is on.
firmware/m2p2p-386-HSTX-504-P66-0b8e2fa-quake-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-964ddeb-paging-stats.uf2: the user's main (5c53bbb) plus the fast interpreter for protected mode with paging (Quake and other DJGPP programs with CWSDPMI) and x87 instructions on the Cortex-M33's FPU.
firmware/m2p2p-386-HSTX-504-P66-964ddeb-paging-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-41aa2b5-pagingtraces-stats.uf2: 964ddeb-paging-stats plus the translator (traces) for protected mode with paging, x87 instructions inside traces, and a fix for SHL/SHR/SAR/ROL/ROR of CX by CL in real-mode traces.
firmware/m2p2p-386-HSTX-504-P66-41aa2b5-pagingtraces-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-37e4541-quakespeed-stats.uf2: 41aa2b5-pagingtraces-stats plus speed for Quake: 156 KiB of display memory for traces in mode 13h, slow x87 instructions in assembly, BT in traces, page tables compared instead of forgotten at each interrupt.
firmware/m2p2p-386-HSTX-504-P66-37e4541-quakespeed-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-ca3f190-quakex87-stats.uf2: 37e4541-quakespeed-stats plus x87 arithmetic of extended precision on the Cortex-M33's FPU where the result is exact, more x87 operands and rotates in traces, pages at the edge of contiguous memory without the slow path; JITMODE shows the misses of the XIP cache, JITMODE /M measures PSRAM and flash (JITMODE.COM beside it).
firmware/m2p2p-386-HSTX-504-P66-ca3f190-quakex87-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-b8d2152-clocks-stats.uf2: ca3f190-quakex87-stats plus flash and PSRAM at the clocks of the settings (tried out at boot), less for XRIP to do under a DOS extender, 192 KiB of display memory for traces in mode 13h.
firmware/m2p2p-386-HSTX-504-P66-b8d2152-clocks-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-8cfe0e1-core1-stats.uf2: b8d2152-clocks-stats plus: core 1 leaves the XIP cache to the guest, accesses at the edge of a page in assembly, fewer polls without input, 80-bit x87 numbers rounded to the nearest, JITMODE /M without pinned cache lines; with main 6782ad0 (COM port for the ESP32 modem).
firmware/m2p2p-386-HSTX-504-P66-8cfe0e1-core1-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-27f622a-past-stats.uf2: 8cfe0e1-core1-stats plus: with paging (Quake) the screen and the z-buffer go past the XIP cache, and REP MOVS and REP STOS of 64 bytes or more in 32-bit code do.
firmware/m2p2p-386-HSTX-504-P66-27f622a-past-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-e563ff2-idle-stats.uf2: 27f622a-past-stats with main 3f07f37 (packet driver, WIFI) plus: devices with nothing to do are not served (COM1 without a modem, the Sound Blaster between its transfers).
firmware/m2p2p-386-HSTX-504-P66-e563ff2-idle-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/JITMODE.COM: tools/jitmode of 27f622a; shows the memory past the cache.
firmware/m2p2p-386-HSTX-504-P66-77a1ee8-tick-stats.uf2: e563ff2-idle-stats plus: the interrupt of core 0 comes with the next IRQ 0 instead of every 22 us; JITMODE shows what fast32 waited for on the bus, JITMODE /M also what instructions cost (needs the JITMODE.COM of this directory).
firmware/m2p2p-386-HSTX-504-P66-77a1ee8-tick-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-5ec3a2b-shell-stats.uf2: 77a1ee8-tick-stats with main e60a6ab (PING, WGET) plus: JITMODE and JITMEM are commands of the shell; JITMODE.COM and JITMEM.COM are not needed from here on.
firmware/m2p2p-386-HSTX-504-P66-5ec3a2b-shell-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-d0c00b8-ports-stats.uf2: 5ec3a2b-shell-stats plus: larger tables of traces in mode X too, ports of the VGA and the AdLib and DIV/IDIV within traces, REP MOVS/STOS blocks of fast32 in SRAM.
firmware/m2p2p-386-HSTX-504-P66-d0c00b8-ports-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-1e822a9-card-stats.uf2: d0c00b8-ports-stats plus: a read of the SD card goes on for the sectors that follow (fewer commands); JITMODE shows the card's sectors, commands and time.
firmware/m2p2p-386-HSTX-504-P66-1e822a9-card-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-53b8564-fat-stats.uf2: 1e822a9-card-stats plus: DOS walks the FAT chain of a file sector by sector; JITMODE shows INT 21h by function and the SD card.
firmware/m2p2p-386-HSTX-504-P66-53b8564-fat-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-e4844ee-soft-stats.uf2: main 60e56f1 plus: a trace that begins at a store to a constant the program patches (Doom's column drawer) is not dropped and made again hundreds of times.
firmware/m2p2p-386-HSTX-504-P66-e4844ee-soft-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-e4844ee-diag2-stats.uf2: e4844ee-soft-stats with DIAG_ENABLED=ON, to find the crash of core 0: red lines with the address (PC, LR), the kind of the fault, the unused stack and the heap that was taken.
firmware/m2p2p-386-HSTX-504-P66-f3c4ffc-start-stats.uf2: main 3a26e5a and e4844ee-soft-stats plus: at the start the other core stays in RAM while the timing of flash and PSRAM changes (a possible reason for a hang before the BIOS shows anything).
firmware/m2p2p-386-HSTX-504-P66-f3c4ffc-start-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-39836f9-tune-stats.uf2: f3c4ffc-start-stats plus: at the start the delay of flash reads is tested on 4096 words instead of 64; JITMODE shows the delay and the wrong words by delay.
firmware/m2p2p-386-HSTX-504-P66-39836f9-tune-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-9e04792-watch-stats.uf2: 39836f9-tune-stats plus: a start that stops before there is a picture restarts the board after 14 s and shows the step where it was.
firmware/m2p2p-386-HSTX-504-P66-9e04792-watch-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).
firmware/m2p2p-386-HSTX-504-P66-934c9df-usb-stats.uf2: 9e04792-watch-stats plus: a wake signal, a wrong toggle or a bouncing contact on the USB cable cannot stop the board (drivers/usbhid/usbhost_guard.c).
firmware/m2p2p-386-HSTX-504-P66-934c9df-usb-emm-stats.uf2: the same with EMM=ON (LTEMM.EXE /P:D000 in the configuration file).

firmware/m2p2p-386-HSTX-504-P66-e92015d-umb-stats.uf2, firmware/m2p2p-386-HSTX-504-P66-e92015d-umb-emm-stats.uf2 (EMM=ON): the fast interpreter also runs code in upper memory (Volkov Commander, everything loaded with LH); with main up to 4375058, the USB guard and the boot watch of 934c9df.

firmware/m2p2p-386-HSTX-504-P66-ff48715-quake-stats.uf2, firmware/m2p2p-386-HSTX-504-P66-ff48715-quake-emm-stats.uf2 (EMM=ON): what Quake needs between its traces is in SRAM, and a trace has two frames of time to become hot, not less than one (docs/FDOS-JIT-architecture.md, 79.16); with main up to 7ca6341.

firmware/m2p2p-386-HSTX-504-P66-eb359499-lentcode-stats.uf2, firmware/m2p2p-386-HSTX-504-P66-eb359499-lentcode-emm-stats.uf2 (EMM=ON): while the display lends its memory to the traces, a copy of the code that fast32p calls from flash (x87, page table, strings) runs from there (docs/FDOS-JIT-architecture.md, 79.17); JITMODE tells of the copy; with main up to bec8b97.

firmware/m2p2p-386-HSTX-504-P66-2b8bfc6f-traps-stats.uf2 (without EMM, with main up to fb5e7e49): traces of fast32p go to a page without a look at its word, an exception tells of one that is not there (docs/FDOS-JIT-architecture.md, 79.18); 1024 instructions between two starts of a loop; JITMODE says "page traps N".

firmware/m2p2p-386-HSTX-504-P66-e52cff90-anew-stats.uf2 (without EMM, main b060851b and this step): the pages past the cache stay there while a new choice is made, and a page seen seldom does not count; tables by registers below 64 KB (docs/FDOS-JIT-architecture.md, 79.19).

firmware/m2p2p-386-HSTX-504-P66-35a14162-goon-stats.uf2 (without EMM, main cbb5560f and this step): shorter exits of the traces of fast32p; after a trap the trace goes on; flags that only the host has are saved at an exit (docs/FDOS-JIT-architecture.md, 79.20).

firmware/m2p2p-386-HSTX-504-P66-56b71050-carry-stats.uf2 (without EMM, with main up to b6ecadd1): as 35a14162, and ADC or SBB from memory keeps the carry at an exit of a trace (docs/FDOS-JIT-architecture.md, 79.20).

firmware/m2p2p-386-HSTX-504-P66-78a0bb2d-bus-stats.uf2 (without EMM, main 56b71050 and this step): core 1 waits in its own bank of SRAM, and after core 0 on the bus while the display memory is lent to the traces (docs/FDOS-JIT-architecture.md, 79.21).

firmware/m2p2p-386-HSTX-504-P66-4154a971-touch-stats.uf2 (without EMM, main 56b71050, 78a0bb2d and this step): pages past the cache return 20 ms after somebody touched them; JITMODE shows who did (docs/FDOS-JIT-architecture.md, 79.22).

firmware/m2p2p-386-HSTX-504-P66-a0b076c0-dos16-stats.uf2: the traces of 16-bit programs get the display memory, too; includes main 3a815b28. JITMODE counters.

firmware/m2p2p-386-HSTX-504-P66-10bc651c-regs16-stats.uf2: a new generator for the traces of 16-bit code, the guest registers in ARM registers (docs/FDOS-JIT-architecture.md, 79.24); without EMM, includes main a5933462. JITMODE counters.

firmware/m2p2p-386-HSTX-504-P66-3e7973a0-past-end-stats.uf2: the ends of pages past the cache are a page long (Quake; docs/FDOS-JIT-architecture.md, 79.25), motion counters for mouse event handlers (System Information); without EMM, includes main 19132f82. JITMODE counters.

firmware/m2p2p-386-HSTX-504-P66-ec1d50b3-display16-stats.uf2: 16-bit code writes to and reads from the display directly (mode 13h, mode Y, EGA planes); merged with main 4fd608d2. With statistics (JITMODE).

firmware/m2p2p-386-HSTX-504-P66-3e731155-mcga-stats.uf2: with MCGA, EGA, Hercules, TGA and VGA 128K the rest of the display buffer goes to the traces, and mode 13h is written directly (docs/FDOS-JIT-architecture.md, 79.27); merged with main e0ba8028. With statistics (JITMODE).

firmware/m2p2p-386-HSTX-504-P66-0000941c-room-stats.uf2: 0000941c with FAST16_STATS: rare code of fast16 and XRIP in flash, its SRAM is for the traces. Does not start (the heap).
firmware/m2p2p-386-HSTX-504-P66-b5a16dbc-room2-stats.uf2: b5a16dbc with FAST16_STATS: the same with the heap repaired.
firmware/m2p2p-386-HSTX-504-P66-9e1abe07-merged-stats.uf2: 9e1abe07 with FAST16_STATS: b5a16dbc merged with main 8a78718c (WINN: traces of 16-bit protected mode). Quake stops at the joystick prompt (as with b5a16dbc).
firmware/m2p2p-386-HSTX-504-P66-8020d05d-quake-stats.uf2: 8020d05d with FAST16_STATS: Quake repaired (the tables of the traces stay in their room), main e19678fc.
firmware/m2p2p-386-HSTX-504-P66-a367795c-mouse-stats.uf2: a367795c with FAST16_STATS: INT 31h AX=0300h and INT 33h of protected mode go to the native handler at once; flash is read without a command each time; traces of 16-bit code run shifts in memory, CMPS and SCAS; main adaf4f38.
firmware/m2p2p-386-HSTX-504-P66-aa943447-loops-stats.uf2: aa943447 with FAST16_STATS: loops of 32-bit code without paging keep in registers what they do not change; the plane mask (OUT 3C5h) is short; batches of 512; main 0dfaa167 with WINN's binaries.
firmware/m2p2p-386-HSTX-504-P66-43915cd9-loops-stats.uf2: 43915cd9 with FAST16_STATS: aa943447 merged with main d3fac477 (WINN: performance). To be tested instead of aa943447.
firmware/m2p2p-386-HSTX-504-P66-8095207d-ports-stats.uf2: 8095207d with FAST16_STATS: traces of 16-bit code read the AdLib's and the VGA's ports and run ROL, ROR and IMUL with flags; the start is watched up to the first line of DOS; main d3fac477.
firmware/m2p2p-386-HSTX-504-P66-cd3c5e07-hanglog-stats.uf2: cd3c5e07 with FAST16_STATS: 8095207d (main), and Ctrl+Alt+Del appends the state of the guest to 386/hang.log before the restart; a restart during the BIOS is no longer reported as a stopped start.
firmware/m2p2p-386-HSTX-504-P66-c47a2677-int21-stats.uf2: c47a2677 with FAST16_STATS: INT 21h without the interpreter, DOS's twenty disk buffers repaired, text lines at once, COPY of the shell repaired; hang.log at Ctrl+Alt+Del as in cd3c5e07; main edc11e85 (WINN: bug-fix).
firmware/m2p2p-386-HSTX-504-P66-ec5c4819-int21-stats.uf2: ec5c4819 with FAST16_STATS: c47a2677 and DIR of the shell with a path. To be tested instead of c47a2677.
firmware/m2p2p-386-HSTX-504-P66-7c6f538f-irq5-stats.uf2: 7c6f538f with FAST16_STATS: ec5c4819 and the end of IRQs nobody waits for (TIM after Prince). To be tested instead of ec5c4819.
firmware/m2p2p-386-HSTX-504-P66-a7cc1188-irq5-stats.uf2: a7cc1188 with FAST16_STATS: 7c6f538f and e0bb28f0 of main (32-bit operands in 16-bit traces). To be tested instead of 7c6f538f.
firmware/m2p2p-386-HSTX-504-P66-f98a20b8-files-stats.uf2: f98a20b8 with FAST16_STATS: a7cc1188, reading files with the next sector by DMA, INT 10h text calls from protected mode. Reading by DMA is not tested on a board yet.
firmware/m2p2p-386-HSTX-504-P66-f2e7c237-exepack-stats.uf2: f2e7c237 with FAST16_STATS: f98a20b8, aee72a3d of main (x87 of 16-bit code), EXEPACK programs above 64 KB, LOADFIX with small holes, the ISO key left of Z. Ran in picoem, not on a board yet.

firmware/m2p2p-386-HSTX-504-P66-026a8af4-usb-lose-ack-stats.uf2: 026a8af4 (v1.46) with FAST16_STATS and USB_LOSE_ACK=3000: every 3 s a USB keyboard or mouse gets out of step, as after a lost ACK. It must be heard again within a second, and `JITMODE` counts how many times. A test of drivers/usbhid/usbhost_guard.c, not for use.
