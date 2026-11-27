# Time trials

A speedrun mode: five trials, the first four ending on a boss, the fifth on the
whole game. This is the first pass — the mode's machinery, the four boss
trials' scenes and trial 1 playable end to end — and it is entered with a
developer switch until the menu entry exists.

## The trials

A trial starts five areas before its boss's area, at that area's first scene,
and ends the moment the boss dies. The scenes come from the area table
(`sAreaTable`, `src/Game/zScene.cpp`), so the five-back rule is what the game's
own order says rather than a hand-picked list.

| # | Trial | Starts in | Ends on | Status |
|---|---|---|---|---|
| 1 | The Black Knight | `I001` (area 19, five before `O008`'s area 24) | Black Knight, `O008`, subtype 41 | playable |
| 2 | The Green Ghost | `E007` (area 4, five before `G009`'s area 9) | Green Ghost, `G009`, subtype 42 | scenes set, same machinery |
| 3 | Redbeard | `L011` (area 13, five before `W028`'s area 18) | Redbeard, `W028`, subtype 43 | scenes set, same machinery |
| 4 | The Mastermind | `O005` (area 24, five before `S004`'s area 29) | the Mastermind's `zVar` flag | scenes set, same machinery |
| 5 | Full game | the hub | all four bosses, all upgrades | not built |

Trial 5 is the design's unlock-after-four-S-ranks run. Its rules are unlike the
others (start with 5 HP and 100 snacks, no saving, no cutscenes, warping to any
activated gate from the map screen), and the map-screen warp is a gameplay
change of its own, so it is a later pass.

## A run

- The design's rules for trials 1–4: **one hit point**, **all upgrades**, and
  the warp gates open.
- The start screen: a dimmed screen, the trial's name and `START!`, and the
  clock in the bottom right. After three seconds of play the banner clears and
  the clock starts; it shows minutes and seconds, as the design asks.
- A death is the end of the run: the fail screen shows the time and offers
  **A retry** (back to the trial's first scene, rules back on) and **B main
  menu**. The clock is stopped from the moment the hit point is lost, so
  nothing done while the screen is up can improve the time.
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

`PC_TIMETRIAL=<1-4>` starts that trial's run when the game boots: a new game in
the trial's first scene, with the rules applied as play begins. It is not a
cheat — a run counts for the leaderboards when the achievements are tied to it —
but the test override below is.

`PC_TT_SCENE=<id>` starts the trial at a given scene instead, for the harness:
it lets a run reach a boss without playing five areas first, and is a scene jump
like `PC_SCENE`, so the session is marked casual.

## Achievements

The design ties achievements to the mode; none are in the list yet. The mode
reports its own log lines (`[tt] trial 1 …`, `[tt] finished …, rank …`,
`[tt] failed …`), which is what the harness checks.

## Testing

`pc/tools/fake_launcher.py` runs two processes: trial 1 at the knight's scene
with `PC_BOSSKILL`, which must log the run starting, a non-zero time and a rank;
and the same with `PC_HURT`, which must log the run failing. The clock holding
still after a death is visible in the log's `failed … after` seconds.

## Not built yet

- The menu entry (a Time Trial page beside New Game and Load Game), and the
  unlock rule for trial 5.
- The full-game trial and its map-screen warping.
- The snack gates and locked doors: the design opens them so a run cannot be
  gated on collecting; the mode opens the warp gates only.
- The timer and banners in the game's own font and art, and the rocket/START!
  styling of the design's mockup — the first pass uses the platform's overlay
  text.
- Recorded S-rank times.
- Achievements for the mode.
