# Native GEOSCAPE (apps/geoscape)

A native replacement for UFO: Enemy Unknown's `UFOEXE\GEOSCAPE.EXE` that
reads and writes the original game's files. GO.COM's loop is kept:
`geoscape "0"`, then `tactical "1"` / `geoscape "1"` while the geoscape
exits with errorlevel 2 (0: quit to DOS; both checked on the original).
In: the globe (day and night, rotation, zoom, centring), the clock and its
speeds, the sidebar, the main menu, the difficulty, the saved games list;
a saved game's 27 files held as they are and written back byte for byte
(`gs_test.c` on redtoad/xcom-editor `testdata/GAME_1..6` and MISSDAT);
the markers of bases, crafts in flight, detected UFOs, crash and landing
sites, waypoints, terror sites, detected alien bases, blinking; a saved
game made in a battle handed to TACTICAL as the original does (MISSDAT
the same as the original's, byte for byte); Options over the geoscape:
loading, saving (the name typed in its row), abandoning the game. Reference: the original
GEOSCAPE.EXE run in DOSBox, its screens and files compared.

The build writes `apps/compiled/games/ufo/UFOEXE/GEOSCAPE.EXE`. Installing:
keep the original as `UFOEXE\GEOSCAPE.ORG` and copy `ufo` over the game's
directory.

## TODO

- [ ] To check on the device: the interception's window drawn whole each
  frame as the original's 0x2f4d0 does in both its states (the radar:
  INTERWIN's 96 rows; the UFO's picture: its 15, 52 of the UFO's and 29),
  so nothing of the radar is left over the picture (an earlier note here
  had it so; the original's code does not). The hyperwave decoder's report
  is only in "UFO seen" (0x431d0), as here.
- [ ] To check on the device: while a new base's place or a craft's
  target is chosen (the original's 0x6d40c), as the first base's, the
  side's six top buttons are not taken (0x397ab: Options neither) and the
  clock stands (0x29537); the speeds, the zoom and the arrows still work.
- [ ] To check on the device: the geoscape's side as the original's loop
  takes it (0x2930b, 0x397a0, 0x29b34): the six top buttons by the row
  y / 12 from x 257 (the gaps between them too), pressed as there (every
  pixel 1F1h less itself, the label too), shown 10 retraces and held until
  the button is let go before their window (Funding not pressed); the
  speeds by rows of 14 from y 112, halves at x 289, the pressed one
  inverted whole; the zoom by either mouse button, the right one to the
  nearest or the farthest at once; the arrows' places as the original
  tests them (left 259..268, right 286..295 at y 176..186, up 162..172,
  down 188..199 at x 271..283, zoom in 296..316 x 156..176).
- [ ] To check on the device: a button as the original's 0x39280 draws
  it: two rings, the top row and the left column light (b, b+1), the
  right column and the bottom row dark (b+4, b+3), so the corner at the
  top right is dark (it was light here). A button clicked as 0x394c0
  takes it: the pointer hidden, 2 retraces, the click's sound, the button
  pressed (0x395e0: 2b+4 less each pixel, its inside unchanged, the
  label and the rings swapped) for 10 retraces, let go, 10 more, then the
  action; the geoscape's own side buttons as before.
- [ ] To check on the device: more numbers as the original draws them: the
  crafts' list "weapons/places" (0x3dec0: NUM, '/', NUM), manufacture's
  "days/hours" (0x1ad07), the monthly report's year (6 pixels on), its
  rating (4 pixels after the number's own 2) and its change ("+" then
  the number, 0x2363e). The transfer's confirmation (0x1e99b): its cost
  at x 170 as there, not right after "Стоимость". Checked and found as the
  original's: the game's end (0x22450: the council's window, the
  pictures' places and edges), a facility's placing (0x18460), the
  window's frame (0x127ee), Intercept's "n/n/n" (0x3a1fa).
- [ ] To check on the device: numbers drawn as the original's 0x38f90 /
  0x390a0 draw them (gs_ui_number, gs_ui_money): 2 pixels after each digit
  that ends a group of three, the last one too (the original's 0x6d444,
  set by its geoscape each frame), "$" as text before money. Used in the
  bases' screens (information 0x1d694 "n:m", monthly costs, purchase,
  sales, transfers and their confirmation, a facility's placing 0x18580,
  a new base's cost), the craft's window (speeds, fuel "%", ammunition),
  "UFO seen" (speed, 0x4344c), Intercept's counts, the funding (0x3b490:
  "$" and the number, "+" before a gain), the psionic training (skill
  "/+" gain), the soldiers', research, manufacture and UFOpaedia screens'
  numbers, the debriefing's and the interception's. Left as text: a
  craft's or UFO's "-N" and "UFO-N" (the original's 0x39100 into a
  string), the crafts list's "n/m" and manufacture's "days/hours", the
  monthly report's year and rating (their places measured before).
- [ ] To check on the device: a new game (gs_new.c) built as the original
  builds it, its tables read from the original kept as
  `UFOEXE\GEOSCAPE.ORG` (the Russian release's layout only); the first
  base by a click on the globe and "Имя базы?". Its files compared with
  the original's new game: the same but for the random values and the
  bytes the original leaves uninitialised.
- [ ] To check on the device: a new game's countries' first funding as
  the original's code makes it (gs_new.c). The difficulty is kept for the
  session only, as the original does (IGLOB.DAT has no place for it).
- [ ] To check on the device: the crafts (gs_craft.c): Intercept's list,
  a ready craft sent to a point on the globe ("Target: waypoint"), its
  flight at its type's speed from GEOSCAPE.ORG, the message at the point
  (patrol or redirect), the landing at its base.
- [ ] To check on the device: the crafts' fuel, low fuel and the return
  home ("топливо на исходе", OK / OK - 5 сек), the status after landing
  (repairs, refuelling, rearming, ready) and its times, "Не хватает ..."
  for Elerium-115 or ammunition, all as the original's code does it. The
  colours and background of these two windows (BACK12, palette 4 here) and
  the spaces in the "Не хватает" sentence are not taken from the original.
- [ ] To check on the device: the flight as the original's code does it
  (gs_craft.c, gs_ufo.c): 1/8-degree moves timed by LOC 0x06/0x08, the
  take-off 5 minutes after a launch, patrolling at the waypoint (half
  speed, the fuel it uses); the UFOs of a saved game along their flight
  plans (GEOSCAPE.ORG), landing, waiting, taking off (ALIEN.DAT's
  activity), leaving at the plan's end.
- [ ] To check on the device: the alien missions as the original's code
  runs them (gs_ufo.c): the new game's mission and the first base's
  research mission, two each month, retaliation and terror missions in
  their months, the waves' UFOs every half hour, the alien base at an
  alien base mission's end, the alien bases' supply ships and activity.
- [ ] To check on the device: the UFOs' detection as the original's code
  does it (gs_ufo.c: radars, crafts, hyperwave decoders), the UFO markers,
  alien bases found by patrolling crafts.
- [ ] To check on the device: the "UFO seen" window as the original's
  0x431d0 (gs_craft.c): BACK15 with BACKPALS 8 (with a hyperwave
  decoder's report BACKPALS 3 and the longer window: the report's line,
  the craft's type, race, mission, zone), opened in 20 steps from 112,90
  (gs_ui_window_open, 0x24ae0), labels in 0x86 with dots to the values in
  0x8b. Tested here with a UFO made by hand.
- [ ] To check on the device: the windows opened in steps as the
  original's (gs_ui_window_open, 0x24ae0, each from its own small window):
  the menu, the difficulty, the games' list (load/save), Options, "UFO
  seen", the list of objects, "Запустите перехватчик", low fuel, a craft
  ready for landing, a terror site, a new base's name, a facility built,
  the craft's window (at each drawing), the armour, the UFOpaedia (its
  first time); the lists: "Прибытие", the base's transfers, the craft's
  weapons, "Строить модули" (its first time). The original's other
  windows and lists are drawn at once there too. The language's window
  (0x1575a) is not used here.
- [ ] To check on the device: an infiltration's end as the original's
  0x168f0 (gs_ufo.c): the zone's country (by its list: the first still a
  member, else the last) signs a pact and leaves at the month's end, 150
  to its and the zone's alien activity, an alien base in the zone; the
  mission begins again while the zone has another country to win.
- [ ] To check on the device: a UFO brought down in an interception as
  the original's 0x17360 (from 0x2f097): its mission ends unless
  rand(100) <= 40 + 4 * difficulty (a retaliation never), and then half the
  times starts in another zone (30 tries, the zone's ACTS weight not 0);
  a retaliation starts when rand(100) > 96 - 4 * difficulty, in the UFO's
  zone when rand(100) <= 50 - 6 * difficulty, else in the zone of the
  craft's base, unless one runs there (its first UFO after the wave's
  time, the UFO's race). OpenXcom does the same from its DogfightState.
- [ ] To check on the device: IGLOB.DAT's counts made again from LOC.DAT
  before each writing (gs_save.c, the original's 0x15920): crafts out,
  refuelling, repaired, those out with the UFOs and landing sites, the
  terror missions', the alien bases; and the two the original keeps as it
  goes (0x6d39a, 0x6d39e), counted the same: the UFOs not detected (0x18)
  and the crafts rearming (0x28). They agree with the original's
  GAME_1, GAME_2 and GAME_6 here; GAME_3 holds others (written by
  TACTICAL or an earlier native build?).
- [ ] To check on the device: a base's defence as the original's code
  runs it (gs_ufo.c, gs_basedef.c, gs_battle.c): retaliation UFOs finding
  an X-COM base within 80 (XBASES.DAT), the next one flying at it; at the
  base its defences firing (BACK04, PALETTES.DAT's 2nd palette, "Выстрел",
  "Попадание!" / "Промах!", the gravity shield's second round, the UFO
  destroyed); then the base's defence battle (6x6 of its facilities, its
  soldiers, tanks and stores, the UFO's crew) and its briefing, or, with
  no soldier fit at home, "Пришельцы разрушили незащищенную базу" and the
  base lost (its crafts, soldiers, research, manufacture, transfers and
  aliens with it). The waits are timed as the original's retrace waits
  (70 a second), the sounds as the original's (below); the last base lost
  ends the game with the original's closing screens (gs_end.c).
- [ ] To check on the device: as the original's code does them
  (gs_craft.c): a click on the globe (the objects about it, a list when
  several), a UFO's window, a craft's window (status, base, speeds,
  altitude, fuel, weapons) with its orders, a UFO or a site as a craft's
  target ("ЦЕЛЬ:" and its name), the pursuit, "НЛО-n ПОТЕРЯН" and the
  orders of the crafts that followed it (home, patrol, its last place).
- [ ] To check on the device: the interception as the original's code
  runs it (gs_dogfight.c): the windows (one to four, minimised to their
  icons), the attack modes, the shots, hits, damage and the messages, the
  UFO's fire and escape, disengaging, the UFO's picture, the craft's speed
  held to the UFO's; the globe zoomed and centred on the craft and the
  interception music while they last; a UFO brought down on land left as
  a crash site, at sea lost (land tested on WORLD.DAT's polygons here).
- [ ] To check on the device: a battle at a crash or landing site as the
  original's code sets it up (gs_battle.c, gs_craft.c): "Начать задание?"
  when a craft with soldiers or tanks aboard reaches the site, the map's
  blocks, the soldiers, tanks and equipment, the UFO's crew and their
  weapons, the light, MISSDAT/GEODATA, UNIPOS, UNIREF, OBPOSREF and
  MISSION.DAT, the briefing, the craft sent home, then TACTICAL. TACTICAL
  itself not run on them yet. The briefing's layout is from the code only:
  the original stops in js-dos after "Да", its screen not seen.
- [ ] To check on the device: terror sites as the original's code makes
  them (gs_ufo.c, gs_craft.c, gs_battle.c): a terror ship landing on a
  terror mission leaves a terror site (UIGLOB.DAT's terror number, 4..10
  hours), "ПРИШЕЛЬЦЫ ТЕРРОРИЗИРУЮТ" with its city (centre on it / cancel);
  crash and terror sites counted down each hour, kept 3 hours more while a
  craft flies to them, a terror site's end 1000 points to the aliens; the
  terror battle: a city map of 5x5, the craft's, the terror ship's crew,
  8..16 civilians, its briefing. An alien unit whose name is the
  original's string 0 gets its first 25 bytes; the original copies the
  whole string over the record's next fields.
- [ ] To check on the device: an alien base's battle as the original's
  code sets it up (gs_battle_alien_base): 5x5 blocks of 2 levels (its
  control room, two supply rooms, up to three 2x2 rooms), no craft's
  blocks, the soldiers placed by TACTICAL and their equipment in the supply
  rooms, the base's crew (the crew table's "UFO" 13, the base's race),
  Elerium-115 in its rooms, the briefing over BACK01.
- [ ] To check on the device: a click on the globe turned into its
  longitude and latitude as the original's 0x416d0 does it, in floats
  (the base's place, a craft's waypoint, the objects about it): the
  latitude by asin(sin(turn) cos(x)), the longitude's two candidates from
  asin(x / cos(lat)) put after the view's turn, the one facing us (or
  nearer in y) taken, both rounded to 1/8 degree with halves towards 0;
  its quirk kept (the "no second candidate" mark tested after the turn
  is added to it). The markers and the cities placed as its 0x2bca0
  places them: x up by 1 on its half bit, y up by 1 when either product's
  half bit is set (never by 2: its test for both cannot hold).
- [ ] To check on the device: an interception's frame every 2 retraces
  (2/70 s), as the original's loop waits them before each pass (0x2f12a);
  it was 50 ms here.
- [ ] To check on the device: the terrain under a point (a battle's site,
  a crash at sea, a new base's place) as the original's 0x41f00 finds it:
  the globe at radius 720 about the point, every polygon walked as its
  hit test 0x42010 walks it, the last one hit; a polygon partly behind
  left out. Its quirk kept: on an edge's walk the point counts as hit on
  the edge's row when its x is the edge's last corner's, so a site on a
  corner's longitude may count as on land at sea (about 0.6% of points
  differ from the earlier test on the spherical polygons).
- [ ] To check on the device: the "lost" window and the list of objects
  as the original's (0x438ff, 0x427c6): BACK15 with BACKPALS 8, 0x86
  throughout; low fuel's window in 0x86 with the name and the words in
  0x8b centred on 128.
- [ ] To check on the device: a click on the globe by the object's kind
  as the original's (0x39926): a UFO, a crash or landing site: its
  window; a craft: its orders; a base: "Запустите перехватчик" with that
  base's crafts; an alien base, a terror site or a waypoint: its name
  and the crafts heading there (0x399a0), OK.
- [ ] To check on the device: "Запустите перехватчик" as the original's
  list (0x39db0): the crafts in the LOCs' order, scrolled past its rows,
  the status "ГОТОВ" in 0x8b, weapons/crew/HWPs counts in 0x8b when not
  0, "Отмена"; only a ready craft gets a target from it (a craft in
  flight gets its orders by a click on it on the globe).
- [ ] To check on the device: the globe turned as the original's
  (0x29077): while an arrow is held, once a clock step (the original's
  loop), by 120, 90, 60, 45, 30, 15 at the six zooms. The globe turns on
  over the poles as the original's tilt does (0x290e0); the original
  wraps both its tilt and its turn at 2820 (0xB04), a jump of 60 (7.5
  degrees) at each wrap, not kept here (whole turns).
- [ ] To check on the device: windows set again by the original's code
  (checked against GEOSCAPE.EXE's code): "Target: waypoint" over BACK12 on
  the background palette 6 (0x3a61e) and "Target:" an object on palette 4
  (0x3a2f0), both before over the globe's own picture; "not enough to
  refuel/rearm" at 32,20,256,160 with its words centred on 160 within 240
  about y 90 (0x2b650; it stood at x 0); the new base's banner text at x 8
  (0x3ab5b); the first base's name asked as every new base's (0x1e69a:
  opened in 86h from 96,90, typed by 0x3dfb0 at 54,108, no Esc), not in
  the colours 0xF0 with its own cursor. Checked and found as the
  original's: the craft's window and its orders (0x3adc0, 0x3abe0), the
  craft at its waypoint (0x43cb0), the promotions (0x338f0).
- [ ] To check on the device: a saved game's name typed as the original's
  0x13850: the slot takes the game's date, the list is drawn again
  without Cancel, the old name is edited by 0x3dfb0 (gs_ui_edit: small,
  0x8b, 26 at most, its blinking '*', Enter) at y 20 + 14 per slot from
  the first. The list's rows are 12 apart (0x139d0), so from the second
  slot on the name typed stands lower than its row, as the original's
  code places it: to be compared with the original in DOSBox. No Esc
  there, as in the original.
- [ ] To check on the device: the Russian font's own letters typed on
  their ЙЦУКЕН keys (gs_key_char): [ х, ] ъ, ; ж, ' э, , б, . ю, with
  Shift their capitals (codes 0x80..0x8B). The original takes them only
  as its keyboard driver gives them; this mapping is the native port's.
- [ ] To check on the device: the saved games list as the original's
  0x139d0: rows of 12 from 32, the dots from the name to 195, the hour,
  ':', the minute (a 0 before it under 10), the day and its suffix, the
  month, the year, each number with the original's 2-pixel gap after a
  group's last digit.
- [ ] To check on the device: the markers as the original's 0x40610 draws
  them (its colour and shape tables, 0x687e4, 0x687f4, 0x68806, the same
  as here): nothing marked that is not detected (a crash or landing site
  too), a UFO at altitude 0 as a landed one (an X of 7). Their blink: the
  original turns it (0x6efc8) at each drawing of the markers, once a pass
  of its geoscape's loop, so at its frame rate; here every 100 ms, only
  the markers drawn again for it.
- [ ] To check on the device: the globe's details as the original draws
  them (0x29830, 0x3d460, 0x3d600, 0x3d6c0), on at the start and turned
  over by any key but Esc (0x28fe4; the arrows and the zoom keys, this
  port's own, do not): the countries' borders in A2h above radius 90,
  their names in F0h above 120, the cities (the zones' first places, but
  zones 1 and 2) as 3x3 squares with their names in 8Bh above 180.
  Checked against the original and found the same: the list window
  (0x24c00: its rows, the lit row 0x25460, the arrows and their repeat,
  the icons pressed), the name editor (0x3dfb0).
- [ ] To check on the device: the day and night on the globe as the
  original's 0x29800 draws them (gs_globe.c). The sea line by line
  (0x2c990, 0x3c300): from where a line crosses the terminator a step
  every radius/90 pixels, 15 to each side (CFh, from the night into the
  day, D0h from the day into the night, up towards DFh in the night, down
  towards C0h in the day), then all day or all night. Rows when the
  terminator's 20 points (0x2cd50: its meridian 90 degrees either side of
  the sun, every 18 degrees) seen stand taller than wide, else columns;
  with the sun right before or behind the centre rows with the rim as the
  terminator (D0h at a row's ends). The original's terminator is the line
  through its points, here the great circle itself. The sun's longitude
  as 0x2c5c0 takes it (a half minute only past 30 seconds). Each land
  polygon flat, its texture plus a shade 0..8 by its middle's distance
  from the sun's longitude and drawn nearer to 4 at 60, 75 and 85
  degrees of latitude (0x2c0d0, 0x3d330); one partly behind the globe
  drawn with its hidden corners pushed out to the rim below radius 180,
  left out above. The polygons drawn as the original's 0x3bac0 draws
  them: its projection (0x2c4b0, each product shifted down on its own),
  the sides walked by its Bresenham steps (0x2bdd0, 0x2bf00) from the top
  corner, each row from the furthest x either side reached, clipped to
  0..255; the borders by the same steps.
- [ ] To check on the device: the hour's transfers and manufacture as the
  original's code runs them (gs_econ.c): "Прибытие" listing what arrives
  (OK / OK - 5 сек), the items, crafts (moved or bought), soldiers,
  scientists, engineers and aliens into their bases; the manufacture's
  hours, the units made (a craft at the base), the next unit's materials
  and cost (the funds, the month's spending), "Завершено производство:" /
  "Не хватает специальных материалов (денег) для производства". Tested
  here on files made by hand.
- [ ] To check on the device: "Прибытие" as the original's list (0x2e900):
  all the hour's arrivals (up to TRANSFER.DAT's 100), scrolled by the
  list's arrows. Tested here with 25 transfers arriving at once.
- [ ] More than 128 messages in one clock step are dropped (the events'
  array, static), their changes still made; the original tells each at
  once, OpenXcom queues them all.
- [ ] To check on the device: the day's facilities, research and wounds as
  the original's code runs them (gs_day.c): "Производство <facility> в
  <base> завершено", the radars counted again; "Исследование завершено"
  once a day, the project's points, its UFOpaedia entries (an
  interrogation's at random), the original's tree of new research,
  manufacture and facilities, "Вы должны исследовать ...", "Мы можем
  исследовать" (shown even empty, as the original does), "Мы можем
  производить"; the soldiers' days of recovery. Tested here on files made
  by hand.
- [ ] To check on the device: the research windows' buttons: "ОТЧЕТ"
  shows the articles of the day's projects (an interrogation's race when
  new, then the topic's entry, 0x2dd78/0x2ddf0) and ends on a black
  screen; "Новое исследование" and "Произвести" open the base's research
  and manufacture in the bases' palette. Tested here with a project made
  to end by hand.
- [ ] To check on the device: the month's end as the original's code runs
  it (gs_month.c): the countries' funding paid and changed by the points,
  pacts, the maintenance (LIGLOB.DAT), the monthly report and its lists,
  the end of the game after two bad months or two months of debt, the
  psionic training's gains, an alien base revealed. Also the retaliation
  once the research 57 is done (gs_ufo.c), and the month's end now taken
  before the day's, as the original does. Tested here on files made by
  hand.
- [ ] The month's maintenance: by the original's code a base's empty square
  passes the facility check (a signed byte against 0xFF) and costs the
  byte before FACIL.DAT (PRODUCT.DAT's last entry, 0x09: 80, i.e. 80000);
  kept so here, to be compared with the original's funds in DOSBox.
- [ ] The month's end: the bad months' flags are kept for the session, as
  the original keeps them.
- [ ] To check on the device: the game's end (gs_end.c, 0x22450): the
  council's window and the loss's pictures (a bad month, the last base
  lost, Cydonia lost), the win's pictures (Cydonia's second stage won):
  UFOINTRO/PICTn.LBM with their palettes and words, 2000 frames or a
  click each, the loss's and the win's music (8Ah, 8Bh); then the menu.
  Tested here with a MISSION2.DAT made by hand.
- [ ] To check on the device: Cydonia as the original's code goes there.
  The target's banner has "СИДОНИЯ" (0x3aa30) for an Avenger once "Cydonia
  or Bust" (RESEARCH.DAT topic 58) is researched. Clicking it, with
  soldiers or equipment aboard and no UFO followed, asks "Вы уверены..."
  (BACK12). Then the first stage (gs_battle.c, 0x35140): Mars (terrain
  9) of 5x5 blocks of 4 levels, the craft's blocks and block 10, the
  craft's units, "UFO" 14's crew of race 0; its briefing (BACK16) and
  TACTICAL. Back from it won: the second stage (0x35490): the base of
  6x6 blocks of 2 levels with block 15 as its control room, the
  survivors and what they carry read from MISSDAT/UNITPOS.DAT,
  UNIREF2.DAT and OBPOS2.DAT, "UFO" 15's crew of race 5; its briefing
  (BACK01) and TACTICAL again. Music 88h for both. Tested here on files
  made by hand (the survivors' files copied from the first stage's).
- [ ] To check on the device: the psionic training's screen after the
  monthly report (gs_month.c, 0x24446): the bases with laboratories, a
  base's soldiers (strength once known, skill/+gain, "ДА"/"НЕТ"), a click
  putting one in or out up to the base's places. Tested here on a save
  with a laboratory put in by hand.
- [ ] To check on the device: the sidebar's Funding ("Международные
  отношения", gs_funding): each country's funding this month and its last
  change, the dots, the total, as the original's code draws them (drawn
  at once, as there).
- [ ] To check on the device: the sidebar's Bases as the original's code
  draws it (gs_base.c): the 6x6 squares from BASEBITS.PCK (frames by
  shape, corridors, pictures, days left, hangars and their crafts), the
  name, zone and funds, the 8 small plans and the frame of the one shown,
  the 11 buttons, a facility's name under the mouse; another base by its
  plan, "ГЛОБУС" back.
- [ ] To check on the device: the base's information ("ИНФОРМАЦИЯ ПО
  БАЗЕ", gs_base.c, 0x1cf00): over BACK07 the name, the plans, soldiers,
  engineers and scientists free and all, quarters, stores, laboratories,
  workshops and hangars used and all, the defence and the radars, each
  number with its bar as the original's code draws them; another base by
  its plan, OK back.
- [ ] To check on the device: the information's "Месячные затраты"
  (gs_base.c, 0x284b0): over BACK13 with the 7th back palette, the
  crafts' rent (Skyrangers, Interceptors), the salaries (soldiers,
  engineers, scientists), the facilities' maintenance, the total and this
  month's income, as the original's code draws them; OK back.
- [ ] To check on the device: the original's list window (gs_ui_list,
  0x24c00) as its code draws it: the rows from the list's top, the row
  under the pointer lit (the window's colours 0xe0..0xef 10 down), the
  arrows (0x61e2c, 0x61ee2) scrolling one row and then on while held, the
  rows' +/- icons (0x61f98) pressed and repeating while held.
- [ ] To check on the device: the information's "Транспортировка" (incoming
  transfers, 0x1dbe0) and "Запасы" (the stores and their room, 0x211b0)
  lists, and the base's name typed over itself (0x3dfb0: big font, 14
  characters, blinking '*', Enter).
- [ ] To check on the device: the bases' "Закупка/Наём" (0x1c110):
  PURCHASE.DAT's available entries, their cost and the orders' total; the
  hangars, stores and quarters left and the money checked (the original's
  messages 1, 6, 9, 10); on OK the money and this month's expenditure,
  the crafts' rents (LEASE.DAT), each soldier hired (0x1cc20) and the
  orders on their way.
- [ ] To check on the device: the bases' "Продажа/Увольнение" (0x32830):
  free soldiers, crafts, stores, free scientists and engineers marked; on
  OK the money in, soldiers gone, crafts gone (their soldiers off, their
  load into the stores), the rest out of the base.
- [ ] To check on the device: the bases' "Транспортировка" (0x1e820): the
  base to send to (0x1fae0), then soldiers, crafts at the base with their
  soldiers, stores, free scientists and engineers and live aliens (with
  containment there) marked within the room there (the original's messages
  2, 4, 9, 14, 15); the cost (0x1ffe0: the distance's chord times 5 per 100
  of 25 a craft, 5 a person, 20 an item of class 6, 1 an item; soldiers
  counted as the original, by craft -2, never), its confirmation, then
  each on its way for the distance * 5 / 1000 + 6 hours; the list again
  for more.
- [ ] To check on the device: the bases' "Исследование" (gs_work.c,
  0x19140): the projects, their scientists and progress; "Новый проект"
  (the topics with their item in the stores or their live alien in
  containment), "Старт проекта", the project's hours set (half of
  RESEARCH.DAT's and up to as much again), the alien taken; the
  scientists' window (arrows within the free scientists and laboratories).
- [ ] To check on the device: the bases' "Производство" (gs_work.c,
  0x1a420): the manufacture, its engineers, done, total, cost and days/
  hours left; "Новая продукция" (the craft's hangar checked), its window
  (hours, cost, room, materials; the workshop room checked, the original's
  message 5), the engineers' and units' window (arrows; the hangars, the
  original's message 0), on OK for a new one the materials and one's cost
  paid; "Остановить производство".
- [ ] To check on the device: the bases' "Строить модули" (0x18460): the
  facilities available beside the base, the one picked's cost, days and
  maintenance, its square(s) chosen with the blinking frame (a hangar 2x2),
  next to a built one, the money (the original's messages 3, 6), the month's
  expenditure by the thousands' number as the original adds it.
- [ ] To check on the device: a facility clicked (0x206c0): dismantled when
  what it holds keeps its room (message 12) and the others stay reached
  from the lift (message 13, 0x20e30); the lift alone takes the base.
- [ ] To check on the device: the bases' "Солдаты" (gs_crew.c, 0x27670):
  the list, a soldier's details (0x27af0: badge, missions, kills, craft,
  recovery, psionic training, the ability bars), "<<"/">>", the armour
  window (0x3fea0) and the name typed by a click on it.
- [ ] To check on the device: the bases' "Снаряжать корабль" (0x3d970):
  the crafts, a craft's window (0x3e250: damage, fuel, pictures), its
  weapon pods (0x3f8c0: the old weapon and its ammunition, cannon rounds
  by 50, back), crew (0x3eac0), equipment (0x3f160: 80 items, HWPs within
  the room and their ammunition, the original's messages 9, 11, 16-18; an
  item off checks the room by the list's index as the original does) and
  the soldiers' armour (0x3fe50).
- [ ] To check on the device: a new base (0x17810, 0x1e0b0): 25000 and a
  free base needed, the banner with Cancel, a place on land, its cost by
  the zone (0x66718) and OK, the money and the month's expenditure, its
  name, its lift, then its bases' screen.
- [ ] To check on the device: the sidebar's UFOpaedia (gs_ufoped.c,
  0x44250): the nine sections of UP.DAT's entries seen, each article as
  its kind's code draws it (crafts by the table 0x68832, craft weapons,
  HWPs, equipment with BIGOBS and its ammunition, facilities with
  BASEBITS, alien life forms, research, UFO components, UFOs with
  INTERWIN's picture), "<<"/">>" round the entries seen, each kind's
  PALETTES entry. Pictures are read from the files a piece at a time: no
  heap taken.
- [ ] The UFOpaedia: entry 16 (kind 2, link 100) lists as an empty row when
  seen. The original names it by 0x17540 (115): class 3 there, the name
  table 0x66218's 115th entry 3080, a string pointer past ENGLISH.DAT's
  (0x70468, in its uninitialised data): what it shows depends on the
  memory there.
- [ ] To check on the device: the sidebar's Graphs (gs_graphs.c, 0x23ab0,
  0x25db0): GRAPHS.SPK's icons, the six graphs (ALIEN.DAT, XCOM.DAT,
  DIPLOM.DAT, LIGLOB.DAT and the score), the series turned on and off,
  the scale doubled to fit, the grid, the months and the year(s), the
  lines clipped as the original's. The series chosen and the graph are
  kept for the session, as the original keeps them.
- [ ] To check on the device: back from TACTICAL (`geoscape "1"`, gs_debrief.c)
  as the original's code takes a crash or landing site's battle:
  MISSION2.DAT, UNITPOS, UNIREF2 and OBPOS2.DAT read; the soldiers' deaths,
  wounds, missions, kills and experience, the tanks and their ammunition
  back in the stores, the craft lost, the site gone, the items and the
  UFO's parts into the base, live aliens into containment (ASTORE.DAT) or
  dead without it ("Пришелец умирает..."), the debriefing and its score
  into XCOM.DAT, the promotions, the craft equipped again ("Не достаточно
  ..."). Tested here on files made by hand, not by TACTICAL.
- [ ] To check on the device: back from a base's defence as the
  original's code takes it (gs_basedef.c): the base lost ("База
  потеряна"), or held with the facilities TACTICAL marked destroyed gone,
  those cut off from the access lifts gone, the crafts, research and
  manufacture the base can no longer hold gone, the psionic training
  stopped without a psionic laboratory, the radars counted again; the
  aliens' knowledge of the base forgotten. Tested here on files made by
  hand, not by TACTICAL.
- [ ] To check on the device: text measured and drawn as the original's
  0x38680 does it (gs_res.c): the small font by its advances (0x67c30),
  the big one kerned (0x38bc0: four bands, each glyph moved on by the most
  the one before reaches past its band's left, 0x67cd1); a text's width
  (0x38c9e, 0x38e30) the advances, for the big font with the last glyph's
  furthest right; 0xE1 drawn as 0x9E, a line feed back to the line's
  start 8 (16) rows down. The dots (0x275e0) by the small font's advance
  of '.' (2): the debriefing's, the bases', the funding's, the
  UFOpaedia's and "UFO seen"'s were 4 apart here.
- [ ] To check on the device: the promotions as the original's 0x337a0
  shows them, in its list window (0x24c00, 0x337f0): 0,0,320,200 in F0h,
  opened in 20 steps from 128,90, the title, "Имя", "Новое звание",
  "База" (0x33927), the soldiers promoted in rows of 8 from y 40 (name,
  rank, base, 0x33a20) scrolled by the list's arrows, OK at 16,176.
- [ ] To check on the device: the sound effects (gs_sound.c) as the
  original's driver plays them: `SOUND/SOUND2.CAT`'s samples (6-bit, at
  8010 Hz, the DSP's time constant 132) on 4 voices in turn, added (a silent
  voice 20h), effect 0 one of the samples 1..3 at random, the effects'
  numbers mapped by the original's table (0x68E73). Played: a window
  opened (0x24ae0), a button pressed (the buttons drawn since the last
  window, as 0x39280 keeps them for 0x394c0; none on the geoscape's own
  side buttons, as the original), an interception's shots, hits, the UFO's
  and the craft's ends, a base's defences firing, hitting and the UFO's
  end. On the emulated Sound Blaster as the native DOOM's
  `fx_native.c` drives it: an auto-initialized DMA ring of 4 KB in
  conventional memory, filled 512 bytes ahead from the polls, 140 times a
  second. `SOUND.CFG` decides as in the original (0x46bc3): the effects
  with its Sound Blaster (its port and DMA channel) or its UltraSound
  (played on the Sound Blaster at 220h, DMA 1: murm386 has no
  UltraSound), none with "none" or without the file; the music likewise
  (none with "none" or without the file).
- [ ] Sound: the `ADLIB.CAT` music on the OPL2 (gs_music.c) is unchecked on
  the device.
- [ ] To check on the device: `SOUND.CFG`'s Roland (music card 1) played as
  the original's own Roland driver plays it (gs_music.c, 0x48a01..0x49649)
  on murm386's MPU-401 at 330h: reset, UART mode, every channel's
  controllers reset, `SOUND/LAPC1.PAT`'s blocks as Roland sysex (F0 41 10
  16 12 ... checksum F7), then `SOUND/ROLAND.CAT`'s track: its tempo, its
  subtracks, its voices on their own MIDI channels, voices 1..9 played
  each tick, notes, pitch bends, patches and controllers sent as they
  come. Without an MPU-401 the AdLib music as before. murm386's MPU-401
  is a General MIDI synthesizer, so the MT-32 patches will not sound as
  on a Roland. The original's fade-out on stopping and its delays after
  each sysex block are not kept.
- [ ] Memory: an XIP build (paging firmware) needs the frame and the data
  outside the SRAM application heap; the current build is a PSRAM EZ image.
