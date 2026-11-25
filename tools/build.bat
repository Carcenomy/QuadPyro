@echo off
rem Builds QuadPyro: out\quadpyro.exe (stand-in viewer + NV1 renderer in simulation, any PC) and
rem out\qpnv1.exe (the same with the NV1 device: /DQP_NV1 + NVLIB; needs the NV1, Win95, 640x480x16).
rem Prints BUILD OK / BUILD FAILED.
call "%~dp0env.bat"
if errorlevel 1 exit /b 1
set QP_SRC=%~dp0..\src
set QP_OUT=%~dp0..\out
if not exist "%QP_OUT%\obj" mkdir "%QP_OUT%\obj"
if not exist "%QP_OUT%\objnv" mkdir "%QP_OUT%\objnv"
del /q "%QP_OUT%\quadpyro.exe" 2>nul
del /q "%QP_OUT%\qpnv1.exe" 2>nul
set QP_FILES="%QP_SRC%\main.c" "%QP_SRC%\endseq.c" "%QP_SRC%\render.c" "%QP_SRC%\object.c" "%QP_SRC%\segs.c" "%QP_SRC%\scene.c" "%QP_SRC%\model.c" "%QP_SRC%\sw.c" "%QP_SRC%\data.c" "%QP_SRC%\vecmat.c" "%QP_SRC%\util.c" "%QP_SRC%\present.c" "%QP_SRC%\nvdev.c" "%QP_SRC%\ntex.c" "%QP_SRC%\nr.c" "%QP_SRC%\nmain.c"
cl /nologo /W3 /O2 /MT /D_CRT_SECURE_NO_WARNINGS /Fo"%QP_OUT%\obj\\" /Fe"%QP_OUT%\quadpyro.exe" %QP_FILES% user32.lib gdi32.lib ddraw.lib > "%QP_OUT%\build.log" 2>&1
if not exist "%QP_OUT%\quadpyro.exe" (
  type "%QP_OUT%\build.log"
  echo BUILD FAILED: quadpyro.exe
  exit /b 1
)
cl /nologo /W3 /O2 /ML /D_CRT_SECURE_NO_WARNINGS /DQP_NV1 /Fo"%QP_OUT%\objnv\\" /Fe"%QP_OUT%\qpnv1.exe" %QP_FILES% user32.lib gdi32.lib ddraw.lib advapi32.lib nvw32ms.lib nvvmms.lib nvlib.lib > "%QP_OUT%\buildnv.log" 2>&1
if not exist "%QP_OUT%\qpnv1.exe" (
  type "%QP_OUT%\buildnv.log"
  echo BUILD FAILED: qpnv1.exe
  exit /b 1
)
findstr /i /c:"warning" "%QP_OUT%\build.log" "%QP_OUT%\buildnv.log"
echo BUILD OK: %QP_OUT%\quadpyro.exe %QP_OUT%\qpnv1.exe
