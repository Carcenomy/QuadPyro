@echo off
rem QuadPyro software baseline on Wub: the level 1 end sequence as a timedemo (GDI stand-in renderer).
rem Needs DESCENT.HOG and DESCENT.PIG (the user's own Descent 1.5 data) in this folder; never on git.
rem 640x480x16 desktop, network quiet. Results: results\<COMPUTERNAME>\quadpyro_bench_<WxH>_<stamp>.log
rem Each size runs twice (the first run warms the disk cache). Esc aborts a run.
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo QuadPyro bench 320x200 (1 of 2) ...
start /w quadpyro.exe -bench -size 320x200
echo QuadPyro bench 320x200 (2 of 2) ...
start /w quadpyro.exe -bench -size 320x200
echo QuadPyro bench 640x480 (1 of 2) ...
start /w quadpyro.exe -bench -size 640x480
echo QuadPyro bench 640x480 (2 of 2) ...
start /w quadpyro.exe -bench -size 640x480
echo Done. Results in the results folder next to this file.
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
