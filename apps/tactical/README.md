# Native TACTICAL (apps/tactical)

A native ARM replacement for UFO: Enemy Unknown's `UFO2EXE\TACTICAL.EXE`
(the battle), built as an EZ application like the native GEOSCAPE
(`apps/geoscape`), whose platform, resources, fonts, sound and music it
shares. The original's code is the model; OpenXcom is a reference where the
original's logic is not yet read.

Installing: keep the original `UFO2EXE\TACTICAL.EXE` as
`UFO2EXE\TACTICAL.ORG` (its tables are read from it at run time, nothing of
the game is in this repository) and put the built `TACTICAL.EXE` in its
place. `UFOEXE\GEOSCAPE.ORG` (kept for the native GEOSCAPE) is read too, for
the fonts' metrics.

Until the battle is done, a campaign's battles need the original
`TACTICAL.EXE`: this one does not yet write the battle's results for
GEOSCAPE.

## TODO

- [ ] To check on the device: a new battle's map built as the original's
  0x31360 builds it from `MISSDAT\GEODATA.DAT` and `MISSION.DAT`
  (tc_map.c): the terrain sets (BLANKS, the terrain's, the craft's and the
  UFO's, their MCDs' dead and altered numbers moved past the sets before),
  the terrain's blocks (`MAPS\name##.MAP` on the lowest levels), an X-COM
  base's and an alien base's (Cydonia's) corridors as the original writes
  them, the craft and the UFO placed.
- [ ] To check on the device: the battlescape drawn as the original's
  0x3ef00 / 0x3f590 draw it (tc_draw.c): 29 x 29 tiles about the camera,
  the levels up to the one viewed, each tile's four parts with their
  animation (a UFO door at its first frame) and level, the north wall cut
  where the tile has a west wall, BLANKS outside the map on the lowest
  level, the shaded pictures (0x14b38); `MOC1.LBM`'s palette; `ICONS.PCK`
  over the map.
- [ ] To check on the device: the controls (tc_panel.c): the map's cursor
  as the original's 0x3ee40 / 0x3f590 (CURSOR.PCK, its frames below the
  level viewed and over a unit); the panel's buttons by the original's
  boxes (0x72da0): the levels shown (one / all, its number), the view on
  the unit, kneel / stand (4 / 8 time units, those kept), the next unit,
  done and the next, the level viewed up / down, the time units kept
  (the button reversed); the unit's name, rank, time units, energy,
  health (stun), morale (0x1f100); a left click on one of X-COM's units
  chooses it, a right click turns the chosen one to the cursor (a time
  unit an eighth).
- [ ] The camera also moves with the arrow keys and the mouse at the
  screen's edges, the levels with Page Up / Page Down, Esc ends; the
  original's own scrolling (0x2a800) not yet.
- [ ] The animation's frame turns every 100 ms here; the original turns it
  at each pass of its loop, which waits for nothing.
- [ ] To check on the device: the units and items of a new battle
  (tc_units.c): `MISSDAT\OBPOSREF.DAT`, `UNIPOS.DAT`, `UNIREF.DAT` (a big
  unit's four places one unit), the units' pictures (`UNITS\name.PCK`),
  the routes (`ROUTES\name.RMP`: a craft's, a UFO's, a terrain block's
  where nothing landed) and the units still to place put on their nodes
  (0x33130); the units drawn as the original's 0x45fc0 draws each kind
  (soldiers, sectoids, mutons, snakemen, floaters, ethereals, chryssalids,
  celatids, silacoids, tanks, reapers, sectopods, cyberdiscs, civilians,
  zombies) with their hands' items (`HANDOB.PCK`) in the facing's order;
  the items on the ground (`FLOOROB.PCK`); the chosen unit's arrow.
- [ ] To check on the device: the light (0x2efe0, 0x2edd0): the sky's by
  the mission (MISSION.DAT 0x4a through 0x7343c), 4 darker below a floor,
  the light sources (MCD 0x3a) and X-COM's units lighting around them;
  the view on the first X-COM unit.
- [ ] To check on the device: sight (tc_sight.c) as the original's 0x48230:
  each X-COM unit's at the start, the chosen unit's when chosen, turned
  or kneeling; the tiles seen (the rest black), the walls seen from their
  side, the aliens seen (only those drawn) and the red buttons of those
  the chosen unit sees (a click: the view on it), the items on the ground
  seen; at the start an X-COM base all seen, else the craft's blocks.
- [ ] A unit seen when its tile is seen by the unit looking (and in the
  dark within 9): the original's line to it through the voxels (0x455f0)
  comes with shooting.
- [ ] The aliens' weapons (0x33410) not yet given: they stand empty-handed
  unless UNIREF.DAT has them.
- [ ] Not yet of the panel: the messages (not enough time units ...,
  0x72410), the buttons' pressed look, the end of the turn, the map, the
  inventory, the unit's up / down, the hands' items and their buttons, the
  unit's statistics, the options, abort; the aliens seen (0x35ff0); the
  time units kept for a psionic / other kind (UNIREF 0x75).
- [ ] Not yet: smoke and fire, the hit's animation, the doors' opening,
  the walk (the left click elsewhere, 0x38820), the turns, the soldiers' actions, the aliens' AI, the saved battle
  (`GAME_n\MAP.DAT` ...), the battle's end and its results for GEOSCAPE,
  sound and music.
