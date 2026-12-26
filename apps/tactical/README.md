# Native TACTICAL (apps/tactical)

A native ARM replacement for UFO: Enemy Unknown's `UFO2EXE\TACTICAL.EXE`
(the battle), built as an EZ application like the native GEOSCAPE
(`apps/geoscape`), whose platform, resources, fonts, sound and music it
shares. The original's code is the model; OpenXcom is a reference where the
original's logic is not yet read.

Installing: keep the original `UFO2EXE\TACTICAL.EXE` as
`UFO2EXE\TACTICAL.ORG` (its tables are read from it at run time, nothing of
the game is in this repository) and put the built `TACTICAL.EXE`
(`apps/compiled/games/ufo/UFO2EXE`) in its place. `UFOEXE\GEOSCAPE.ORG` (kept for the native GEOSCAPE) is read too, for
the fonts' metrics.

A battle ends as the original's (tc_end.c) and its results are written for
GEOSCAPE; it is saved in the middle from the options (the panel's button
16) into `GAME_n` as the original saves it, and run again from there when
GEOSCAPE loads such a game (tc_save.c).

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
- [ ] To check on the device: the camera by the mouse at the screen's
  edges as the original's 0x2a800 (within 4 pixels of them, held there
  with a button unless the scrolling is automatic, 0x73e64): by the
  edge's third up or down, across or along, the view kept within the
  map's width less 12 and 8 before it, its length less 2 and 1; the arrow
  keys as the edges; the levels with Page Up / Page Down, Esc ends.
