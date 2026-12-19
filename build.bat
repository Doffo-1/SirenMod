@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1

set SRCDIR=%~dp0
set OUTDIR=%SRCDIR%..\mods
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
if not exist "%SRCDIR%build" mkdir "%SRCDIR%build"

cl.exe /nologo /O2 /LD /std:c++20 /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS ^
  /I"%SRCDIR%." ^
  "%SRCDIR%siren_mod.cpp" ^
  "%SRCDIR%vmods.cpp" ^
  "%SRCDIR%siren_yield.cpp" ^
  "%SRCDIR%siren_audio.cpp" ^
  "%SRCDIR%dualsense_hid.cpp" ^
  "%SRCDIR%input_block.cpp" ^
  "%SRCDIR%menu_window.cpp" ^
  /Fe:"%OUTDIR%\SirenMod.asi" ^
  /Fo:"%SRCDIR%build\\" ^
  /link /SUBSYSTEM:WINDOWS winmm.lib user32.lib gdi32.lib hid.lib setupapi.lib

if errorlevel 1 exit /b 1

cl.exe /nologo /O2 /std:c++20 /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS ^
  /I"%SRCDIR%." ^
  "%SRCDIR%tests\self_test.cpp" ^
  "%SRCDIR%siren_yield.cpp" ^
  "%SRCDIR%siren_audio.cpp" ^
  "%SRCDIR%dualsense_hid.cpp" ^
  "%SRCDIR%input_block.cpp" ^
  /Fe:"%SRCDIR%build\self_test.exe" ^
  /Fo:"%SRCDIR%build\\" ^
  /link winmm.lib user32.lib hid.lib setupapi.lib

if errorlevel 1 exit /b 1
echo.
echo Built successfully: %OUTDIR%\SirenMod.asi and %SRCDIR%build\self_test.exe
