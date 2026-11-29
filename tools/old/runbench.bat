@echo off
rem QuadPyro software baseline on Wub: the level 1 end sequence as a timedemo (software renderer).
rem Needs DESCENT.HOG and DESCENT.PIG (the user's own Descent 1.5 data) in this folder; never on git.
rem Network quiet. Results: results\<COMPUTERNAME>\quadpyro_bench_<WxH>_<stamp>.log; ddraw.log = last run.
rem DirectDraw fullscreen (8-bit palettised) twice per size (the first warms the disk cache), then one
rem GDI run per size for comparison (-gdi). Each log's first line names the present path used.
rem Esc aborts a run. Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo QuadPyro bench 320x200 DirectDraw (1 of 2) ...
start /w quadpyro.exe -bench -size 320x200
echo QuadPyro bench 320x200 DirectDraw (2 of 2) ...
start /w quadpyro.exe -bench -size 320x200
echo QuadPyro bench 640x480 DirectDraw (1 of 2) ...
start /w quadpyro.exe -bench -size 640x480
echo QuadPyro bench 640x480 DirectDraw (2 of 2) ...
start /w quadpyro.exe -bench -size 640x480
echo QuadPyro bench 320x200 GDI ...
start /w quadpyro.exe -bench -size 320x200 -gdi
echo QuadPyro bench 640x480 GDI ...
start /w quadpyro.exe -bench -size 640x480 -gdi
echo Done. Results in the results folder next to this file.
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