- [ ] To check on the device: the scrolling's steps (0x42280): a tile in
  2 ^ (speed - 1) steps of its pixels (32 across or 16 down a tile, the
  map drawn at each), a tick (1 / 72.8 s) each; speed 1 a tile at once.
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
- [ ] To check on the device: the aliens' weapons (tc_ai.c): placed at its
  node, an alien takes its weapon that hits hardest (0x18ae0, without the
  target's armour and distance) in its first hand (0x188e0, 3 time units)
  and loads it from its clips (0x18960, 15), again before each attack.
- [ ] To check on the device: the map (the panel's button 3, state 8,
  0x41a70, tc_info.c): UFOGRAPH/SCANBORD.PCK, the level's number from the
  ground, the levels from the lowest up to the one viewed, each tile's
  parts by GEODATA/SCANG.DAT (MCD 0x14 + 35, 0x42150: shaded by its light
  when seen, else dark), the units seen (by side, a big one's parts) and
  the items seen on the ground, blinking; the view's middle marked; a
  click on the map puts the view's middle there (0x421f0), on the arrows a
  level up / down, on OK (or a right click) back.
- [ ] To check on the device: the unit a level up or down (the panel's
  buttons 11, 12: 0x2a230, 0x29c90): by a lift (MCD 0x22 on both levels;
  a big unit's four tiles), up flying (UNIREF 0x78 bit 1, not kneeling)
  through no floor above, down from no floor to a tile its kind of
  movement may enter; 8 time units (else message 1); not onto a unit nor
  past a wall shut on its tile's east and south (0x3cf70); its height
  turned a pixel at a time (0x3a1f0), then its sight and the reactions.
- [ ] To check on the device: a kind's own weapon (UNIREF 0x75, a tank's
  or an alien's): the time units kept for its shots by its own
  percentages (0x73e6e, 0x285cf), its picture in the panel's right hand
  (BIGOBS 0x28, 0x2a, 0x36, 0x2b, 0x2b, 0x26, 0x22, 0x22 by the kind) and
  its rounds (UNIREF 0x76), the left hand's item as ever.
- [ ] To check on the device: the walk (tc_walk.c): a left click on a tile
  with no unit of X-COM's walks the chosen unit there by the original's
  way (0x3a610: its greedy steps, 0x3aa90, and their route, 0x3ad60), its
  steps' rules and time units (0x3bea0, 0x3b160: walls, big walls, doors,
  a door's key, stairs, the height of a step, lifts, a diagonal 1.5),
  falling and climbing (0x3a930); at most 20 steps, a kneeling unit
  standing first, turned free to the first step, each step paid, a door
  opened, the unit moved on the screen (0x3d080, 8 / 16 strides, twice
  as long for a big unit but a tank), its height on stairs, its sight at
  each step, stopping at an alien newly seen; the units' light after.
- [ ] To check on the device: a UFO door walked through (0x39600 type 1):
  its pieces along the wall (up to 3) slide open over their first 4
  pictures (0x3f873) and turn to their open ones (MCD 0x2e, marked 0x2f);
  each side's turn they shut again unless a big unit stands in them
  (0x2bb80). Reaction fire (0x257c0, tc_fire.c) after each step walked,
  each shot and throw: the other side's units within 20 that have the
  actor ahead (or were hit), see it (the sight's line) close or in its
  light, with a snap shot's time units and ammunition and a line of fire
  (0x25880, 0x25b10, 0x45440), the quickest (time units by reactions)
  beating the actor's own (0x25ce0) turns and takes the snap shot
  (0x25db0, the view on it when it is seen), again while one beats it;
  the walk stops after one.
- [ ] To check on the device: a step onto no floor (but flying lower than
  16) stopped by a unit on the tile below it (0x38a25); X-COM's walk on
  its turn seeing only the units at each step (0x49300), the tiles from
  each tile walked at its end (0x489e0, then 0x48230); a level's step of
  the route by the panel's up / down (0x2a230 / 0x29c90, 0x3917c); a
  turn (0x39d50) shown an eighth at a time, stopped by an alien newly
  seen, the walk's first one seeing only the units.
- [ ] To check on the device: the turns (tc_turn.c): the end button
  (0x28b60 1) gives the aliens' turn (their units' turn begun as
  0x29490, "СКРЫТОЕ ПЕРЕМЕЩЕНИЕ" over the map, 0x36550) and then X-COM's:
  the turn's screen (0x36600, TAC00.SCR, the turn's number, whose), the
  units' time units (their legs' wounds and items' weight against their
  strength), energy, stun, fatal wounds, the done marks cleared, every
  unit's sight; the panic (0x37810: morale under 50 against a random
  0..50, a box with the unit's name, frozen or running away with its
  hands' items dropped), the first unit chosen.
- [ ] To check on the device: the texts (tc_text.c): ENGLISH2.DAT's
  strings, the small and big fonts with the original's widths and
  kerning (0x35520), centred; the messages (0x35f60: not enough time
  units / energy, time units kept) over the panel's bottom.
- [ ] To check on the device: the aliens' turn (tc_ai.c, 0x156f0): the
  hidden movement's screen, the map shown while X-COM sees the alien
  acting (its walk, its turning, its shots; while it is unseen its shots
  seen at their target); each alien's AI (0x15a70): its time units kept
  by its aggression, its mode chosen again by the odds (0x1c190: 30 patrol,
  12 ambush, 20 fight, 15 escape, changed by its health, aggression, the
  enemies seen and known; every alien fights after turn 20, or 10 with 2
  left), up to three doings a turn: patrolling from node to node of its
  rank (0x1caf0, 0x15fd0, 0x16230, the node route 0x40a20), ambushing by
  cover (0x1cf30, 0x411c0, 0x418a0's step aside to shoot and back),
  fighting from a node with a line of fire to its target (0x1d1b0,
  0x1bdc0), escaping from node to node away from the enemies (0x1b510);
  the walk (0x16760) stopped by an X-COM unit seen, a reaction shot, its
  time units, the enemies ahead (0x174b0); the attack (0x175c0): turned
  to the target, auto under 8, snap, aimed from 25 (0x17e20) while the time
  units last and the target lives, then to a hiding place out of all
  known enemies' sight (0x40f20) facing back. The tiles seen are swept on
  X-COM's turn only (0x4823d).
- [ ] To check on the device: the aliens' grenades (0x19710): at the
  target or the node near a known enemy both see (0x19a70), the throw's
  arc for its weight (0x45720), by the enemies less twice the aliens its
  blast would reach (0x19ca0), more without another weapon or wounded;
  primed to go off at the turn's end, thrown (0x19e20, tc_fire.c). Their
  blows (0x1add0): the fighting ones' (by strength) or a weapon's, by the
  damage against the target's armour, beside it or walked to the tile
  beside it (0x164e0), 15 time units a blow at their melee accuracy.
  Their psionics (0x19160): the X-COM unit beaten best, when it is worth
  more than the weapon; panic (0x195a0: morale down 10 a bravery) or mind
  control (0x19390, 0x37510: the unit the aliens' for its turn, full of
  time units, ambushing; "под управлением пришельцев").
- [ ] To check on the device: the chryssalid (0x1add0, 0x1e3c0): its
  victim (not a big unit nor one under control) made a zombie after its
  blows, whatever they did (as the original), without a corpse when it
  died (0x243c0: the acting unit a chryssalid); a zombie dead or knocked
  out a chryssalid (0x23fcc); their figures and names ("Крисалид",
  "Зомби", 0x156b8) as the original sets them. The silacoid's blows set
  its target's tile on fire (0x43bd0, density 15; 0x23980 after it not
  yet).
- [ ] To check on the device: the aliens' blaster launcher (0x1a000): the
  launcher (OBDATA 0x33 1) and its bomb, the target seen (the line to it,
  0x1acb0) or, by the nodes, an enemy known (0x1a630: the node nearest it
  seeing it; 0x1a800: from the node nearest the alien it sees, the route
  0x40a20 till a node seeing the unit, then its place; at most 8 waypoints,
  100 less 10 each), by the units the blast would reach (0x19ca0, +35
  without another weapon, +25 hurt), turned to it, flown (0x1a4d0) with
  the camera on the alien when seen, else on the target. The original
  keeps the waypoints of the last enemy tried; here the chosen one's. Its
  time units by the bomb's OBDATA 0x24 (0 in this release), as the
  original.
- [ ] To check on the device: an alien's walk from node to node stopped by
  an enemy known in its sight with its line of fire (0x1e290); not when
  going to hide, to its ambush, beside its target, escaping (0x7274a).
- [ ] To check on the device: the civilians' turn on a terror site after
  the aliens' (0x1da80): X-COM's sight again, their figures as at a turn's
  start, each away to hiding when seen or from node to node (0x1dc40).
- [ ] The aliens' weapons on the ground (0x190b0, 0x18650, 0x18e60): as
  the original, with this release's values (OBDATA 0x2d 0 or 1) an item is
  never worth the walk (its value less its distance over 5).
- [ ] To check on the device: the turn's last look round (0x1de80): the
  alien faces the nearest X-COM unit it knows, or the way it would come.
- [ ] To check on the device: a base's defence (MISSION type 2): the
  aliens' nodes those with 0x15 or 0x16 set (any after turn 30, 0x16230),
  staying at one with 0x16 (0x161d3), there shooting at a facility (an
  object with MCD 0x3c) round it the node sees (0x1d8e0: 16 by 16, the
  original's columns going on down from where the last ended), walking to
  it when the shot cannot be made; escaping and ambushing less likely
  (0x1c634).
- [ ] To check on the device: a walk to a place the route does not reach
  (a unit's: an alien's blows) goes instead to the first place of the way
  it went (0x92ff4) beside it, not its own, with no wall between
  (0x164e0, 0x167f3); for a big unit a place of the way within 4.
- [ ] To check on the device: the line of sight from tile to tile
  (0x49710, tc_sight.c) for the aliens' turn, the reactions (0x25880) and
  a berserk unit's targets (0x18280): a 3D line of steps, a level's change
  through a floor that lets it (MCD 0x20), the walls between (0x48bb0), an
  object stopping sight (MCD 0x1f) before the last tile, the smoke passed
  (2/3 of its density a tile) more than 40; not the units, not the range.
- [ ] To check on the device: an ambush's cover in the hard search
  (0x411c0 with 1, 0x41364): the line 0x41770 as the original's, its ends
  by the screen's projection (0x23280) at the level's own number for a
  height, the start moved by the facing (0x409d8, a big unit's 0x409f8):
  the cover counted only where the line reaches its end.
- [ ] The blocks' exits (0xfb ... 0xfe) are linked to the nearest node of
  another block with the opposite exit (the original reads past its node
  table there).
- [ ] To check on the device: a berserk unit's shots (0x37bf0) after its
  box, when it has a snap shot's time units: up to 10, at the nearest of
  the other side it sees, else at a place up to 13 on, turned to; snap
  shots of 3 rounds (else aimed), half the accuracy; its time units gone.
- [ ] To check on the device: the inventory (tc_inv.c, the button 5,
  0x2f4e0): TAC01.SCR, the unit's and the ground's cells (0x72520 /
  0x72588 / 0x7242c), the sections' names, the soldier's figure
  (MAN_*.SPK), the items (BIGOBS), the ground's on the unit's tile a page
  at a time (the button at the bottom right); taking an item, putting it
  where it fits and nothing lies for the time units of 0x72624, a clip
  on a hand's weapon loading it (15), a weapon with its clip on the
  unload button into both hands (8); the carried item's name, clip and
  rounds; OK / the right button, the previous / next soldier. The
  panel's hands (0x446b0): the items in them and their weapons' rounds.
- [ ] To check on the device: an item put on the ground falls through no
  floor (0x301e5: 0x26da0). As the original's: a place fits (0x30380) by
  cells of any section, it is free (0x304c0) unless an item shown on the
  same side (a unit's or the ground's) covers it; a grenade's prime (OBPOS
  8) kept while it is moved.
- [ ] To check on the device: shooting (tc_fire.c): a hand's button (13,
  14 of 0x72da0) opens its actions' menu (0x33de0: throw, auto, snap,
  aimed with the accuracy and the time units of 0x34260 / 0x34c90; a
  kind's own weapon's, 0x73e6e); a snap or aimed shot (state 3) or the
  auto's three (5) at the tile clicked: turned to it, the place aimed at
  (0x44a10: a unit's 5 x 5 points, an object's, a wall's, the floor's
  voxels the line reaches; else "no line of fire", message 7), missed by
  the accuracy (0x23650), the line through the voxels (0x26fc0, LOFTEMPS)
  drawn as its trail and shadow (0x749b2, 0x74865) with the view
  following, the hit's pictures (SMOKE.PCK 16 + 10 n); the unit hit
  (0x23ba0: its side's armour, the damage type against its kind 0x74740,
  stun, morale, fatal wounds), dead (0x24110: its items dropped, its
  corpse, the morale of both sides) or unconscious (0x245e0, its body);
  a part of a tile destroyed into its ruin (0x23980); the rounds used,
  the clip gone when empty (message 4); the right button ends aiming.
