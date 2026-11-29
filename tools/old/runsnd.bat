@echo off
rem QuadPyro: what costs the frame time with sound on, music or sound effects? Your recorded route,
rem replayed twice (play density 0.5): 1 sound effects, NO music -> d1err_sfx.log; 2 music, NO sound
rem effects -> d1err_music.log. (rundemo.bat already has both on, and both off.)
rem Usage: runsnd.bat ROUTE1
rem Win95 COMMAND.COM: no ( ) blocks.
if "%1"=="" goto usage
if not exist %1.DEM goto nodemo
echo demo %1: sound effects, no music>> timedemo.log
echo QuadPyro demo %1 (1 of 2): sound effects, no music ...
start /w d1nv1.exe -nomusic -timedemo %1.DEM -nvprof -nvdensity 0.5
copy /y d1err.log d1err_sfx.log >nul
echo demo %1: music, no sound effects>> timedemo.log
echo QuadPyro demo %1 (2 of 2): music, no sound effects ...
start /w d1nv1.exe -qpnosfx -timedemo %1.DEM -nvprof -nvdensity 0.5
copy /y d1err.log d1err_music.log >nul
echo Done. Please send back timedemo.log, d1err_sfx.log and d1err_music.log.
pause
goto end
:usage
echo Usage: runsnd.bat NAME   (NAME.DEM recorded in game with F5)
pause
goto end
:nodemo
echo %1.DEM is not in this folder.
pause
:end
