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

See `docs\formats.md` for verified formats and the scene's data, `docs\plan.md` for the plan.
