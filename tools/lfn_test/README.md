# A test of long file names

`L/` goes to the root of drive C:, and there

    md C:\T
    C:\L\T.BAT >C:\L\R1.TXT
    C:\L\SH.BAT >C:\L\R2.TXT

`R1.TXT` has to be as `T.TXT` here (with `FAT` for `FAT32` on a disk of FAT16), `R2.TXT` as `SH.TXT`. They write into `C:\T` and `C:\S`; delete these before the next run.

`T.BAT` calls INT 21h, AX=71xxh by `LFN.COM FUNCTION MODE "NAME" "NAME"` (hexadecimal; 8Ch, 86h and 81h are AH=3Ch, 56h and 41h as an old program calls them, 8Fh renames an open file): directories, searches by masks, full names, renames to other letters, to another directory and of directories, attributes, and programs that save a file by its short name. `SH.BAT` does what the commands of the shell do with long names.

Then the disk goes to a PC: `fsck.vfat -n` has to find nothing.

`LFN.COM`: `nasm -f bin -o L/LFN.COM lfn.asm`.
