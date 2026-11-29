@echo off
rem QuadPyro: robot cost on your recorded route, no sound, play density 0.5.
rem Usage: runrobots.bat ROUTE1. One run, a timedemo.log line, log d1err_r_base.log.
rem   base     as now (qpprof4: where robot time goes)
rem Win95 COMMAND.COM: no ( ) blocks.
if "%1"=="" goto usage
if not exist %1.DEM goto nodemo
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo robots %1 run 1: as now (qpprof4: where robot time goes)>> timedemo.log
echo QuadPyro robots %1 as now (qpprof4: where robot time goes) ...
start /w quadpyro.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 
copy /y d1err.log d1err_r_base.log >nul
echo Done. Please send back timedemo.log and d1err_r_base.log.
pause
goto end
:usage
echo Usage: runrobots.bat NAME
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
