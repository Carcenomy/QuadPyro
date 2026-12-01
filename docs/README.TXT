QuadPyro
========

Parallax Software's Descent (1.5), ported to Windows 95 and drawn by the
NVIDIA NV1 (Diamond Edge 3D) with the card's own curved patches.

You need
--------
- Windows 95 with DirectX 5 or better, and an NV1 card (2MB) with its
  driver (only 4.02.244 tested), desktop at 640x480 in 16-bit colour.
- A folder you can write to: the game saves DESCENT.SOW, its log and the
  pilot files beside QUADPYRO.EXE.
- For music: the MIDI mapper pointed at the NV1 wavetable (or any synth).
- Your own Descent 1.4 or 1.5 (registered) game files, from your Descent
  folder (CD install or a digital copy). Copy these three here:
      DESCENT.HOG   levels, sounds, palettes   } the game will not start
      DESCENT.PIG   textures and models        } without these two
      DESCENT.DEM   the demo: the main menu plays it when left alone,
                    and it is the stock timedemo for benchmarking.
                    Without it the menu just sits there, music looping.
  QuadPyro does not include them.

Files
-----
QUADPYRO.EXE  The game. Parallax's keys and menus.
README.TXT    This file.

Files the game writes here: DESCENT.SOW (its rounded barrels, muzzles and
missile noses, worked out from your DESCENT.PIG the first time it starts:
a few seconds), d1err.log (notes, for bug reports), timedemo.log (one
line per timedemo), and Descent's own player and config files.

Playing
-------
Default controls (new pilots; change them in Options / Controls):
  W / S                 accelerate / reverse
  A / D                 slide left / right
  Space / C             slide up / down
  Q / E                 bank left / right
  arrows or keypad      pitch and turn (keypad 1 3 7 9 - + slide/bank too)
  mouse                 pitch and turn
  left mouse, Ctrl      fire primary
  right mouse           fire secondary
  F  flare   B  bomb   R  rear view   Tab  automap   Alt  slide (hold)
  1-5 / 6-0             pick primary / secondary weapon
  F1 help   Esc menu   F5 record a demo (F5 again stops; name it, e.g.
                       ROUTE1, and it lands here as ROUTE1.DEM)
A joystick works too: pick it in Options / Controls. Sound effects go
through DirectSound, music through the Windows MIDI mapper.

Network games: IPX only, as with DOS Descent 1.5, which QuadPyro plays
against (tested: QuadPyro joining a DOS Descent 1.5 game). Install
Win95's "IPX/SPX-compatible Protocol" (Control Panel, Network) and give
every machine the same frame type (its Advanced tab). The IPX address is
the first "qpipx:" line in d1err.log.

Modem and serial games: NOT SUPPORTED, untested. Parallax's source release
left out the serial library, so the menus are there but nothing is
behind them.

Options
-------
Typed after the name: QUADPYRO -nomusic -nvprof

Parallax's own (all still work), most useful:
  -nosound -nomusic       no sound effects / no music
  -notitles               skip the title screens
  -nonetwork              no IPX
  -socket N               IPX socket 0x5100 + N
  -noserial               no modem / serial games

Play and input:
  -nomouse -nojoystick    leave that device alone
  -qpnosfx                music on, sound effects off
  -qpmidipoll             music player on the old 5 ms poll
  -qpnotitle              skip QuadPyro's title card

