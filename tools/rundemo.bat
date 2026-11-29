@echo off
rem QuadPyro: YOUR recorded route, replayed three ways for the profile (qpprof / qpprof2 lines).
rem Record it first: in flight press F5 to start recording, fly the route, F5 again (or finish the
rem level) to stop, and give it a name when asked (up to 8 letters, e.g. ROUTE1): ROUTE1.DEM lands here.
rem Then: rundemo.bat ROUTE1
rem Runs (as fast as the card goes, play density 0.5 fixed so the three compare):
rem   1 with sound and music      -> d1err_demo1.log
rem   2 no sound, no music        -> d1err_demo2.log
rem   3 no sound, -nvexpandtime   -> d1err_demo3.log (slower on purpose: the texel loops are timed into RAM)
rem A summary line per run goes to timedemo.log. Esc aborts a run.
rem Win95 COMMAND.COM: no ( ) blocks.
if "%1"=="" goto usage
if not exist %1.DEM goto nodemo
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo demo %1 run 1: with sound>> timedemo.log
echo QuadPyro demo %1 (1 of 3): with sound ...
start /w quadpyro.exe -timedemo %1.DEM -nvprof -nvdensity 0.5
copy /y d1err.log d1err_demo1.log >nul
echo demo %1 run 2: no sound>> timedemo.log
echo QuadPyro demo %1 (2 of 3): no sound ...
start /w quadpyro.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5
copy /y d1err.log d1err_demo2.log >nul
echo demo %1 run 3: no sound, -nvexpandtime>> timedemo.log
echo QuadPyro demo %1 (3 of 3): no sound, texel loops timed ...
start /w quadpyro.exe -nosound -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5 -nvexpandtime
copy /y d1err.log d1err_demo3.log >nul
echo Done. Please send back timedemo.log and d1err_demo1..3.log (and %1.DEM, so I can replay it in SIM).
pause
goto end
:usage
echo Usage: rundemo.bat NAME   (NAME.DEM recorded in game with F5)
pause
goto end
:nodemo
echo %1.DEM is not in this folder (record it in game with F5, then name it when asked).
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
