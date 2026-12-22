# Changelog

## v1.1.0-beta

### New

- Hitborder styles are presets now: pick one in Visual, then change any of its colours (with transparency) and line widths under Hitborder colours. Reset to preset brings it back
- New hitborder preset NaN's V4: like V1 to V3 in other colours, a blue hitbox edge, a red area for the centre of the icon, a green path

### Changes

- Without CBF, counter rows with several numbers show the lowest one and a plus: 5-6 is 5+ now (the last row stays <12)
- A new look for all windows of the mod: a blue to violet background that turns slowly, and new button colours
- The frame window limit can go below 11 frames now, down to 1
- Clicks right before the end of a run (a death, Stop, the end of a macro) are counted now. Before, a click needed the next click and 90 more frames after it and was left out. Now its shifts only have to live to the end of the run, and the window gets `?`: it can come out wider or narrower than it is, because the clicks and gameplay after it can matter
- Counting is faster: the same set of moved clicks is not simulated twice in one count, and trials skip the work that only draws or plays sound (colours, gradients, shaders, particles, trails, death effects, finding the place in the song). The results do not change
- Counting is faster in levels with much decoration: the level opens again without it for the count (and Deep Count, and hitborders), then opens again as usual, paused. If the run does not replay the same way without decoration, it is counted in the full level as before
- The counting screen changes 4 times a second instead of once
- The path of your icon is saved together with a recording, a saved run and a stopped count, so a count after a restart is checked against it as exactly as one right after recording. Older files do not have it and work as before
- When a count stops because of an error, Record/Play shows at which click and what to do, and the i button next to it opens the full reason
- The next step stands out in Record/Play: Record, then Count Windows, then Replay slowly gets brighter

### Fixes

- The game did not pause at the end of a count that was started after the end screen
- Deep Count right after a count could warn about a wrong TPS although it was right
- The level with its checkpoints was seen for a moment before the counting screen, and again between the count and Deep Count
- Count Windows or Deep Count started from the end screen of a beaten level sometimes ran at normal speed, without the counting screen, until you paused and went on
- Levels with teleports that pick one of several exits at random could not be counted, like the minigames of Glungus Adventures: the replay took another exit than you did. The exit is part of the recording now. Attempts recorded before this version do not have it and need to be recorded again
- An attempt from practice mode that could not be replayed is now tried once more with the same respawns you had, because a practice checkpoint does not bring everything back
- Area triggers with random variance come out the same every time the level is opened, so a saved run still matches after a restart

## v1.0.1-beta

### Fixes

- On GD 2.2091 the pages of the TC menu (Main Settings, Visual, Counters and the other settings tabs) were shifted down and to the left

## v1.0.0-beta

The first beta: most of the mod is done and tested.

### New

- A new TC menu with tabs on the left: Record/Play (the buttons, sorted into Count and Counted run), Saved Runs, Main Settings, Visual, Counters, Sound, Deep Count, Advanced and Folder. Every setting is in a tab, so the settings window is not needed. Clear Results is a red button that asks first
- Your own counter rows: Counters > Rows. Split cuts a row in two (0-1 into 0-0.5 and 0.5-1, or more rows above 10), the arrows move the edge between two rows, Join makes them one again. For windows in fractions of a frame and in whole frames, each on its own. The counter, the graph and the replay card use them
- Counters > Layout: the order of the rows (largest or smallest first), the side of the counter, and the corner and side of ms/Hz and of % and L*, with a small picture of the screen
- Hitborders styles, picked in Visual with a picture of each one, also while the hitborders replay is paused: NaN's old (orange only), TurnaGD's gaps (green, light red, red, blue path), Real Hitborders (every hitbox grown by yours, your icon a point), NaN's V1 (black where your hitbox cannot be), NaN's V2 (red there) and NaN's V3 (the one before)
- Always record: records every attempt without pressing Record and keeps the one that got furthest. Count Windows asks whether to count the best or the last attempt
- A count that is stopped (Stop, leaving the level, closing the game, an error) is kept. Count Windows asks to go on with it from the click where it stopped
- Training of releases: the game waits until you hold the button, then you let go at the right time
- Training of sections: Section in the graph, tap the first and the last click, then Train. In a row: all of them every try. One by one: each click until you hit it, then the next
- More macro formats: zBot `.zbf`, Mega Hack `.mhr` and `.mhr.json`, ReplayEngine `.re` to `.re4`, TASBot `.json`
- Level database: Saved Runs > Level database lists the counts other players uploaded for the level; Get saves one as a saved run. Upload a run sends one of yours, signed with your GD account (Argon); it shows for everyone once it is checked. On GD 2.2091 this needs the Argon mod. GDPS levels (through Server API / GDPS Switcher) have their own list per GDPS; Argon cannot check GDPS accounts, so their names show as not confirmed
- Deep Count checks every click without it too: a press with its release, a release with the next press (you keep holding). If the run survives without it, the click is not needed and is not counted
- Deep Count also measures every click held longer and shorter. When the hold changes its window, it gets ~ like a click that depends on the previous one

### Changes

