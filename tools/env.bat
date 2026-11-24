@echo off
rem Edit these once the VC6 tree is copied from Duality.
set VCROOT=C:\VC6
set DXINC=%~dp0..\..\refs\dx5sdk\sdk\inc
set DXLIB=%~dp0..\..\refs\dx5sdk\sdk\lib
set NVSDK=%~dp0..\..\refs\nv1sdk
rem NASM for the Build engine's assembly inner loops (src\jfbuild\src\a.nasm); QB_NOASM=1 builds the C versions instead
set NASM=%~dp0..\..\toolchains\nasm-2.16.03\nasm.exe
set PATH=%VCROOT%\VC98\Bin;%VCROOT%\Common\MSDev98\Bin;%PATH%
set INCLUDE=%VCROOT%\VC98\Include;%DXINC%;%NVSDK%\INC;%INCLUDE%
set LIB=%VCROOT%\VC98\Lib;%DXLIB%;%NVSDK%\LIB;%LIB%

rem Guard: a script named link.bat/link.cmd shadows VC6's link.exe. Refuse to build if one exists.
rem Callers must check: call "%~dp0env.bat" then "if errorlevel 1 exit /b 1".
set QB_SHADOW=
set QB_LINK=
for /f "delims=" %%i in ('dir /s /b "%~dp0..\link.bat" "%~dp0..\link.cmd" 2^>nul') do set QB_SHADOW=%%i
if exist "%CD%\link.bat" set QB_SHADOW=%CD%\link.bat
if exist "%CD%\link.cmd" set QB_SHADOW=%CD%\link.cmd
if defined QB_SHADOW goto shadowed
for /f "delims=" %%i in ('where link 2^>nul') do if not defined QB_LINK set QB_LINK=%%i
if not defined QB_LINK goto ok
for %%j in ("%QB_LINK%") do if /i not "%%~xj"==".exe" set QB_SHADOW=%QB_LINK%
if defined QB_SHADOW goto shadowed
:ok
set QB_LINK=
exit /b 0
:shadowed
echo ERROR: "%QB_SHADOW%" shadows link.exe. Delete or rename it (never name a script link.bat).
set QB_SHADOW=
set QB_LINK=
exit /b 1
