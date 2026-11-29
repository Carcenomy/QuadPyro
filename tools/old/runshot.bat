@echo off
rem QuadPyro Descent: one textured DESCENT.DEM run on the NV1 that saves screenshots of frames 190 (death
rem view), 300, 1000 and 1300 as shot00190.bmp ... in this folder (GDI copy of the screen after the flip),
rem to compare with the simulator. Those frames stall briefly while saving. Needs a 640x480x16 desktop and
rem DESCENT.HOG, DESCENT.PIG, DESCENT.DEM here. Results: timedemo.log, d1err.log, shot*.bmp.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
if not exist DESCENT.DEM goto nodata
echo run shots: textured, screenshots of frames 190 300 1000 1300>> timedemo.log
echo QuadPyro Descent NV1: screenshot run ...
start /w d1nv1.exe -nosound -nomusic -timedemo DESCENT.DEM -nvshot 190,300,1000,1300
echo Done. shot*.bmp, timedemo.log and d1err.log are in this folder.
pause
goto end
:nodata
echo DESCENT.HOG, DESCENT.PIG and DESCENT.DEM must be copied into this folder first.
pause
:end
