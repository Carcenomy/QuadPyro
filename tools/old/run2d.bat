@echo off
rem QuadPyro: 2D layer (cockpit / HUD) A/B on your recorded route, no sound, play density 0.5.
rem Usage: run2d.bat ROUTE1. Three runs, a timedemo.log line each, logs d1err_2d_NAME.log:
rem   new  2D layer: ready texels, joined rows
rem   old  2D layer as 171251
rem   off  no 2D layer (ceiling)
rem Win95 COMMAND.COM: no ( ) blocks.
if "%1"=="" goto usage
if not exist %1.DEM goto nodemo
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo 2d %1 run 1: 2D layer: ready texels, joined rows>> timedemo.log
echo QuadPyro 2D %1 (1 of 3): 2D layer: ready texels, joined rows ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 
copy /y d1err.log d1err_2d_new.log >nul
echo 2d %1 run 2: 2D layer as 171251>> timedemo.log
echo QuadPyro 2D %1 (2 of 3): 2D layer as 171251 ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nv2dold
copy /y d1err.log d1err_2d_old.log >nul
echo 2d %1 run 3: no 2D layer (ceiling)>> timedemo.log
echo QuadPyro 2D %1 (3 of 3): no 2D layer (ceiling) ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nv2doff
copy /y d1err.log d1err_2d_off.log >nul
echo Done. Please send back timedemo.log and d1err_2d_*.log.
pause
goto end
:usage
echo Usage: run2d.bat NAME   (NAME.DEM recorded in game with F5)
pause
goto end
:nodemo
echo %1.DEM is not in this folder.
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
