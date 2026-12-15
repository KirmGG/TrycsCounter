# Changelog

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
