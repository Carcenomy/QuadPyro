@echo off
rem QuadPyro on the NV1 (qpnv1.exe, native renderer): the level 1 end sequence as a timedemo.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG / DESCENT.PIG in this folder.
rem Network quiet. Results: results\<COMPUTERNAME>\quadpyro_nv1_<stamp>.log (nv1single for -single).
rem Runs: default twice (the first warms the disk cache; walls lit while streaming),
rem then with deferred submission off (-noqueue: idle while each flip is pending, the old way),
rem then EXPERIMENTAL triple buffering (-triple), last so the other logs are safe if it misbehaves.
rem (-single exists for raw card speed but draws in view: not for watching.)
rem Esc aborts a run. Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
echo QuadPyro NV1 (1 of 4): default, warm-up ...
start /w qpnv1.exe -nv1 -bench
echo QuadPyro NV1 (2 of 4): default ...
start /w qpnv1.exe -nv1 -bench
echo QuadPyro NV1 (3 of 4): -noqueue ...
start /w qpnv1.exe -nv1 -bench -noqueue
echo QuadPyro NV1 (4 of 4): -triple (experimental: watch for flicker, garbage or a frozen picture) ...
start /w qpnv1.exe -nv1 -bench -triple
echo Done. Results in the results folder next to this file; quadpyro.log has device init details.
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
