@echo off
rem QuadPyro: model texture A/B on your recorded route, no sound (play density 0.5 fixed so runs compare).
rem Usage: runmodels.bat ROUTE1. Seven runs, a timedemo.log line each, logs d1err_m_NAME.log:
rem   base     old loop (default)
rem   newloop  row loop
rem   small16  model textures 16x16
rem   small8   model textures 8x8
rem   flat24   models under 24 px flat
rem   flatall  all models flat
rem   nosow    no DESCENT.SOW
rem Win95 COMMAND.COM: no ( ) blocks.
if "%1"=="" goto usage
if not exist %1.DEM goto nodemo
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo models %1 run 1: old loop (default)>> timedemo.log
echo QuadPyro models %1 (1 of 7): old loop (default) ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 
copy /y d1err.log d1err_m_base.log >nul
echo models %1 run 2: row loop>> timedemo.log
echo QuadPyro models %1 (2 of 7): row loop ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvnewloops
copy /y d1err.log d1err_m_newloop.log >nul
echo models %1 run 3: model textures 16x16>> timedemo.log
echo QuadPyro models %1 (3 of 7): model textures 16x16 ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvmodelsmall 16
copy /y d1err.log d1err_m_small16.log >nul
echo models %1 run 4: model textures 8x8>> timedemo.log
echo QuadPyro models %1 (4 of 7): model textures 8x8 ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvmodelsmall 8
copy /y d1err.log d1err_m_small8.log >nul
echo models %1 run 5: models under 24 px flat>> timedemo.log
echo QuadPyro models %1 (5 of 7): models under 24 px flat ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvmodelflat 24
copy /y d1err.log d1err_m_flat24.log >nul
echo models %1 run 6: all models flat>> timedemo.log
echo QuadPyro models %1 (6 of 7): all models flat ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvmodelflat all
copy /y d1err.log d1err_m_flatall.log >nul
echo models %1 run 7: no DESCENT.SOW>> timedemo.log
echo QuadPyro models %1 (7 of 7): no DESCENT.SOW ...
start /w d1nv1.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvnosow
copy /y d1err.log d1err_m_nosow.log >nul
echo Done. Please send back timedemo.log and d1err_m_*.log.
pause
goto end
:usage
echo Usage: runmodels.bat NAME   (NAME.DEM recorded in game with F5)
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
