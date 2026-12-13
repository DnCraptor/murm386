Copy the files into one DOS directory. Add updated gcc.com, tcc.com,
cc1.exe and fkas.com to PATH and set GCC_INCLUDE to the Frank headers.
Use updated firmware. Run CHECK.BAT: three standalone ELF images should
print `gccmulti: PASS (0 failures)`. This exercises C-to-C linking, object
reuse, COMMON/data resolution, literal references in later merged sections,
selective indexed archive extraction and the driver response-file parser.
`unused.c` deliberately references an unimplemented symbol: the archive test
must not load that member. Try `elf2ez archive.elf -o archive.exe` separately
according to the converter usage, then run the resulting executable.
