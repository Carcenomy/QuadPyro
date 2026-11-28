@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe), stock DESCENT.DEM as a timedemo, density 0.35 throughout.
rem 2D layer (cockpit/HUD) rewritten: Wub 175516 showed ~7 ms a frame of its CPU work (sending was ~2.5 ms).
rem Runs: 1 warm-up; 2 everything; 3 no 2D layer (-nv2doff); 4 2D-layer work with nothing sent (cockpit
rem area black, -nv2dnosend). timedemo.log now also has overlay_seconds (CPU time in the 2D layer).
rem Each line in timedemo.log is preceded by a line saying which run it is.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Esc aborts a run. Results: timedemo.log, d1err1..4.log.
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run 1: warm-up, everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (1 of 4): warm-up, everything ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err1.log >nul
echo run 2: everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 4): everything ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err2.log >nul
echo run 3: no 2D layer (-nvdensity 0.35 -nv2doff)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 4): no 2D layer ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nv2doff
copy d1err.log d1err3.log >nul
echo run 4: 2D layer work, nothing sent (-nvdensity 0.35 -nv2dnosend)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 4): 2D layer work, nothing sent ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nv2dnosend
copy d1err.log d1err4.log >nul
echo Done. timedemo.log has one line per run; d1err1..4.log hold the notes.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
