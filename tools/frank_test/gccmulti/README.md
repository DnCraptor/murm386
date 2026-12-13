Copy the files into one DOS directory. Add updated gcc.com, tcc.com,
cc1.exe and fkas.com to PATH and set GCC_INCLUDE to the Frank headers.
Use updated firmware. Run CHECK.BAT: three standalone ELF images should
print `gccmulti: PASS (0 failures)`. This exercises C-to-C linking, object
reuse, COMMON/data resolution, literal references in later merged sections,
selective indexed archive extraction and the driver response-file parser.
`unused.c` deliberately references an unimplemented symbol: the archive test
must not load that member. After CHECK.BAT passes, run CHECKEZ.BAT in the same dedicated test directory.
It converts and runs the three GCC ELF outputs, builds the same sources with
TCC, runs that ELF, and converts/runs it too. The test outputs are overwritten
on repeat runs. Add updated elf2ez.com to PATH and use matching firmware.
All five executions should print `gccmulti: PASS (0 failures)`.