- Hitborders are no longer experimental
- In the hitborders replay your icon is half see-through and its trails (also the wave trail) are hidden
- The white path of NaN's V3 is more see-through, so what is behind it shows
- Light red of TurnaGD's gaps and the hitbox sizes of Real Hitborders need hitborders made with this version or later

### Fixes

- Pausing a replay could let go of a held button, so the replay died
- After you edited the level, Count Windows counted the attempt from before the edit, so the replay died with a wrong TPS or practice mode error. Editing the level now drops that attempt
- Lag right after a count could make the TPS check think the TPS changed
- Train section > In a row crashed the game
- Pausing while frame windows were counted dropped the game to about 1 FPS. Now the count waits while the game is paused
- With Click Between Frames the same window could come out 0.01 or 0.02 frames different from run to run (3.38 in one, 3.40 in another, shown as 3.3 and 3.4): the tested timings started at your click, so they fell differently every run. Now they are on the same grid in every run

## v0.4.2-alpha

### New

- Errors say in plain words what went wrong and what to do (another TPS, a hack, practice respawns, another mod that changes checkpoints), with a Copy error button that copies the exact error, the game and mod versions, the level and the loaded mods
- The TPS the game really runs at is measured: a count warns when it does not match Physics TPS, and an error says which TPS to set
- When you die in an attempt, the click that caused it shows its ring and how many frames late or early it was (or that it was not pressed)
- What you recorded on a level is kept when you leave it or close the game, until the next launch, a new recording or a saved count
- Info buttons in the TC menu explain the buttons and the options

### Changes

- The counter, rings and ding no longer show in your own attempts by default, only in the replay ("In attempts" in the TC menu turns them on)
- Counted runs are saved by default
- The replay hides the progress bar and the FPS and shows the percentage in the middle
- No intro skips the title card before the replay too, not only before the hitborders
- The settings are grouped: the technical ones are under Advanced, with a note to leave them as they are

## v0.4.1-alpha

### New

- Settings for the colour contrast of the click rings and of the counter

### Changes

- The default frame window limit is 12 instead of 17: counting is faster. A limit you set yourself stays
- Counting is faster: the game draws about one frame a second while it counts, and the counting screen changes once a second. The estimated time is worked out every 5 seconds and counts down in between
- A warning in the main menu when Attempt Playback is on: together with TrycsCounter it crashes the game for now
- The counter colours are plain again and the click rings a little less bright (both can be set now)
- The counter shows its unused rows again by default

### Fixes

- A count could get stuck for good, checking the same practice checkpoint again and again (the game looked frozen)
- GD 2.2091: the lists of the TC library and Saved Runs were shifted down and to the left, with the level names cut off

## v0.4.0-alpha

### New

- Update check: when a new version is out, a window shows its changes when you open the game. Update downloads it, then restart now or later. Can be turned off in the settings (Check for updates)
- Export and import of runs as .tfwc files in Saved Runs. An imported run belongs to the level you opened it for, so runs work on a copy of a level too
- New hitborders look: red where your hitbox can be, orange where the centre of your icon can be, white the path you played as wide as your hitbox, with its centre line, dots at presses and rings at releases. The path grows as the replay plays. The editor shows the same. Red needs hitborders made with 0.3.2 or later
- Layout of the hitborders replay: grey-blue background, black blocks and spikes; orbs, pads, portals and speed changes keep their colours. Decoration and objects you cannot touch are hidden, hidden objects you can touch are shown
- Counts and replays start where the run started: a moved Start Pos is no longer an error, the nearest one is used and the player is put where the recording began. The Start Pos you chose comes back afterwards
- The counter shows only the rows the run uses, like NaN GD. The Unused counter checkbox in the TC menu shows all of them

### Changes

- The Frame Gaps checkbox is gone
- Rings is now Hitborder rings, with an info button that explains the colours
- Colours of windows like NaN GD: each number has its colour (0, 1, 2 and so on) and turns into the next one late, and the colours go on past the last row up to 20 frames. The bar under the top row's < has an outline like the text
- Decimals of CBF windows: two below 3 frames, one below 10 frames, whole frames above (settings Two decimals below and One decimal below; Digits of hard and easy clicks are gone)
- The text of the replay intro fades in over 2 seconds and fades out over the last 2
- The counter is a little more saturated, the click rings and their numbers a little more still, and the counter pulse is closer to NaN GD: the row turns white at once and takes half a second to get its colour back, with a short white flash and a thin grey outline that spreads out
- New defaults: frame window limit 17, ding pitch step 1.3

### Fixes

- After a count, your own attempts from another Start Pos played the dings and rings of the run
- A release right after a press that does not matter showed a tiny window with + (like 4+). Its early side now moves the whole tap, so it shows the real window or none
- Live Counter could break recording, counting and replays; it now pauses while they run
- When the last trial of a count reached the end of the level, the game did not pause behind the result window

## v0.3.2-alpha

