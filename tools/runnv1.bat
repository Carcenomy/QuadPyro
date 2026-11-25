@echo off
rem QuadPyro on the NV1 (qpnv1.exe, native renderer): the level 1 end sequence as a timedemo.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG / DESCENT.PIG in this folder.
rem Network quiet. Results: results\<COMPUTERNAME>\quadpyro_nv1_<stamp>.log (nv1single for -single).
rem Runs: default twice (the first warms the disk cache), level light only (-staticlight), flat wall
rem panels (-nocurves), single-buffered (-single: no flip wait, tears; raw card speed).
rem Esc aborts a run. Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo QuadPyro NV1 (1 of 5): default, warm-up ...
start /w qpnv1.exe -nv1 -bench
echo QuadPyro NV1 (2 of 5): default ...
start /w qpnv1.exe -nv1 -bench
echo QuadPyro NV1 (3 of 5): -staticlight ...
start /w qpnv1.exe -nv1 -bench -staticlight
echo QuadPyro NV1 (4 of 5): -nocurves ...
start /w qpnv1.exe -nv1 -bench -nocurves
echo QuadPyro NV1 (5 of 5): -single ...
start /w qpnv1.exe -nv1 -bench -single
echo Done. Results in the results folder next to this file; quadpyro.log has device init details.
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
