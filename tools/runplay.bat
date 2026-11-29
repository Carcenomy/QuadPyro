@echo off
rem QuadPyro Descent on the NV1: PLAY it. Keyboard (Parallax's own keys: arrows / keypad turn, A Z
rem forward back, Ctrl fires primary, Space secondary, F1 help, Esc menu), digital sound effects through
rem DirectSound, music through the Windows MIDI mapper (the NV1 wavetable), mouse and joystick through
rem DirectInput: pick Mouse or Joystick in Options / Controls (the calibration step can be skipped through).
rem Title screens, menus and briefings shown. -nomusic / -nosound / -nomouse / -nojoystick turn parts off.
rem Needs the NV1 as the Win95 display, a 640x480x16 desktop, and DESCENT.HOG and DESCENT.PIG here.
rem Notes go to d1err.log (please send it back with anything odd you saw). Quit from the game menu.
rem Extra arguments go to the game (runplayn.bat: no sound; runplayx.bat: -nvexpandtime).
rem Win95 COMMAND.COM: no ( ) blocks.
if not exist DESCENT.HOG goto nodata
if not exist DESCENT.PIG goto nodata
start /w quadpyro.exe %1 %2 %3 %4
echo Done. d1err.log has the notes.
pause
goto end
:nodata
echo DESCENT.HOG and DESCENT.PIG must be copied into this folder first.
pause
:end