- Frame Gaps look for hitborders: a checkbox in the TC menu (with an info button) draws them like Frame Gaps: green where you can be and survive, red deadly or unreachable, light red reachable but you die later, blue the path you played. Areas and path are as wide as your hitbox. Only the look changes. Light red and the hitbox width need hitborders made with 0.3.2 or later
- Rings checkbox: shows the rings with the frame windows of your clicks in the hitborders replay too
- No intro checkbox: starts the hitborders replay without its title card. The title card now explains the colours of the chosen look
- Show hitborders in the editor pause menu: draws the hitborders of the level's counted run in the editor, in the look chosen in the TC menu
- Fixed: the Deep Count and Symbols texts did not fit on the screen
- Fixed: frame rings, hitborders and the trail were drawn in the wrong place while a mirror portal turns the level

## v0.3.1-alpha

- A press while the button is already held by another key or the mouse is recorded as its own click, like the game takes it. Before, the count stopped with "the replay left the recorded attempt" where two keys use two orbs. Such runs have to be played again; macros with these presses work too

## v0.3.0-alpha

- GD 2.2091 (Geode 6). GD 2.2081 is still supported: pick the file for your version
- Hitborders are made another way: while the run plays, copies of the player try holding and releasing at every step, and the band is everywhere they can be and still live through the rest of the run. It fills whole corridors up to the walls and around saws, no longer breaks off at clicks and has no 16-frame limit. They need only a normal count now. Hitborders saved before 0.3.0 have to be made again
- Live Counter knows D, J, S, H and F blocks, so it no longer dies where a wave slides along blocks
- The end screen has the TC button next to the other mod buttons instead of "Count Frame Windows", so the edit button of your own levels is free again
- Deep Count can start without a count: the frame windows are counted first, then Deep Count runs right after
- Saved runs keep the mod version that counted them ("before 0.3.0" for older ones). Runs from an older version get a Recount button: the run is counted again, with Deep Count if it had one, and the new count replaces it
- The progress shows the correction runs next to the trials, so a count that re-times later clicks no longer looks stuck
- The log says where the time of a count went: level resets, game steps, drawing
- Smaller note when recording starts

## v0.2.3-alpha

- L* w/ Nerves (NaN GD's nerve model) in grey next to L* at the end of a replay. Linked L* moved to the run stats
- L* counts the attempt up to the last click of the level, also when that click is not shown, like NaN GD
- Edges that survived only by coming back near the path are tried again strictly, so windows are exact without `?`
- A click that can move all the way to the next click on the same button shows its measured window with `+` instead of being hidden
- The counter and L* stay on screen during the level-complete animation
- A moved tap whose release dies can hold longer or shorter, like a player would: late taps no longer get a tiny window
- Ship, wave and swing: a click re-timed to save a moved one now moves alone, so it can undo the height change. Release windows no longer depend on where in the corridor you flew
- Ship, wave and swing: a moved click that would crash before the next click can be saved by that click coming earlier or later (after the reaction time), like a player steering. It tries the timing that brings you back onto your path first, then half frames around it
- The name field of Save Run starts empty with the suggested name in grey: deleting the suggested text could crash the game
- Without 2-player mode the second player's button counts as player 1 when recording (practice respawns sent it as a separate input), and a press and release the game sends together right after a respawn are not recorded
- Fixed counts that could hang when a player died right after a reset
- Deep Count re-measures are always strict
- Auto step uses half frames only for runs played with Click Between Steps
- Left and right buttons are not recorded outside platformer levels

## v0.2.2-alpha

- Linked L*: in grey next to L* at the end of a replay. The same model, but a timing error carries over to the next clicks, so spams are easier. With two keys in turn (alternate) each key is linked only to itself
- New recordings keep their random: random triggers, spawn delays and the rest play the same in the count and the replay
- Fixed counts stopping after a practice respawn when you kept holding: orbs used in the life before work again, and the held button is recorded

## v0.2.1-alpha

- Fixed respawns while recording: they no longer put `?` on every click after them or stop the count
- Fixed very slow Deep Count on levels with duals
- Beating the level stops the recording, and you can count that run later
- Saved runs no longer load by themselves when you enter the level
- The last count can be deleted, and goes away once you save it

## v0.2.0-alpha

- Hitborders (experimental, after Deep Count): a replay in layout mode that shows where the players can be around every click, with a trail behind them and only the coloured counts
- The replay intro looks like NaN GD's, and shows "Raw Precision (24h) in σ/s" instead of the number
- Counter colours without CBF like NaN GD's: 1, 2, 3, 4, 5-6, 7-8 and the rest
- Marker colours blend between frames (0.5 is between pink and red)
- Training goes to the click sped up instead of playing the level up to it
- 2 player mode. In duals the marker is on the lower player, or on the other one when Deep Count finds its click more than 2 frames harder

## v0.1.2-alpha

- Fixed a crash when counting a long level (the fix in v0.1.1-alpha crashed the game once a count passed 50 checkpoints)

## v0.1.1-alpha

- Fixed counting on long levels: GD keeps only 50 practice checkpoints and drops the oldest ones, so after 50 the count loaded the wrong checkpoint and stopped with "After loading the checkpoint the level clock is at raw tick ..., expected ...". Counting now keeps all of them.

## v0.1.0-alpha

- First alpha
