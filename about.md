# TrycsCounter

<co>This mod is in Beta and is being actively developed.</co> Found a bug or have an idea how to make it better? Message me on Discord: <cy>kirmgg</cy>

## What is it

The Frame Window Counter a lot of people know, made as close to NaN GD's as possible. It shows how many frames you had for every click in your run: rings with the window at each click, the counter, the ding and L*.

For even more accurate results, run <cg>Deep Count</cg> after the normal count. It takes longer though.

## How to use

1. Pause > <cy>TC</cy> > Record/Play > **Record** (it turns on practice mode), then play an attempt
2. Pause > <cy>TC</cy> > **Count Windows** and wait (don't click while it counts)
3. Press **Replay** and watch your run with all the windows
4. Optional: <cy>TC</cy> > <cg>Deep Count</cg>

**Decimals** at the bottom of Record/Play sets the digits after the point for the next count: 0 (whole frames), `.x` (default), `.xx` or `.xxx`.

## Features

- Counts your own attempts (normal mode, practice, noclip) or bot macros (`.gdr`, `.gdr.json`, `.gdr2`, zBot `.zbf`, Mega Hack `.mhr` / `.mhr.json`, ReplayEngine `.re` to `.re4`, TASBot `.json`, Silicate `.slc`, xdBot `.cml`)
- You pick how exact the windows are: whole frames, or up to three digits after the point (2.345). It works for any run, recorded with Click Between Frames or without it
- <cg>Deep Count</cg>: clicks that depend on the previous one, split windows, easier approaches
- Replay with an intro card, like in NaN GD videos
- The counter, the rings and the ding can show in your normal attempts too (Main Settings > In attempts, off by default)
- Graph of the run and click training: practise any hard click from a checkpoint
- Saved runs, and a library in the main menu with every level you counted. Runs from an older version of the mod can be counted again with one button
- A run editor that looks like the level editor: move, add and delete the clicks of a run, or set their windows by hand (the button with the tools in Saved Runs and in Record/Play)
- Notes for clicks in the run editor: any text, or the notes of Deep Count with your own numbers. The replay shows them at the click
- Find in the run editor: the window of a click you cannot pass yet, from a rough click
- Noclip runs: where you touched something, the clicks around it are moved to a timing that gets through, then the run is counted. If no timing gets through, turn noclip on for the count
- Show frame windows and hitborders right in the editor
- Hitborders: everywhere you can be without dying, in seven preset styles with a picture of each, every colour and line width can be changed
- Your own counter: split or join its rows, pick their order and where ms/Hz and % / L* go
- Level database: get the counts other players uploaded for a level, or upload yours (checked before it shows)
- L* w/ Nerves next to L*, and a window with L* in all of NaN GD's models: nerves, fatigue, CPS and every mix of them, with your own respawn time, target time and constants
- Linked L* in the run stats: a timing error carries over to the next clicks, so spams count easier
- Export of a run for NaNDL's calculator
- When you die, the mod shows which click or release killed you and how early or late it was
- 2 player mode and duals
- Live Counter <cr>(experimental)</cr>

## Symbols after a window

- `~` depends on the previous click or on how long you hold it
- `-` the window is split in parts, the click works again after a gap
- `!` `!!` `!!!` swift, double swift, triple swift click
- `^` there is an easier way to time the clicks before it
- `*` anti-CBF: the click works only exactly on a frame
- `+` the window hit a limit and can be wider
- `?` <cr>might be inaccurate</cr>

`-` and `^` come from <cg>Deep Count</cg>. During the replay, clicks like these get a short note at the top right.

## How it works

**Recording.** The mod saves every press and release exactly as the game got it, including where between physics steps it landed with CBF.

**Counting.** First the mod replays your whole run and checks that it matches your attempt, placing checkpoints along the way. Then it goes from the last click to the first: loads a checkpoint, moves one click earlier or later frame by frame, and checks if you would still survive. The window is how many frames in a row pass around your click. With decimals the edge is then searched inside the last frame, and a click between two physics steps is played the way Click Between Frames plays it. How the run was recorded does not matter.

**Survival.** A moved click is fine if you survive until the next click and a bit more. If you die only after the next click, the mod tries to fix it with the next clicks, like a real player would. In ship, wave and swing you only need to survive until the next click, because you steer all the time there. The last click of a run is measured with the hold that gives it the most time.

**<cg>Deep Count</cg>.** Measures every window again strictly, with up to ten times more tries to save a moved click with the clicks after it, measures each click with the previous click timed and held differently and its own hold longer or shorter, shows the average of these windows, leaves out clicks the run does not need (they are not counted), looks a few frames past the edges for a second window, and searches for an easier approach on hard clicks.

**Hitborders**. The run plays once while copies of the player try holding and releasing at every physics step; copies that die are dropped, and so are places from which every way on dies. Then the run is replayed in layout mode (grey level, black blocks, no decoration): red is everywhere your hitbox can be, orange everywhere the centre of your icon can be, white is the path you played with dots at your clicks, and the counter shows only its coloured numbers. The copies see the level as your run plays it: blocks, hazards, D, J, S, H and F blocks, orbs (dash, spider and teleport orbs too), pads and gravity and teleport portals they use themselves; mode, size and speed portals and gravity triggers they take from you when you go through them, and a copy that misses such a portal is dropped, like one that leaves your screen. Show hitborders draws them in the editor: it is in the editor's pause menu on 2.2081 and on the second page of the View tab on 2.2091.

**Linked L\*.** L* treats every click as a separate coin toss. Linked L* lets the timing error carry over: if you rush one click, you rush the next ones too, fading over about a quarter of a second. So a spam is easier than L* says. Every key keeps its own error, so an alternate spam with two keys is linked less.

**L\*.** How precise you have to be to beat the run in 24 hours, by the formula of NaN GD's list (NaNDL). Every number comes from the counted windows and the exact times of the clicks. Clicks wider than the frame window limit are left out.

**Speed.** While counting, the game runs much faster than normal (how fast depends on your CPU), the level is hidden and decoration is turned off. A level with much decoration opens again without it for the count, and as usual after.

## Limits

- GD 2.2081 and 2.2091 on Windows, Android and iOS, no platformer
- <cr>Random triggers can break the count</cr>: the mod warns you about them
- Turn off Physics Bypass in Click Between Frames
- Respawning in practice while recording can make clicks after the respawn get `?`
- Clicks right before the end of a run get `?`: they are checked only up to its end

## Credits

The checkpoint tick restore follows the approach of [Frame Window Counter](https://github.com/hyper-5/frame-window-counter) by hyper-5. The counter look is based on NaN GD's videos.