- [ ] To check on the device: throwing and grenades (tc_fire.c,
  tc_blast.c): the hand's "Бросить" (state 7, 0x25060): the arc to the
  tile's floor found as the original (0x45760: the reach at 45 degrees by
  the strength against the weight 0x45da0, the lowest arc halved to the
  height 0x45ba0, else steeper ones, softer throws 0x458a0; too far:
  message 11, no arc: 12), missed by the throwing accuracy, flown as the
  item's FLOOROB picture with its shadow (0x255a0, 0x27ea0), dropped where
  it lands (and falling, 0x26da0), the hand emptied. Priming (0x351c0):
  the timer's 3 x 8 boxes (0x36270), the half turn it goes off on
  (OBPOSREF 8, 0x72728); a proximity grenade armed (message 8) going off
  when a unit steps next to it (0x35450). Primed grenades on the floor go
  off at the end of the side's turn (0x352a0). Explosions (0x20a10): the
  view on them, the power along the rays (0x20d50, 0x2de50, 0x21b50:
  walls, big walls, objects), X1.PCK's flames over the dimmed map
  (0x20820); items on the floor destroyed (0x22730), units hit from below
  or the side (0x227b0, high explosive or stun), the tiles' parts
  destroyed into their ruins (0x20e30, 0x21130), exploding parts going off
  in turn; high explosive and stun rounds explode where they hit.
