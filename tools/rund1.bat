@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe): Parallax's own game code, the stock DESCENT.DEM
rem (Destination Saturn 1.4a, level 10) played through NEWDEMO as a timedemo: one recorded frame per
rem rendered frame, raw numbers at the end.
rem STAGE 2: mine walls as textured NV1 patches (lit per vertex by Parallax's lighting); robots,
rem pickups and weapon fire still flat-shaded; no cockpit/HUD yet (bottom third black in cockpit view).
rem Runs: 1 warm-up, then textured (levels rounded up), levels rounded to nearest, all face work with
rem nothing sent to the card (CPU cost alone), then stage 1 flat shading for comparison. Each line in timedemo.log says which (renderer=, and the run notes).
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. Title screens show for a few seconds first. Esc aborts a run.
rem Results: timedemo.log (one line per run), d1err*.log (notes per run).
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo QuadPyro Descent NV1 (1 of 5): warm-up, textured ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM
copy d1err.log d1err1.log >nul
echo run 2: textured, level rule up (-nvlevel 1.0)>> timedemo.log
echo QuadPyro Descent NV1 (2 of 5): textured, levels rounded up ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvlevel 1.0
copy d1err.log d1err2.log >nul
echo run 3: textured, levels rounded to nearest (-nvlevel 0.71)>> timedemo.log
echo QuadPyro Descent NV1 (3 of 5): textured, levels rounded to nearest ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvlevel 0.71
copy d1err.log d1err3.log >nul
echo run 4: face work only, nothing sent to the card (-nvnosubmit; walls not drawn)>> timedemo.log
echo QuadPyro Descent NV1 (4 of 5): face work only, walls not drawn ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvnosubmit
copy d1err.log d1err4.log >nul
echo run 5: flat shading, stage 1 (-nvflat)>> timedemo.log
echo QuadPyro Descent NV1 (5 of 5): flat shading (stage 1) ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvflat
copy d1err.log d1err5.log >nul
echo Done. timedemo.log has one line per run; d1err1..5.log hold the notes.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
