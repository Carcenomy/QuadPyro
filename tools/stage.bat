@echo off
rem Stages QuadPyro (stand-in + NV1 exe) in ..\out\deploy for deploy (quadbuild\tools\deploy.bat quadpyro <this folder>).
rem Run build.bat first. Game data (HOG/PIG) is never staged: the user copies it on the test box.
setlocal
set SRC=%~dp0..\out
set DST=%~dp0..\out\deploy
if exist "%DST%" rmdir /s /q "%DST%"
mkdir "%DST%"
copy /y "%SRC%\quadpyro.exe" "%DST%\" >nul
if errorlevel 1 (
  echo STAGE FAILED: quadpyro.exe
  exit /b 1
)
copy /y "%SRC%\build.log" "%DST%\" >nul
copy /y "%~dp0runbench.bat" "%DST%\" >nul
copy /y "%SRC%\qpnv1.exe" "%DST%\" >nul
if errorlevel 1 goto nonv
copy /y "%SRC%\buildnv.log" "%DST%\" >nul
copy /y "%~dp0runnv1.bat" "%DST%\" >nul
rem 8-bit texture test (tools\buildnv8.bat), if built
if not exist "%SRC%\nv8test.exe" goto nonv8
copy /y "%SRC%\nv8test.exe" "%DST%\" >nul
copy /y "%~dp0runnv8.bat" "%DST%\" >nul
:nonv8
rem Parallax's game on the NV1 (tools\d1port.py + d1link.py), if built; DESCENT.DEM is never staged either
if not exist "%SRC%\d1nv1.exe" goto nod1
copy /y "%SRC%\d1nv1.exe" "%DST%\" >nul
copy /y "%~dp0rund1.bat" "%DST%\" >nul
copy /y "%~dp0runshot.bat" "%DST%\" >nul
copy /y "%~dp0runplay.bat" "%DST%\" >nul
copy /y "%~dp0runplayn.bat" "%DST%\" >nul
copy /y "%~dp0runplayx.bat" "%DST%\" >nul
copy /y "%~dp0rundemo.bat" "%DST%\" >nul
copy /y "%~dp0runmodels.bat" "%DST%\" >nul
copy /y "%~dp0run2d.bat" "%DST%\" >nul
copy /y "%~dp0runrobots.bat" "%DST%\" >nul
copy /y "%~dp0runsnd.bat" "%DST%\" >nul
copy /y "%~dp0runview.bat" "%DST%\" >nul
rem DESCENT.SOW is not shipped: the game bakes it on first start (src/d1/qpfirst.c), as players will.
rem makesow.exe (the same baker, by hand) goes along. Check: the C baker and the Python reference
rem (tools/py/sowbake.py) must write the same bytes.
copy /y "%~dp0..\out\makesow.exe" "%DST%\" >nul
if exist "%DST%\DESCENT.SOW" del "%DST%\DESCENT.SOW"
"%~dp0..\out\makesow.exe" "%~dp0..\..\refs\descent-data" -o "%TEMP%\qp_c.sow" -q >nul
python -I "%~dp0py\sowbake.py" "%~dp0..\..\refs\descent-data\DESCENT.PIG" "%~dp0descent_sow.txt" "%TEMP%\qp_py.sow" >nul
fc /b "%TEMP%\qp_c.sow" "%TEMP%\qp_py.sow" >nul
if errorlevel 1 echo STAGE NOTE: makesow.exe and tools\py\sowbake.py DIFFER (DESCENT.SOW)
if not errorlevel 1 echo DESCENT.SOW: C and Python bakers agree
del "%TEMP%\qp_c.sow" "%TEMP%\qp_py.sow" >nul 2>nul
:nod1
echo STAGE OK: %DST%
dir /b "%DST%"
endlocal
exit /b 0
:nonv
echo STAGE FAILED: qpnv1.exe
exit /b 1
