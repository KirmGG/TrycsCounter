# Changelog

## v1.2.0-beta

### New

- Decimals at the bottom of Record/Play: how many digits after the point the next count measures, 0 (whole frames), 1, 2 or 3. It does not matter anymore if the run was recorded with Click Between Frames or without it. The default is `.x`
- Shorter numbers are set in Visual: below how many frames three, two and one digits are written. Off by default. They are rounded now, not cut: 1.917 is written as 1.92, not 1.91
- L* values in Counters, and L* in the stats of a saved run: L* with nerves, fatigue, CPS and every mix of them, like NaN GD's calculator. Respawn time, target time and the three constants can be changed, Defaults brings them back
- Saved runs that were counted with other decimals than the ones picked now have a Recount button
- Silicate `.slc` and `.cml` macros can be counted
- NaNDL in the stats of a saved run writes a file that NaNDL's calculator can import
- Anti-CBF clicks get `*`: in some levels a click works only exactly on a frame, because hidden objects stop when you press. Only clicks that set off a trigger at once are checked. Their windows are always whole frames
- Run editor: the button with the tools in Saved Runs and in Record/Play (there also for an attempt that is not counted or saved yet) opens the level like GD's editor, with your path and every click on it. Move, add and delete clicks, change their player and button, type a window by hand or hide it, undo and redo, then save it as a new run or in place of the old one. The level itself is never changed
- Find in the run editor measures a click you cannot pass yet. Pick your rough click, or tap the place for it on the path, and press Find. The level opens and tries the click up to 30 frames earlier and later, between frames too, down to 0.001. Then the editor opens again with the click in the middle of its window. It says how early or late you were, how far the icon gets, and if the click works only with Click Between Frames
- Noclip runs are counted without noclip: where the icon touched something, Count Windows moves the clicks around it to a timing that gets through, up to 30 frames away, then counts the run. The end of the count says at how many places clicks were moved and by how much. If no timing gets through, turn noclip on for the count: that place is left out then. A saved noclip run stays as it is, its recount is a new run
- Note in the run editor: write any text for a click, and the replay shows it at the top when it gets there. It can start from the notes Deep Count makes: a range, two windows, an easier approach, its own timing or Anti-CBF. Tap a number in the note to change it, a number like `(0.418)` gets the colour of its window. Notes of Deep Count can be changed or removed too, and a recount keeps what you wrote
- Runs changed in the editor say `edited` in Saved Runs and get a Recount button. They cannot be uploaded to the level database or get Deep Count until they are counted again

### Changes

- Deleting a run in Saved Runs has the delete button of the game instead of a red X
- The settings Window precision and CBF precision are gone, Decimals replaces them. Click Between Steps runs are not counted in half frames by themselves anymore
- Count Windows is more exact than Deep Count was before: when the first 40 tries to save a moved click with the clicks after it are not enough, up to 160 more go on from the runs that came furthest, down to half a frame. Windows of a jump before several orbs were too small. Clicks where the first tries are enough take as long as before
- Deep Count measures every shown click again, releases too, with up to 2000 more tries of this kind, down to a quarter of a frame. Hard clicks take longer
- Tries that saved a click at one timing are the first ones at its next timing
- Triggers that spawn particles, change the background or ground, or control shaders are off while counting. Layout mode leaves them out too, and area fade and tint
- Counting and Deep Count are faster: a try stops as soon as it is in the same state as an earlier one with the same clicks left, and takes over how that one ended. Letting go in the air at another time, for example, changes nothing on a cube
- Levels with area move, rotate and scale triggers count faster: blocks that cannot come near the player are left where they are. The replay before the count checks how far the blocks really go, and all of them are moved if that does not fit
- Deep Count depends much less on your click pattern. When a window changes with the click before or with a hold, it shows the average over all their timings, not the window your own timing gave. Two runs of the same level get closer numbers this way. The note under the click says `On average`, and if it depends on the click before, on the press or on how long you hold
- Deep Count also tries how long the previous click was held, and clicks that are free with your timing but not with another one
- L*, the counters and the hardest click in the menu use these average windows too
- Deep Count also measures releases with their press at other timings
- Windows that change by less than 0.02 of a frame with the hold count as the same window in Deep Count: no `~` and no note for them
- Area, enter and follow triggers with variance move each block the same way in every attempt now. The game picks new random numbers at every reset, so a count met the blocks at other places than your run did
- The setting Check edges in Deep Count is gone: Deep Count measures every window strictly now, so its edges need no second check. Runs counted before need a Recount for the new windows
- No zeros at the end of a window anymore: `2.2` instead of `2.20`, `1.5` instead of `1.500`
- The ding below 1 frame: before, 0.1 sounded the same as 0.9. Now it gets lower three times as fast as above 1 frame
- The mouse cursor is hidden while the intro card is shown
- The intro card and the counter rows show fractions when the run was counted with decimals, not when it was recorded with CBF

### Fixes

- Wrong windows for a whole level when one click with Click Between Frames came just after an orb: the replay used that orb and your attempt did not. The count then went on with every click half a frame late, so most windows were too small. Clicks are now given at the same moment as Click Between Frames gives them. Recount runs whose windows look too small
- Hitborders showed places you cannot survive from, mostly in ship and wave: too low to climb out in time, or too high to dive in time. Make the hitborders of a level again to get the right ones
- The title card of the hitborders replay always explained the colours of NaN's V3. Now it names the colours of the picked preset, with your own changes
- A replay that only gets through the level with a correction after many of its clicks is not used for counting anymore
- Runs from a Start Pos: when the level opened again for the count, or the run began at another Start Pos than the chosen one, the count could begin with the speed, game mode and triggers of the level start. It then ended at once without windows, showed wrong ones or was repeated in the slow full level. Count such runs again
- Counting could turn slow in the middle and stay so: after three checkpoints that did not work the level was drawn again until the end, even when that changed nothing. Now it is checked first if drawing helps
- With the Death Tracker mod: the runs of a count were saved there as your deaths, thousands at once, and pausing the level could then hang for a second
- Runs recorded with a trajectory hack on (Show Trajectory in Mega Hack) counted at once without windows, and their replay jumped to the end of the level. Runs you already recorded this way work now too
- Counting a macro or an edited run that beats the level could stop with "The practice checkpoint list does not match"
- Ship, wave and swing: the last click of a run was only checked until just after its release. A release that matters had no window, and its press got a too wide one. Both are checked as far as every other click now. The last click of a run is measured with the hold that gives it the most time, so its window does not depend on how long you held
- In runs that reach the end of the level a try could get a result without being played, so a window near the end could be cut in half or too wide
- A click on the ground in the first 0.003 of a frame worked one frame later, so a spider window of 1 frame came out as 0.996 and 0.003
- GD 2.2091: Show frame windows and Show hitborders can be switched in the editor again. This GD has no such options in the pause menu anymore, so they are buttons on the second page of the View tab
- When you die, the shown error of the click was off by up to a frame with Click Between Frames, because the part of the frame was left out
- Releases outside their window are explained after a death too, not only clicks
- Counting was very slow in levels where area triggers with variance move the blocks you touch: every checkpoint was thrown away and each try ran from the start of the level. Record and count such levels again, their windows could be a little off
- Runs with dash orbs sometimes could not be replayed or counted: after a dash the game turns the cube or ball by drawn frames, so its angle was different every time, and a turned orb later in the level could be missed by it. The replay and every try use the angle of your run now
- When a run cannot be replayed, the error details say what killed the replay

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
