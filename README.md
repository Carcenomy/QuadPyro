# QuadPyro

The Descent 1 level 1 exit sequence (tunnel fly-out, terrain, planet, exit explosion) rebuilt
for the NV1 (Diamond Edge 3D, Win95 machine "Wub"): a self-contained scene player that reads
the user's own DESCENT.HOG / DESCENT.PIG and plays the sequence along its scripted path.
Sibling of quadbuild; meant to end up in the FirstWave NV1 test suite.

- Source of truth: the original Parallax source, `..\refs\descent`. D1X-Rebirth is a cross-check.
- Licence: code derived from the Parallax source is under its non-commercial licence
  (no revenue, keep Parallax's notice in derived files).
- Game data (HOG/PIG) is the user's, never committed or distributed. Local copy: `..\refs\descent-data`.
- Toolchain: VC6 via `tools\env.bat` (same as quadbuild; never name a script link.bat).
  Python 3.12 (user install) for probe scripts only: `python -I tools\py\<script>.py <file>`.

## Game files

Put your own Descent 1.4 or 1.5 (registered) `DESCENT.HOG` and `DESCENT.PIG` next to `QUADPYRO.EXE` (built as `out\d1nv1.exe`; `tools\stage.bat` names it).
If either is missing, the game says so in a message box and stops.

`DESCENT.SOW` holds QuadPyro's render-only model changes (rounded barrels, muzzles, missile noses;
list in `tools\descent_sow.txt`). It is derived from the PIG, so it is never distributed: the game
bakes it on its first start (about 3 s on a P200) and again whenever its format changes.
`out\makesow.exe` (not shipped) does the same by hand (`makesow GAME_FOLDER`). The C baker (`src\sowbake.c`) and the
Python reference (`tools\py\sowbake.py`) write identical files; `tools\stage.bat` checks.

Every command-line option, the timedemo runs we used on Wub and what the log lines mean are in
`docs\README.TXT` (shipped as README.TXT).

See `docs\formats.md` for verified formats and the scene's data, `docs\plan.md` for the plan.
