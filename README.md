# QuadPyro

Parallax Software's **Descent** (1.5), ported to Windows 95 and drawn by the **NVIDIA NV1**
(Diamond Edge 3D) with the card's own primitive: the quadratic texture patch. This gives the game
a superpower Parallax never had - the curve. Mine walls bend where Descent's rooms are round,
robots' gun barrels and missile noses are rounded, and outdoor surfaces are curved.

Gameplay is Parallax's code, unchanged in what it computes (fixed-point maths bit-exact against the
original Watcom build). The picture, the platform under it (Win95, DirectSound, DirectInput,
Winsock IPX) and the sound back end are new. Network games over IPX play against DOS Descent 1.5.

System requirements:
- A fast Pentium CPU.
- Windows 95 with DirectX 5.0 or better.
- 32MB RAM or more recommended.
- An NVIDIA NV1 card with 2MB framebuffer, and its Windows 95 driver. Only driver 4.02.244 has
  been tested; others may work.
- The Windows desktop set to 640x480 in 16-bit colour before starting the game.
- For music: the Windows MIDI mapper pointed at the NV1's wavetable (or any MIDI synth).

All development was tested against a Pentium 200MMX on 430VX with 32MB RAM and a Diamond Edge 3D
2200, using NV1's video and audio hardware. Please send reports if you get better than 25fps on an
Edge 3D 3400XL!

## Playing

1. Get `QUADPYRO.EXE` from the [latest release](https://github.com/Carcenomy/QuadPyro/releases/latest)
   (or build it: below), and put it in a folder you can write to: the game saves its files there.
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

## Relative Performance

If you have an NV1, you can more or less see where this is going. It's not going to set any speed
records and definitely isn't as fast as the Descent 1 3dfx Voodoo patch (code by Stefan Wiegand,
published by the Descent Network Team in 1998), but average frame rates are over 20fps.

The game runs at 640x480x16, so 2MB framebuffer on the NV1 will be required: Edge 3D 2120 owners
be aware (a stock 2120 has 1MB and needs its second meg, which makes it a 2200).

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
Diamond Multimedia for the Edge 3D, Microsoft for Windows 95 and DirectX, the D1X-Rebirth team
for a second pair of eyes, and Toastee0 for [Ascent](https://github.com/Toastee0/ascent), whose NV1
programming notes and test runs on Wub showed us what the real chip does (no Ascent code is used). Wub, our best little buddy, who made this even remotely possible.
And TAPE_WORM: without you, brother, this odyssey wouldn't have happened either.
