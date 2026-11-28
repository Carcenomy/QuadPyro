@echo off
rem QuadPyro play, with -nvexpandtime: every patch's texels are first worked out into RAM and timed (expand_ms in qpprof2), so frames run SLOWER; the timing is the point.
rem Fly the same L1 route as a plain runplay.bat; the notes are kept as d1err_expand.log.
call runplay.bat -nvexpandtime
copy /y d1err.log d1err_expand.log >nul
echo Kept as d1err_expand.log.
