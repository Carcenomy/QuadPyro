@echo off
rem QuadPyro model viewer on the NV1: Descent's polygon models drawn by the game's own path.
rem Starts on the Pyro-GX (model 43). Keys: arrows / Q E turn, + - zoom, PgUp PgDn model, Home ship,
rem R reset, Space spin, I C/asm interpreter, F robot fast path, Esc quit. Needs DESCENT.HOG and
rem DESCENT.PIG in this folder and a 640x480x16 desktop. Notes: d1err.log.
if not exist DESCENT.PIG goto nodata
start /w quadpyro.exe -nosound -nomusic -qpview 43
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
