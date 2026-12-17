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
- [ ] The camera: arrow keys, the mouse at the screen's edges, Page Up /
  Page Down for the levels, Esc to end; not yet the original's controls
  (its panel's buttons, its scrolling).
- [ ] The animation's frame turns every 100 ms here; the original turns it
  at each pass of its loop, which waits for nothing.
- [ ] Sight and light: every tile drawn seen and lit (the original's
  0x8dd54, 0x8dd5c, 0x8dd58 not yet made), so no night and no unseen
  black.
- [ ] Not yet: the routes (`ROUTES\*.RMP`, 0x32610 with its flag), the
  units (UNIPOS, UNIREF, their sprites), the items (OBPOSREF), smoke and
  fire, the doors' opening, the map's cursor, the panel's controls and
  its unit's figures, the turns, the soldiers' actions, the aliens, the
  saved battle (`GAME_n\MAP.DAT` ...), the battle's end and its results
  for GEOSCAPE, sound and music.
