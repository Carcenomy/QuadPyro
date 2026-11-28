@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe), stock DESCENT.DEM as a timedemo, density 0.35 throughout.
rem NEW: robots take a 4-corner fast path; flat walls build their patch grid from the projected corners;
rem the coverage scan is skipped when occlusion is off (same picture, less CPU). -nvfaceprof times each
rem stage of the wall path (fp_*_s fields); -nvnosubmit runs the wall and robot work without drawing it.
rem Runs: 1 warm-up, everything; 2 everything; 3 everything, wall-path stage timings; 4 wall and robot CPU only, nothing sent to the card; 5 old robot and wall paths, stage timings; 6 everything, screenshots.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Esc aborts a run. Results: timedemo.log, d1err1..6.log, shot*.bmp.
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run 1: warm-up, everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (1 of 6): warm-up, everything ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err1.log >nul
echo run 2: everything (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 6): everything ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err2.log >nul
echo run 3: everything, wall-path stage timings (-nvdensity 0.35 -nvfaceprof)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 6): everything, wall-path stage timings ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvfaceprof
copy d1err.log d1err3.log >nul
echo run 4: wall and robot CPU only, nothing sent to the card (-nvdensity 0.35 -nvnosubmit -nvfaceprof)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 6): wall and robot CPU only, nothing sent to the card ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvnosubmit -nvfaceprof
copy d1err.log d1err4.log >nul
echo run 5: old robot and wall paths, stage timings (-nvdensity 0.35 -nvobjslow -nvslowgrid -nvfaceprof)>> timedemo.log
echo QuadPyro Descent NV1 (5 of 6): old robot and wall paths, stage timings ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvobjslow -nvslowgrid -nvfaceprof
copy d1err.log d1err5.log >nul
echo run 6: everything, screenshots (-nvdensity 0.35 -nvshot 300,650,1000,1175)>> timedemo.log
echo QuadPyro Descent NV1 (6 of 6): everything, screenshots ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35 -nvshot 300,650,1000,1175
copy d1err.log d1err6.log >nul
echo Done. timedemo.log has one line per run; d1err1..6.log hold the notes; shot*.bmp the screenshots.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
