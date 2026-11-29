# DESCENT.SOW model list (user's review in the viewer, 2026-11-29)

Render-only changes baked into DESCENT.SOW (tools/descent_sow.txt, tools/py/sowbake.py). Model numbers
are the PIG's polygon model indices as the viewer shows them. "Hex and curve": a triangular barrel is
cut to six sides first, then rounded. Low-res models (Parallax's LOD stand-ins) are left alone.
Cost check: the SOW on and off (-nvnosow) on the same demo.

| Model | What | Work |
|---|---|---|
| 0 | robot: two triangular barrels, low | hex and curve |
| 1 | low-res of 0 | leave |
| 2 | no round parts | leave |
| 3 | three round barrels | curve |
| 4 | low-res of 3 | leave |
| 5 | two round barrels | curve |
| 6 | low-res of 5 | leave |
| 7 | two triangular barrels | hex and curve |
| 8 | low-res of 7 | leave |
| 9 | low-res of 10 | leave |
| 10 | (low-res of a later one?) diamond pod underneath | could be round |
| 11 | as 0 | hex and curve |
| 12 | as 1 | leave |
| 13 | no weapons | leave |
| 14 | one triangular barrel | hex and curve |
| 15 | low-res of 14 | leave |
| 16 | two pentagonal barrels | curve |
| 17 | low-res of 16 | leave |
| 18 | two diamond barrels (not seen in game) | curve |
| 19 | one pentagonal barrel | curve |
| 20 | as 19 | curve |
| 21 | a red prism (unknown) | ? |
| 22 | one diamond barrel | curve |
| 23 | low-res of 22 | leave |
| 24 | boss: barrels are part of limbs | maybe curve body top, arm sides |
| 25 | as 0 | hex and curve |
| 26 | as 1 | leave |
| 27 | as 24 | as 24 |
| 28 | low-res, no barrels | leave |
| 29 | low-res, no barrels | leave |
| 30 | hexagonal gun underneath | curve |
| 31 | low-res of 30 | leave |
| 32 | as 0 | hex and curve |
| 33 | low-res of 32 | leave |
| 34 | no weapons | leave |
| 35 | low-res of 34 | leave |
| 36 | two triangular barrels low (hex and curve); two upper ones blend into the body | lower pair only |
| 37 | low-res of 36 | leave |
| 38 | final boss: two triangular barrels high | hex and curve |
| 39 | reactor | curve the cylindrical surfaces |
| 40 | blown reactor | as 39, keep the damage |
| 41 | tunnel exit | leave |
| 42 | blown tunnel exit | leave |
| 43 | Pyro-GX | four wing barrels round; winglet pods; engine nacelles (seen in tunnels and deaths) |
| 44 | low-res Pyro | leave |
| 45 | mid-res Pyro | leave |
| 46-77 | laser shots and missiles | curve freely, smooth |

## First viewer pass (build 165511, user, 2026-11-29)

- 0: great. 7: great. 38 (end boss) cannons: great. Missiles: great.
- 3: drop the cones on its pointy feet (don't match the body).
- 5: give it black muzzles too.
- 10: the cannon-front texture (8-barrel rotary) is skewed; the lower two barrels each side clip off. 30 does the same texture better (slightly crushed vertically): use 30 as the reference for 10.
- 22, 36: not rounded yet.
- 43 Pyro: cones on the wing missiles only right from the front. (Pyro taken out of the SOW in 171251 until split sides work.)
- 70, 77 Mega Missile: missed so far.
