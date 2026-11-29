# QuadPyro

Parallax Software's **Descent** (1.5), ported to Windows 95 and drawn by the **NVIDIA NV1**
(Diamond Edge 3D) with the card's own primitive: the quadratic texture patch. Mine walls bend
where Descent's rooms are round, robots' gun barrels and missile noses are rounded, and the moon
surface at the end of level 1 is curved.

Gameplay is Parallax's code, unchanged in what it computes (fixed-point maths bit-exact against the
original Watcom build). The picture, the platform under it (Win95, DirectSound, DirectInput,
Winsock IPX) and the sound back end are new. Network games over IPX play against DOS Descent 1.5.

Runs on: a Win95 PC with an NV1 (Diamond Edge 3D) and its driver, desktop at 640x480 in 16-bit
colour. Developed and tested on a Pentium 200 MMX ("Wub").

## Playing

1. Get `QUADPYRO.EXE` (Releases, or build it: below).
2. Copy from your own Descent 1.4 or 1.5 (registered) folder, CD install or digital copy:
   - `DESCENT.HOG` and `DESCENT.PIG`: required (without either, the game says so and stops);
   - `DESCENT.DEM`: the demo the main menu plays when left alone, and the stock timedemo to
     benchmark against. Without it the menu just sits there with the music looping.

   QuadPyro includes no game data.
3. Run it. On first start it makes `DESCENT.SOW` (its model rounding, worked out from your PIG; a
   few seconds on a P200).

Default keys: **W / S** accelerate and reverse, **A / D** slide left and right, **Space / C** slide
up and down, **Q / E** bank, mouse or arrows to aim, left mouse or Ctrl fires primary, right mouse
fires secondary. Rebind in Options / Controls.

Multiplayer: **IPX only** (tested: QuadPyro joining a DOS Descent 1.5 game). **Modem and serial
are not supported**: Parallax's source release left out the serial library, so those menus have
nothing behind them.

Every key, option (Parallax's and ours), the network setup, the timedemo runs we used and what the
log lines mean: [`docs/README.TXT`](docs/README.TXT), shipped beside the exe as README.TXT.

## Building

Windows, with:

- Visual C++ 6.0 (`C:\VC6`), the DirectX 5 SDK and NVIDIA's NV1 SDK (NVLIB 1.50); paths in
  `tools\env.bat`.
- JWasm, for Parallax's assembly (3D library, fixed-point maths), which is built unchanged:
  `..\toolchains\jwasm\JWasm.exe`.
- Python 3 (build scripts and the reference model baker).
- Parallax's Descent 1.5 source release (1998), unpacked as `..\refs\descent`. The build copies
  it to `out\d1src` and applies `tools\d1patches.py` (every change, with its reason); the release
  itself is never edited and is not in this repository.
- Your Descent data in `..\refs\descent-data` (for the baker check in `stage.bat`).

```
python -I tools\d1port.py      compile (Parallax's code + ours) into out\d1obj
python -I tools\d1link.py      out\d1game.exe (simulator), out\d1nv1.exe (the NV1 game), out\makesow.exe
tools\stage.bat                out\release: QUADPYRO.EXE + README.TXT
```

`d1game.exe` runs the same code on any PC against a software simulation of the NV1 (handy for
screenshots: `-nvshot`).

## Where things are

- `src\d1\` the port: platform (`qpplat.c`, `qpcompat.h`), NV1 bridge (`qpnv.c`, `qpface.c`
  walls, `qpinterp.c` models, `qpover.c` cockpit and sprites, `qpterr.c` terrain), sound
  (`qpsound.c`), input (`qpinput.c`), IPX (`qpipx.c`), first start (`qpfirst.c`), title card,
  credits, model viewer, timedemo.
- `src\nvdev.c` the NV1 device (NVLIB objects, patch submission, the simulator).
- `src\sowbake.c` / `tools\py\sowbake.py` the model baker (C in the game, Python the reference;
  byte-identical output), driven by `tools\descent_sow.txt`.
- `src\*.c` (the others) the stand-alone exit-sequence player the project started as.
- `docs\` formats, plans and the model notes; `results\` raw Wub logs.

## Licence

Descent's source is Parallax Software's, released for non-commercial use. QuadPyro is a
derivative and is under the same terms as a whole: free, non-commercial, revenue-free. See
[`LICENSE`](LICENSE). The game data is Interplay's: bring your own.

## Credits

Port and NV1 renderer: Carcenomy and Claude (Anthropic). Testing: Carcenomy.
Thanks to Parallax Software for Descent and its source, Interplay, NVIDIA for the NV1 and its SDK,
Diamond Multimedia for the Edge 3D, Microsoft for Windows 95 and DirectX, and the D1X-Rebirth team
for a second pair of eyes. And Wub, our best little buddy, who made this even remotely possible.
And TAPE_WORM: without you, brother, this odyssey wouldn't have happened either.