- [ ] To check on the device: fire and smoke (tc_blast.c): left by
  tiles' parts hit by explosions (burning past twice their flammability,
  else smoking when destroyed), incendiary rounds (the unit hit set
  burning, 0x43b70) and smoke grenades; each X-COM turn fires burn down,
  spread and smoke, burnt-out objects and floors fall to their ruins,
  smoke thins, spreads and evens out (0x42c40 ... 0x43f80); units on fire
  burn, in fire are hurt and set burning, in smoke (not the aliens) and
  stun gas stunned, bodies and items in fire burnt (0x437f0); drawn as
  SMOKE.PCK 0..3 / 8.. on the tiles once seen. The sight's line to a unit
  (0x455f0: eye to head through the voxels, thinned by smoke) now decides
  who is seen. The motion scanner (DETBORD2/DETBORD.PCK, DETBLOB.DAT:
  the units within 9 by how much they moved, 0x1ff70) and the medikit
  (MEDIBORD.PCK, MEDIBITS.DAT: the unit ahead or the body underneath,
  painkiller, stimulant, healing a wound, 10 time units each, 0x20120);
  the unconscious waking each turn when the stun falls below the health
  (0x29880, 0x29a40), dying of their wounds.
- [ ] To check on the device: the special items (tc_fire.c): the stun
  rod's blow (0x34f00) at the other side's unit on the tile ahead (0x34e70,
  0x73478 / 0x73480), its armour's side by their facings; the psi-amp's
  mind control and panic (states 14 and 15, 0x371f0 / 0x37540): a click on
  the other side's unit, 25 time units, the strength (UNIREF 0x39 by the
  skill 0x25 / 50, a random 55, less half the distance) against the
  target's psionic strength and a fifth of its skill, 30 more for control
  ("Управление мозгом успешно", the unit X-COM's for its turn) and 10 for
  panic (morale down 10 a bravery, its chance to panic), the psionic
  experience (UNIREF 0x54); the mind probe (state 18, 0x38170): half the
  time units, the unit's figures; the blaster launcher (state 12, 0x40270):
  up to 10 waypoints clicked (the cursor's mark and number, 0x3fdca; the
  right button takes the last off), the launch button (SPICONS.DAT, 0x3e760),
  the missile along them, on past the last to what it hits, its blast
  (reach 10). The unit's figures (tc_info.c, 0x1f500, the panel's button 15,
  state 9): UNIBORD.PCK, the name with the rank, the 17 figures' values and
  bars.
