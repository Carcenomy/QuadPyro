@echo off
rem QuadPyro play, with NO SOUND (is DirectSound mixing costing frame time?).
rem Fly the same L1 route as a plain runplay.bat; the notes are kept as d1err_nosound.log.
call runplay.bat -nosound
copy /y d1err.log d1err_nosound.log >nul
echo Kept as d1err_nosound.log.