Picture (the NV1 renderer):
  -nvdensity D            texels per screen pixel (play: 0.5, adaptive)
  -nvdensitylow D         the adaptive floor (0.35)
  -nvfixeddensity         no adaptive density in play
  -nvadaptive             adaptive density in a timedemo too
  -nvcurvedeg A           mine sides that turn less than A degrees
                          from panel to panel are drawn curved (30)
  -nvflatwalls            no curved mine sides
  -nvflattris             curve only planar sides (non-planar ones stay as two flat triangles)
  -nvflatterrain          exit sequence: terrain flat, as Parallax drew it
  -nvnosow                models as Parallax drew them (no DESCENT.SOW)
  -nvmodelflat [N|all]    models under N px (24) drawn flat-shaded
  -nvmodelsmall [8|16|32] model textures cut to that size (16)
  -nvnosprite             no sprites (explosions, powerups)
  -nv2doff                no cockpit / HUD layer
  -nv2dflashwin           palette flashes in the windshield only
  -nvflat                 walls as flat fans (the first port stage)
  -nvobjflat              models flat (no textured patches)

Timing and testing (results in timedemo.log and d1err.log):
  -timedemo FILE.DEM      play a recorded demo as fast as the card
                          goes, then quit; one line to timedemo.log
  -nvprof                 the 2-second profile lines during a timedemo
  -nvshot N,N,...         save those frames as shotNNNNN.bmp
  -nvdump N               frame N of a timedemo as nvframe.bmp
  -nvnodropshot           no automatic shots of dropped pieces
  -nvfaceprof             wall-path stage timings
  -nvnosubmit             all the work, nothing sent to the card (CPU
                          cost alone)
  -nvexpandtime           time the texel loops into RAM (slower on
                          purpose: expand_ms in qpprof2)
  -qpendlevel             straight into level 1's exit sequence
  -qpview [M]             model viewer, on model M (0; 43 is the Pyro)
                          keys: arrows / Q E turn, + - zoom, PgUp PgDn
                          model, Home ship, R reset, Space spin,
                          I C/asm interpreter, F robot fast path, Esc
  -qpviewspin -qpviewdist X -qpviewpitch D -qpviewheading D
                          viewer: spin, distance x X, angles in degrees

Developers' switches (A/B tests, mostly no longer useful):
  -nvobjslow -nvslowgrid -nvinterpasm -nvocc -nvnewloops -nvlooptest
  -nv2dnew -nv2dnosend -nv2dopaque -nv2dmap F -nvtrimtex T -nvwaste W
  -nvlevel L -nvdepth R

The test runs we used on Wub
----------------------------
Stock demo (DESCENT.DEM from your Descent folder, the benchmark):
  QUADPYRO -nosound -nomusic -timedemo DESCENT.DEM -nvdensity 0.35
  ... -nvfaceprof              wall-path timings
  ... -nvnosubmit -nvfaceprof  CPU only
  ... -nvdensity 0.5 -nvadaptive
  ... -nvshot 300,650,1000,1175
Your own route (recorded with F5, e.g. ROUTE1.DEM):
  QUADPYRO -timedemo ROUTE1.DEM -nvprof -nvdensity 0.5          (sound)
  QUADPYRO -nosound -nomusic -timedemo ROUTE1.DEM -nvprof -nvdensity 0.5
  then add one switch to compare, e.g. -nvexpandtime, -nvnosow,
  -nvmodelflat all, -nvmodelsmall 8, -nv2doff, -qpnosfx.
Run each twice: the first run also warms the disk cache. Copy d1err.log
away between runs; timedemo.log keeps adding lines.

What the logs say
-----------------
timedemo.log, a line per run: frames, seconds, fps, frame-time spread
(frame_ms_p95, frame_ms_p99, hist_ms), and the renderer's raw counts.
d1err.log, every ~2 seconds of flight (per-frame averages):
  qpprof   fps, worst frame, walls+models / 2D layer / draw-call time,
           texels, patches, robots
  qpprof2  game / pre-render / render / flip / sound split, card FIFO
  qpprof3  input to screen latency
  qpprof4  where robot time goes (Parallax's model code, ours, sending)
  qpdrop   anything meant to be drawn that was not
  qpmidi   music player wakes
Raw numbers only: nothing is averaged across runs.

Licence
-------
Descent's source code is Parallax Software's, released for non-commercial
use only. QuadPyro is free and must stay free. The game data is
Interplay's: bring your own.
