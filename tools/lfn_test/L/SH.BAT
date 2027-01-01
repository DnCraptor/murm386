@echo off
md C:\S
cd C:\S
md "First long directory"
md C:\S\Plain
cd "First long directory"
cd
echo one>"some long text file.text"
echo two>"another text file.text"
echo three>SHORT.TXT
dir
dir /b *.text
type "some long text file.text"
copy "some long text file.text" "..\copied under a long name.c"
copy *.text ..\Plain
copy *.text ..\*.back
dir ..
dir /w ..
ren "another text file.text" "renamed to this one.text"
ren *.text *.newext
ren SHORT.TXT Short.Txt
dir
if exist "some long text file.newext" echo exists
if exist "some long text file.other" echo WRONG
if exist C:\S\NUL echo nul
echo x >NUL
for %%f in (*.newext) do echo %%f
lfnfor on
for %%f in (*.newext) do type "%%f"
for %%f in (C:\S\*.back) do echo "%%f"
lfnfor off
copy C:\L\LFN.COM "..\My long program name.com"
"..\My long program name.com" 47 00
cd ..
"My long program name" 47 00
echo @echo batch %%0 %%1>"a long batch file.bat"
call "a long batch file" parameter
pushd "First long directory"
popd
cd
del /v "copied under a long name.c"
del *.back
dir
md "First long directory\Deeper and deeper"
echo t>"First long directory\Deeper and deeper\file in there.text"
rd /s /q "First long directory"
rd /s /q Plain
dir
truename "a long batch file.bat"
md C:\S\V
cd C:\S\V
echo long>"a name of more than sixty five letters has six rows or more in its directory.text"
type "a name of more than sixty five letters has six rows or more in its directory.text"
copy "a name of more than sixty five letters has six rows or more in its directory.text" two
ren two "another name of more than sixty five letters which has also six rows in its directory.text"
dir
del *.text
dir
cd C:\S
echo done
