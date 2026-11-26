@echo off
rem QuadPyro Descent on the NV1 (d1nv1.exe): Parallax's own game code, the stock DESCENT.DEM
rem (Destination Saturn 1.4a, level 10) played through NEWDEMO as a timedemo: one recorded frame per
rem rendered frame, raw numbers at the end.
rem STAGE: flat-shaded geometry only (no textures, no cockpit/HUD yet). The numbers are the cost of
rem Parallax's game + 3D lib on the P200 plus solid triangles on the NV1, not the final renderer.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG, DESCENT.PIG and
rem DESCENT.DEM in this folder. The title screens show for a few seconds first (drawn off-screen:
rem the screen stays as it is until the demo starts). Esc aborts.
rem Results: timedemo.log (one line per run), d1err.log (notes / crash report, last run).
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo QuadPyro Descent NV1 (1 of 2): warm-up ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -errlog
copy d1err.log d1err1.log >nul
echo QuadPyro Descent NV1 (2 of 2) ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -errlog
echo Done. timedemo.log has one line per run; d1err.log / d1err1.log hold the notes.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
