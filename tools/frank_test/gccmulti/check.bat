@echo off
gcc -v main.c util.c libfn.c -o multi.elf
if errorlevel 1 goto fail
multi.elf
if errorlevel 1 goto fail
gcc -c util.c -o util.o
if errorlevel 1 goto fail
gcc -c libfn.c -o libfn.o
if errorlevel 1 goto fail
gcc -c unused.c -o unused.o
if errorlevel 1 goto fail
gcc main.c util.o libfn.o -o objects.elf
if errorlevel 1 goto fail
objects.elf
if errorlevel 1 goto fail
if exist libmulti.a del libmulti.a
tcc -ar rcs libmulti.a util.o libfn.o unused.o
if errorlevel 1 goto fail
gcc @build.rsp
if errorlevel 1 goto fail
archive.elf
if errorlevel 1 goto fail
echo GCC multi-file UAT PASS
goto done
:fail
echo GCC multi-file UAT FAIL
:done
