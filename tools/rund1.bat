@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe): Parallax's own game code, the stock DESCENT.DEM
rem (Destination Saturn 1.4a, level 10) played through NEWDEMO as a timedemo: one recorded frame per
rem rendered frame, raw numbers at the end.
rem STAGE 2: mine walls as textured NV1 patches (lit per vertex by Parallax's lighting); robots,
rem pickups and weapon fire still flat-shaded; no cockpit/HUD yet (bottom third black in cockpit view).
rem Runs: 1 warm-up; then texture density (texels per screen pixel) 0.5 (Descent's 320x200 detail),
rem 0.4 and 0.35; then all wall work with nothing sent to the card (CPU cost alone).
rem Each line in timedemo.log is preceded by a line saying which run it is.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Title screens show for a few seconds first. Esc aborts a run.
rem Results: timedemo.log (one line per run), d1err*.log (notes per run).
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run 1: warm-up, textured, density 0.5>> timedemo.log
echo QuadPyro Descent NV1 (1 of 5): warm-up ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM
copy d1err.log d1err1.log >nul
echo run 2: textured, density 0.5 (-nvdensity 0.5)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 5): textured, density 0.5 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.5
copy d1err.log d1err2.log >nul
echo run 3: textured, density 0.4 (-nvdensity 0.4)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 5): textured, density 0.4 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.4
copy d1err.log d1err3.log >nul
echo run 4: textured, density 0.35 (-nvdensity 0.35)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 5): textured, density 0.35 ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
copy d1err.log d1err4.log >nul
echo run 5: wall work only, nothing sent to the card (-nvnosubmit; walls not drawn)>> timedemo.log
echo QuadPyro Descent NV1 (5 of 5): wall work only, walls not drawn ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvnosubmit
copy d1err.log d1err5.log >nul
echo Done. timedemo.log has one line per run; d1err1..5.log hold the notes.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
