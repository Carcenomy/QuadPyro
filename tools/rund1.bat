@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe), stock DESCENT.DEM as a timedemo, density 0.35 throughout.
rem NEW: robots and other models textured (lit from Parallax's model lighting); the cockpit/HUD layer
rem converts a tile only when it changes (Wub 180814: ~2.6 ms of CPU a frame).
rem Runs: 1 warm-up; 2 everything; 3 models flat-shaded as before (-nvobjflat); 4 no 2D layer
rem (-nv2doff); 5 everything, with screenshots of frames 300 650 1000 1175 (shot*.bmp; those frames
rem stall while saving). Each line in timedemo.log is preceded by a line saying which run it is.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Esc aborts a run. Results: timedemo.log, d1err1..5.log, shot*.bmp.
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run 1: warm-up, everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (1 of 5): warm-up, everything ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err1.log >nul
echo run 2: everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 5): everything ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err2.log >nul
echo run 3: models flat-shaded (-nvdensity 0.35 -nvobjflat)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 5): models flat-shaded ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvobjflat
copy d1err.log d1err3.log >nul
echo run 4: no 2D layer (-nvdensity 0.35 -nv2doff)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 5): no 2D layer ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nv2doff
copy d1err.log d1err4.log >nul
echo run 5: everything, screenshots (-nvdensity 0.35 -nvshot 300,650,1000,1175)>> timedemo.log
echo QuadPyro Descent NV1 (5 of 5): everything, screenshots ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvshot 300,650,1000,1175
copy d1err.log d1err5.log >nul
echo Done. timedemo.log has one line per run; d1err1..5.log hold the notes; shot*.bmp the screenshots.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
