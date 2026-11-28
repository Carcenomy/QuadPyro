@echo off
rem nv8test: can the NV1 draw 8-bit indexed (palette) textures on an 8 bpp desktop, and how fast?
rem Run 1 switches the desktop to 640x480x8 for a few seconds: two test patterns (6 s each), then timings.
rem Run 2 is the 16 bpp reference (RGB555, what QuadPyro uses now). The desktop mode is restored after each.
rem Expected pattern: black background; top-left three small squares red, green, blue; top: 8 bars left
rem to right red, green, blue, white, yellow, cyan, magenta, grey; middle: the same bars wider; bottom: a
rem grey ramp, dark to light. Please note what each pattern (A, B in run 1) actually looks like.
rem Results: nv8test.log. Esc aborts. Win95 COMMAND.COM: no ( ) blocks.
echo nv8test (1 of 2): 8 bpp, watch patterns A and B ...
start /w nv8test.exe
echo nv8test (2 of 2): 16 bpp reference ...
start /w nv8test.exe 16
echo Done. Results in nv8test.log - please also note what patterns A and B looked like.
pause