- [ ] To check on the device: the explosion's place before the wall it
  hit (0x40780: a west or north wall, a big wall object, a tile back along
  the line) for explosive and incendiary shots, throws and the blaster's
  missiles.
- [ ] To check on the device: a unit going down (0x269e0) when seen or its
  side's and on the screen, not in an explosion: turned to face 3, its
  fall's pictures (0x71fd0, waiting 0x71ff4's retraces; a zombie's 18, the
  chryssalid out of it); none for a chryssalid's victim.
- [ ] To check on the device: the chained explosions (a tile's MCD 0x36,
  its power 0x37, reach a tenth): smoke (0x80cc2 = 0x36); the second and
  later by the light's way as the original's (0x2de50 with 0x73a69 clear:
  the power less 1 each 2 steps, 0x2e250 through the parts by the light
  table 0x72f74 and their MCD 0x33, the halves round a corner, the tile's
  value as darkness, 0x2e0a0 up and down; the table read past its 17 rows
  from the original's file while they last, 4 KB). The first explosion's
  spreading up and down (0x225f0) writes only its own tile: nothing.
- [ ] To check on the device: a cyberdisc shot down blows up where it was
  hit (0x22e4f: 120, reach 6); an X-COM unit knocked out dead of its
  wounds at its side's turn: "... умер от фатальных ран", OK (0x29880,
  waited for the first one).
