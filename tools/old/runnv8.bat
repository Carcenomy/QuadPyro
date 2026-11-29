@echo off
rem nv8test: can the NV1 draw 8-bit indexed (palette) textures on an 8 bpp desktop, and how fast?
rem Win95 changes colour depth only with a restart, so: set the desktop to 640x480, 256 colours
rem (Display Properties, restart), then run this. Run 1 (8 bpp): patterns A and B (6 s each), then
rem timings (the last few frames are noise textures on purpose). Run 2 (16 bpp reference) only works
rem from a 16-bit desktop and reports "unsupported" from an 8-bit one; that is expected.
rem Expected pattern: black background; top-left three small squares red, green, blue; top: 8 bars left
rem to right red, green, blue, white, yellow, cyan, magenta, grey; middle: the same bars wider; bottom: a
rem grey ramp, dark to light. Please note what patterns A and B actually look like.
rem Results: nv8test.log. Esc aborts. Win95 COMMAND.COM: no ( ) blocks.
echo nv8test (1 of 2): 8 bpp (desktop must already be 256 colours), watch patterns A and B ...
start /w nv8test.exe
echo nv8test (2 of 2): 16 bpp reference (only from a 16-bit desktop) ...
start /w nv8test.exe 16
echo Done. Results in nv8test.log - please also note what patterns A and B looked like.
pause
