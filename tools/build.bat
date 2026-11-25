@echo off
rem Builds the QuadPyro stand-in viewer (GDI) into out\quadpyro.exe. Prints BUILD OK / BUILD FAILED.
call "%~dp0env.bat"
if errorlevel 1 exit /b 1
set QP_SRC=%~dp0..\src
set QP_OUT=%~dp0..\out
if not exist "%QP_OUT%\obj" mkdir "%QP_OUT%\obj"
del /q "%QP_OUT%\quadpyro.exe" 2>nul
cl /nologo /W3 /O2 /MT /D_CRT_SECURE_NO_WARNINGS /Fo"%QP_OUT%\obj\\" /Fe"%QP_OUT%\quadpyro.exe" "%QP_SRC%\main.c" "%QP_SRC%\endseq.c" "%QP_SRC%\render.c" "%QP_SRC%\object.c" "%QP_SRC%\segs.c" "%QP_SRC%\scene.c" "%QP_SRC%\model.c" "%QP_SRC%\sw.c" "%QP_SRC%\data.c" "%QP_SRC%\vecmat.c" "%QP_SRC%\util.c" "%QP_SRC%\present.c" user32.lib gdi32.lib ddraw.lib > "%QP_OUT%\build.log" 2>&1
if not exist "%QP_OUT%\quadpyro.exe" (
  type "%QP_OUT%\build.log"
  echo BUILD FAILED
  exit /b 1
)
findstr /i /c:"warning" "%QP_OUT%\build.log"
echo BUILD OK: %QP_OUT%\quadpyro.exe
