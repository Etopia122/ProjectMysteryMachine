# Time trials

A speedrun mode: five trials, the first four ending on a boss, the fifth on the
whole game. This is the first pass — the mode's machinery, the four boss
trials' scenes and trial 1 playable end to end — and it is entered with a
developer switch until the menu entry exists.

## The trials

A trial starts five areas before its boss's area, at that area's first scene,
and ends the moment the boss dies. The scenes come from the area table
(`sAreaTable`, `src/Game/zScene.cpp`), so the five-back rule is what the game's
own order says rather than a hand-picked list. Two are the design's own picks
instead: the Black Knight's starts in Don't Panic in the Attic Part 3 (`O003`,
the attic area's third level, one area before the knight's), and the
Mastermind's in Little Lab of Horrors Part 1, the level just before the lab its
fight is in.

| # | Trial | Starts in | Ends on | Status |
|---|---|---|---|---|
| 1 | The Black Knight | `O003` (Don't Panic in the Attic Part 3, area 23, one before `O008`'s area 24) | Black Knight, `O008`, subtype 41 | playable |
| 2 | The Green Ghost | `E007` (area 4, five before `G009`'s area 9) | Green Ghost, `G009`, subtype 42 | scenes set, same machinery |
| 3 | Redbeard | `L011` (area 13, five before `W028`'s area 18) | Redbeard, `W028`, subtype 43 | scenes set, same machinery |
| 4 | The Mastermind | `S001` (Little Lab of Horrors Part 1, area 28) | the Mastermind's `zVar` flag | scenes set, same machinery |
| 5 | Full game | the hub | all four bosses, all upgrades | not built |

Trial 5 is the design's unlock-after-four-S-ranks run. Its rules are unlike the
others (start with 5 HP and 100 snacks, no saving, no cutscenes, warping to any
activated gate from the map screen), and the map-screen warp is a gameplay
change of its own, so it is a later pass.

## A run

- The design's rules for trials 1–4: **one hit point**, **all upgrades**, the
  warp gates open, and nothing gated on collecting. A run never has to find a
  key or spend snacks: each scene of the run has its key counter walked down the
  way the last key found walks it (so the locked door's own script fires and the
  door opens, in `O003`, `G009` and `L011`), the keys still standing and the
  locks on the door are hidden, and the snack gates are taken out of the scene
  before they are seen (`zEntPickup_PCHideSnackGates`: the opener's event fires
  first, then the gate is hidden). Story play is unchanged: this runs only from
  the run's per-frame rules (`pc_tt_hold_health`).
- The start screen: a dimmed screen, the trial's name and `START!`, and the
  clock in the bottom right. After three seconds of play the banner clears and
  the clock starts; it shows minutes and seconds, as the design asks.
- A death is the end of the run: the fail screen shows the time and offers
  **A retry** (back to the trial's first scene, rules back on) and **B main
  menu**. The clock is stopped from the moment the hit point is lost, so
  nothing done while the screen is up can improve the time.
- The fail and rank screens hold the world still and take every input: the pad
  is swallowed before the game reads it (`pc/src/pad.cpp`) and the game loop
  skips the scene, player, camera, HUD and time updates (`zGame.cpp`), so the
  frame behind the banner does not move. The screens read the pad themselves,
  so A and B work on a controller as well as the keyboard.
- The boss's death ends the run: the rank screen shows the time and a letter,
  S to D, from the trial's rank times, with the same retry and main-menu keys.
- The one hit point is held every frame of a run: the game restores a respawned
  player to three points and a loaded level to five, so setting it once at the
  start would not survive the first scene change. It is put back again as a hit
  lands, so a refill between frames cannot buy a second hit: for trials 1–4 the
  first hit is always the run's last. A hit during the intro's three seconds
  ends the run too — those seconds are play, with the rules already on.

The rank times in `pc/src/timetrial.cpp` (`kTimes`) are **placeholders of the
right shape**. The design records the S times from real runs and scales A–D from
them; until those exist, a fast trial reads S and the letters are not
comparable between trials.

## Entering it

The way in is a row of the menu's own, **Time Trial**, the last one in the list,
under Credits. The menu is a scripted scene, and the mode's row is made rather
than borrowed: `zPCTimeTrial.cpp` copies the Credits row (its font, colours, size
and highlight), gives it the port's own text asset for its words, its own event
handler and its own links, and `pc_scene_add_uifont` (`zScene.cpp`) registers it
with the scene as a UI font row — in the type list the UI pass walks, the base
array the scene renders and updates, and the find-by-id table the menu's links
resolve through. The shipped rows keep their places, their words and their
links; the only one touched is Credits, which gains the down link to the row.

The trailer's **BONUS** row is untouched, and so is its film.

The row is shown and hidden with the list (a port hook per frame,
`pc_tt_menu_frame`), so it is not up over the attract film, the trailer,
Options, Credits or the game. It is focused like the rows are, so the pad walks
onto it from Credits and **A** chooses it.

Choosing it opens the trial list, the port's page (`pc/src/timetrial.cpp`): the
four trials, Up/Down (or the D-pad) moves, **A** starts the chosen one as a new
game in its first scene, **B** closes it and the menu is still there behind. **T**
(or the pad's **Y**) is the same page's keyboard shortcut, and works only when the
row does. Starting from the page is a new game like the menu's own: the game mode
switches to the game (`zGameState.cpp`) and `zMain`'s new game asks the mode which
scene to load (`pc_timetrial_boot_scene`).

That start is not a cheat — a run counts for the leaderboards when the
achievements are tied to it — but the test overrides below are.

`PC_TIMETRIAL=<1-4>` starts that trial's run when the game boots, without the
menu: a new game in the trial's first scene, with the rules applied as play
begins.

`PC_ENDGAME=1` unlocks the end of the game at the menu, so the trailer's row can
be seen (and its film checked) without playing through the game. Like the other
switches that change the game, it marks the session casual.

`PC_TT_SCENE=<id>` starts the trial at a given scene instead, for the harness:
it lets a run reach a boss without playing five areas first, and is a scene jump
like `PC_SCENE`, so the session is marked casual.

## Achievements

The design ties achievements to the mode; none are in the list yet. The mode
reports its own log lines (`[tt] trial 1 …`, `[tt] finished …, rank …`,
`[tt] failed …`), which is what the harness checks.

## Testing

`pc/tools/fake_launcher.py` plays the mode: trial 1 at the knight's scene with
`PC_BOSSKILL`, which must log the run starting, a non-zero time and a rank; the
same with `PC_HURT`, which must log the run failing; trials 2-4 with `PC_HURT`,
which must each fail on their first hit; A on the fail screen (through
`PC_AUTOPAD`), which must log the retry and a run starting again; the Time Trial
row of a finished game's menu (with `PC_ENDGAME`), walked to with two Downs and
chosen with A, which must log the row, the page, the chosen trial and its first
scene; and the same pad path before the end, which must log none of them. The
clock holding still after a death is visible in the log's `failed … after`
seconds, and the frozen world in two screenshots taken seconds apart
(`PC_SHOT`), which come out identical.

## Roadmap

Ranked by what makes the mode worth playing, not by effort.

1. **Saved best times, and the design's S times.** `kTimes` is still
   placeholders, so the letters are not comparable between trials. Record a
   best time per trial in the save slot (with the casual flag) and show it on
   the trial list; that is what makes a rank mean anything, and it comes
   before trial 5's unlock rule, which is four S ranks.
2. **Achievements for the mode.** The design ties them to the trials and the
   list has none. The mode already logs `[tt] finished … rank …`, which is what
   the watchers read, so a first set (finish a trial, S each trial, all
   upgrades) is a small addition.
3. **The mode's own font and art.** The timer, `START!` and the rank letters
   are platform overlay text in this pass; the design's mockup wants the game's
   font, the rocket styling and a results screen. The same rendering serves the
   trial list, so it pays for itself.
4. **Trial 5, the whole game.** The unlock rule (four S ranks), five hit
   points, no saving, no cutscenes, and warping to any activated gate from the
   map screen: the map-screen change is gameplay of its own, which is why this
   is last and not first.
5. **Test coverage for the mode.** Time-trial frames in `captures.json` (the
   start banner, the fail and rank screens) so the visual check guards it, and
   `fake_launcher.py` cases for the menu row and its page — including that
   `BONUS` still opens the trailer, the regression this row was added to avoid.
