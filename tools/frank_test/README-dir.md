# Frank directory stage 2b

Build from frank-dev:

```
python tools/fkcc -O2 -o FKDIR.ELF /path/to/murm386/tools/frank_test/dir_smoke.c
```

Run `FKDIR.ELF` or rename it `FKDIR.COM` and run `FKDIR`.
Use a writable directory without `FKDIR2B`. The program creates a temporary
subdirectory, writes two files (including a long filename), checks their
metadata and two interleaved directory iterators, deletes both files and
returns to the initial directory. Expected final output is
`Frank directory/stat OK` with exit code 42. On failure, the temporary
files may remain; a failed test does not recursively remove anything.

`stat` resolves existing LFN paths through FDOS and returns FAT local civil
mtime, with a 64-bit count of seconds since 1970. `readdir` currently returns
DOS short aliases, not long UTF-8 names; aliases can be opened directly.
`mkdir` accepts a new ASCII 8.3 leaf with an existing (possibly LFN) parent.
`chdir` and `getcwd` use canonical DOS paths and affect only the application.
The DOS drive/current-directory state is not changed by these functions.
Four concurrent DIRs are available; each has its own 43-byte DOS DTA.
The existing `stdio_host_test.c` now exercises the directory layer with a
mock backend, including interleaved searches and timestamp conversion.
