# Dual Disc Preview

The regular Windows launcher can use the supported Xbox 360 and US PS3 (BLUS30028) disc images together. Keep both images and all generated game files local.

## Playing

Under Settings → Content, import both discs once and select Dual Disc campaign. Click Apply and Play, then start New Game. A prepared installation only needs the checkbox. Dual Disc adds 30 recruitable golems and two story scenes. Cores come from shops, chests, encounters and story rewards. Imported game data is still being playtested.

Dual Disc keeps its slots in `DualDisc` inside the selected save folder and uses `.local/dual-save-backups`. To return to original saves, close the game, clear Dual Disc and apply. Keep the two sets of saves separate. The scenes-only option uses original saves.

Open Main Menu → Golems between Item and Map. All shows the 135 recruitable golems in Dual Disc or 105 in the base campaign. Recruited and Missing track the loaded campaign. Added lists the 30 imported golems. Mouse wheel or up/down moves between entries, left/right changes pages and X cycles filters. Right-click or B returns.

F7 toggles automatic dialogue during the session. Set its startup preference in Settings → Display. It waits for the text to finish and gives longer lines more reading time. The timer does not track voice duration. Press the mapped Y button during action playback to cycle 1×, 2× and 4×. Holding it changes speed only once.

## Story checks

| Scene | Where to check | Expected result |
| --- | --- | --- |
| 05 | Early festival sequence, from the commercial district golem room to the ruined district | A roughly 54-second scene plays before the next map. The next area should load normally. |
| 06 | Late story, Queen of Ice castle to the Golem War battlefield | A roughly 70-second scene plays before the next map. Check subtitles and the next story event. |

Check both playing to the end and skipping. Record the selected voice language, frame rate, audio sync, and whether control returns. If a transition stalls, exit and disable extra scenes before loading the earlier save. Preview saves are independent of the main build.

## Implementation and remaining work

- The imported scenes use 720p WMV3 video and stereo WMA audio. Both language versions were decoded end to end outside the game. In-game playback, language selection, subtitles, skipping and progression still need confirmation.
- The Xbox Lua scripts retain all functions except ON_WAIT_0013 in m01_01_00 and ON_WAIT_3007 in m86_03_00. The replacements call the existing movie function with the same eventual map destinations. The importer checks both inputs and the output hashes.
- Each campaign pack has a report.json with the seven scene assets and the converted campaign files. The dual view links those files and unchanged Xbox assets. Do not edit the linked files. The game reads the converted portraits and skills directly from that view.
- Verify recruitment, synthesis, save/reload and progression in normal play. The campaign tests validate data and scripts, not a full playthrough.
- There are 70 extra map sequence file paths. They can include variants and unused events. Their unique duration is unknown. A further script references movie 07, with no corresponding movie07.pam on this disc.
- The first import downloads a verified imageio-ffmpeg 0.6.0 Windows wheel from PyPI and builds the encoder using the Xbox setup tools.
