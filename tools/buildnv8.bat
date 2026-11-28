@echo off
rem Builds out\nv8test.exe (8-bit indexed textures on the NV1: test pattern + timings; see src\nv8test.c).
call "%~dp0env.bat"
if errorlevel 1 exit /b 1
if not exist "%~dp0..\out\objnv8" mkdir "%~dp0..\out\objnv8"
cl /nologo /W3 /O2 /ML /D_CRT_SECURE_NO_WARNINGS /Fo"%~dp0..\out\objnv8\\" /Fe"%~dp0..\out\nv8test.exe" "%~dp0..\src\nv8test.c" user32.lib gdi32.lib advapi32.lib nvw32ms.lib nvvmms.lib nvlib.lib > "%~dp0..\out\buildnv8.log" 2>&1
if errorlevel 1 goto fail
echo BUILD OK: out\nv8test.exe
exit /b 0
:fail
type "%~dp0..\out\buildnv8.log"
echo BUILD FAILED
exit /b 1
