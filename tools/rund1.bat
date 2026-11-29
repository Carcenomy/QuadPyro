@echo off
rem QuadPyro Descent on the NV1 (quadpyro.exe), stock DESCENT.DEM as a timedemo, density 0.35 except runs 5 and 6.
rem NEW: adaptive texture density (play default: 0.5, down to 0.35 while frames are slow; off in
rem timedemos unless -nvadaptive), and frame_ms_p95 / frame_ms_p99 in timedemo.log (p99: the 1% low).
rem Runs 5 and 6 are at play density (0.5): fixed, then adaptive.
rem Runs: 1 warm-up, everything; 2 everything (trims must save 300 texels); 3 everything, wall-path stage timings; 4 wall and robot CPU only, nothing sent to the card; 5 play density 0.5, fixed; 6 play density 0.5, adaptive; 7 palette flashes in the windshield only; 8 everything, screenshots.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Esc aborts a run. Results: timedemo.log, d1err1..8.log, shot*.bmp.
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run 1: warm-up, everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (1 of 8): warm-up, everything ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err1.log >nul
echo run 2: everything (trims must save 300 texels) (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 8): everything (trims must save 300 texels) ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err2.log >nul
echo run 3: everything, wall-path stage timings (-nvdensity 0.35 -nvfaceprof)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 8): everything, wall-path stage timings ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvfaceprof
copy d1err.log d1err3.log >nul
echo run 4: wall and robot CPU only, nothing sent to the card (-nvdensity 0.35 -nvnosubmit -nvfaceprof)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 8): wall and robot CPU only, nothing sent to the card ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvnosubmit -nvfaceprof
copy d1err.log d1err4.log >nul
echo run 5: play density, fixed (-nvdensity 0.5)>> timedemo.log
echo QuadPyro Descent NV1 (5 of 8): play density, fixed ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.5
copy d1err.log d1err5.log >nul
echo run 6: play density, adaptive (-nvdensity 0.5 -nvadaptive)>> timedemo.log
echo QuadPyro Descent NV1 (6 of 8): play density, adaptive ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.5 -nvadaptive
copy d1err.log d1err6.log >nul
echo run 7: palette flashes in the windshield only (-nvdensity 0.35 -nv2dflashwin)>> timedemo.log
echo QuadPyro Descent NV1 (7 of 8): palette flashes in the windshield only ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nv2dflashwin
copy d1err.log d1err7.log >nul
echo run 8: everything, screenshots (-nvdensity 0.35 -nvshot 300,650,1000,1175)>> timedemo.log
echo QuadPyro Descent NV1 (8 of 8): everything, screenshots ...
start /w quadpyro.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvshot 300,650,1000,1175
copy d1err.log d1err8.log >nul
echo Done. timedemo.log has one line per run; d1err1..8.log hold the notes; shot*.bmp the screenshots.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