- [ ] To check on the device: the sound effects (tc_sound.c, 0x4b2db) on
  SOUND.CFG's Sound Blaster from SOUND/SOUND1.CAT, at most 8 samples kept:
  shots and hits by the weapon, throws, explosions, deaths' cries, blows,
  psionics, the stun rod, the mind probe, doors, the walk (footsteps by the
  floor, the kinds' own), the inventory. The timer's ticks (72.8 Hz) by
  the clock.
- [ ] To check on the device: the battle's end (tc_end.c, 0x2ac10) at
  each side's turn: no X-COM unit or no alien left (a unit under the other
  side's control counted with it), the alien base's control destroyed
  (MCD 0x3b 0xe, 0x211c2 / 0x23a74), or the abort (the panel's button 17,
  0x2d9c0: the units in and out of the exit's tiles, "Прервать миссию ?",
  OK / ОТМЕНИТЬ); MISSION2.DAT's results: the scores kept through the
  battle (0x244e4: aliens, soldiers, tanks killed and their values, the
  civilians killed by either side, a kill for the X-COM unit acting), the
  units and items outside the exit lost when aborted (missing), all lost
  with X-COM gone, the civilians saved, X-COM's stunned up again, the
  corpses, live aliens and artifacts not yet researched (OBDATA 0x35), the
  outcome, a base's blocks' damage, the UFO's parts (MCD 0x3b 2 ... 11, the
  alloys halved); UNITPOS, UNIREF2, MISSION2, OBPOS2, CODE.DAT 1 and
  OPTION.DAT (the options) written, the program ended for GEOSCAPE "1".
- [ ] To check on the device: the options (tc_save.c, the panel's button
  16, 0x2b840): the rows of numbered buttons (0x36cf0) for the scrolling's
  speed and kind, the shots' speed, X-COM's and the aliens' moving (the
  delay of a walk's step: its retraces, 0x3a446), OK; MISSDAT/OPTION.DAT
  read at the start. The scrolling's speed here sets the delay of a tile's
  step (50 ms << (n - 1)); its kind 0: the edges only with a button held.
- [ ] To check on the device: the battle saved (Save Game, 0x2bd90): the
  slots GAME_1 .. GAME_10 with their names and dates, a slot's button, its
  name typed (Enter), GEOSCAPE's 26 files copied from MISSDAT, then
  GEODATA, SMOKBIT, SMOKREF, MISDATA, MAP, SOURCEMP, TERMP, SEEMAP, ROUTES,
  UNITPOS, UNITREF, OBPOS, BGLOB, WGLOB and SAVEINFO.DAT (the battle's
  flag); run again from GEOSCAPE's Load (MISSDAT/SAVEINFO.DAT's flag,
  MISSDAT/DIRECT.DAT): the sets loaded, the map, light, sight, nodes, units,
  items, smoke, turns, scores and options as saved, no turn begun, the next
  unit chosen. A save made and loaded again here gives the same files (the
  chosen unit's mark aside); the original's own saves are not yet tried.
- [ ] Not yet: the proximity grenades set (0x7268c) are not saved, as in
  the original.
- [ ] To check on the device: a crashed UFO's start (MISSION 0x4F,
  0x31f7e): each part of its power source (MCD 0x3b 2) blows up 3 times in
  4 (180 + a random 70, reach 10) after the units are placed, the light
  made after them; these explosions (0x71d64) without flames, sounds,
  scores, morale or the items' sight, their dead dead at once.
- [ ] To check on the device: the battle's music, ADLIB.CAT's (or
  ROLAND.CAT's) track 17 from the start (0x4ad5b), by SOUND.CFG.
