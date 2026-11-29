@echo off
rem Stages QuadPyro after tools\d1port.py + tools\d1link.py:
rem   ..\out\release  what a player gets: QUADPYRO.EXE (the game, built as d1nv1.exe), MAKESOW.EXE, README.TXT
rem   ..\out\deploy   the release plus the test scripts still in use, for Wub
rem                   (quadbuild\tools\deploy.bat quadpyro <this folder>)
rem Game data (HOG/PIG/DEM) and DESCENT.SOW are never staged: the game bakes DESCENT.SOW on first start.
rem Retired tests live in tools\old (not shipped).
setlocal
set SRC=%~dp0..\out
set REL=%~dp0..\out\release
set DST=%~dp0..\out\deploy
if not exist "%SRC%\d1nv1.exe" (
  echo STAGE FAILED: no d1nv1.exe ^(run tools\d1port.py and tools\d1link.py^)
  exit /b 1
)
if not exist "%SRC%\makesow.exe" (
  echo STAGE FAILED: no makesow.exe
  exit /b 1
)
if exist "%REL%" rmdir /s /q "%REL%"
if exist "%DST%" rmdir /s /q "%DST%"
mkdir "%REL%"
mkdir "%DST%"
copy /y "%SRC%\d1nv1.exe" "%REL%\QUADPYRO.EXE" >nul
copy /y "%SRC%\makesow.exe" "%REL%\MAKESOW.EXE" >nul
copy /y "%~dp0..\docs\README.TXT" "%REL%\README.TXT" >nul
if errorlevel 1 (
  echo STAGE FAILED: docs\README.TXT
  exit /b 1
)
xcopy /q /y "%REL%\*" "%DST%\" >nul
rem the tests still in use: play, model viewer, your route profile, stock demo timedemo, robot cost
copy /y "%~dp0runplay.bat" "%DST%\" >nul
copy /y "%~dp0runview.bat" "%DST%\" >nul
copy /y "%~dp0rundemo.bat" "%DST%\" >nul
copy /y "%~dp0rund1.bat" "%DST%\" >nul
copy /y "%~dp0runrobots.bat" "%DST%\" >nul
rem the C baker (in the game and MAKESOW.EXE) must write what the Python reference writes
"%SRC%\makesow.exe" "%~dp0..\..\refs\descent-data" -o "%TEMP%\qp_c.sow" -q >nul
python -I "%~dp0py\sowbake.py" "%~dp0..\..\refs\descent-data\DESCENT.PIG" "%~dp0descent_sow.txt" "%TEMP%\qp_py.sow" >nul
fc /b "%TEMP%\qp_c.sow" "%TEMP%\qp_py.sow" >nul
if errorlevel 1 echo STAGE NOTE: makesow.exe and tools\py\sowbake.py DIFFER (DESCENT.SOW)
if not errorlevel 1 echo DESCENT.SOW: C and Python bakers agree
del "%TEMP%\qp_c.sow" "%TEMP%\qp_py.sow" >nul 2>nul
echo STAGE OK: release
dir /b "%REL%"
echo STAGE OK: deploy
dir /b "%DST%"
endlocal
exit /b 0
