@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe): Parallax's own game code, the stock DESCENT.DEM
rem (Destination Saturn 1.4a, level 10) played through NEWDEMO as a timedemo: one recorded frame per
rem rendered frame, raw numbers at the end.
rem STAGE 3: textured walls, plus the 2D layer (cockpit, gauges, HUD text, reticle) and sprites
rem (weapon fire, explosions, powerups). Robots still flat-shaded.
rem Runs: 1 warm-up; 2 density 0.5 with everything; 3 density 0.35 with everything; 4 density 0.35
rem without the 2D layer (as before: cockpit area black); 5 density 0.35 with screenshots of frames
rem 190 300 1000 1300 (shot*.bmp; those frames stall while saving).
rem Each line in timedemo.log is preceded by a line saying which run it is.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Title screens show for a few seconds first. Esc aborts a run.
rem Results: timedemo.log (one line per run), d1err*.log (notes per run), shot*.bmp.
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run 1: warm-up, everything, density 0.5>> timedemo.log
echo QuadPyro Descent NV1 (1 of 5): warm-up, everything, density 0.5 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM
copy d1err.log d1err1.log >nul
echo run 2: everything, density 0.5 (-nvdensity 0.5)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 5): everything, density 0.5 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.5
copy d1err.log d1err2.log >nul
echo run 3: everything, density 0.35 (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 5): everything, density 0.35 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err3.log >nul
echo run 4: no 2D layer, density 0.35 (-nvdensity 0.35 -nv2doff)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 5): no 2D layer, density 0.35 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nv2doff
copy d1err.log d1err4.log >nul
echo run 5: screenshots, everything, density 0.35 (-nvshot 190,300,1000,1300)>> timedemo.log
echo QuadPyro Descent NV1 (5 of 5): screenshots, everything, density 0.35 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvshot 190,300,1000,1300
copy d1err.log d1err5.log >nul
echo Done. timedemo.log has one line per run; d1err1..5.log hold the notes; shot*.bmp the screenshots.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
