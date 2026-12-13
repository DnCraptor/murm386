@echo off
elf2ez /y multi.elf -o multi.exe
if errorlevel 1 goto fail
multi.exe
if errorlevel 1 goto fail
elf2ez /y objects.elf -o objects.exe
if errorlevel 1 goto fail
objects.exe
if errorlevel 1 goto fail
elf2ez /y archive.elf -o archive.exe
if errorlevel 1 goto fail
archive.exe
if errorlevel 1 goto fail
tcc -r -nostdlib -static -Wl,-d -I%GCC_INCLUDE% main.c util.c libfn.c -o multi_t.elf
if errorlevel 1 goto fail
multi_t.elf
if errorlevel 1 goto fail
elf2ez /y multi_t.elf -o multi_t.exe
if errorlevel 1 goto fail
multi_t.exe
if errorlevel 1 goto fail
echo FRANK ELF to EZ UAT PASS
goto done
:fail
echo FRANK ELF to EZ UAT FAIL
:done
