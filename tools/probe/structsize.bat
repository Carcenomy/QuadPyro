@echo off
rem Compiles the ORIGINAL Parallax headers (refs\descent) with 1-byte packing and prints the
rem on-disk sizes of the DESCENT.PIG table structs. See docs\formats.md.
call "%~dp0..\env.bat"
if errorlevel 1 exit /b 1
set QP_REFS=%~dp0..\..\..\refs\descent
set QP_OUT=%~dp0..\..\out\probe
if not exist "%QP_OUT%" mkdir "%QP_OUT%"
cl /nologo /W1 /DNETWORK /DRELEASE /DNDEBUG /I "%QP_REFS%\INCLUDES" /I "%QP_REFS%\MAIN" /I "%QP_REFS%\LIB" "%~dp0structsize.c" /Fo"%QP_OUT%\\" /Fe"%QP_OUT%\structsize.exe" > "%QP_OUT%\structsize.log" 2>&1
if not exist "%QP_OUT%\structsize.exe" (
  echo BUILD FAILED - see %QP_OUT%\structsize.log
  exit /b 1
)
"%QP_OUT%\structsize.exe"
