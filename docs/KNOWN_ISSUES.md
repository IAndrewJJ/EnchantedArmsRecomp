# Known issues

## Gameplay reports under investigation

- [South Hall combat stall (#2)](https://github.com/IAndrewJJ/EnchantedArmsRecomp/issues/2). The first hit of **Blow** can leave animations running without advancing the turn. On Windows 0.5.9, press **Shift+F6** once while stalled. At 60 FPS this temporarily switches to 30 FPS. At either rate it requests a battle timing record. Note whether the turn resumes and whether Y fast-forward changes anything. Press Shift+F6 again to return to 60 FPS if that was your selected rate.
- [Londinus Plains ladder crash (#4)](https://github.com/IAndrewJJ/EnchantedArmsRecomp/issues/4). The game can close on the climb from the military base toward Forest South. The Windows build now registers seven missing callbacks. Their connection to this scene is unconfirmed. If it still closes, record the exit code and last EA map request or fatal error in the newest .local/runtime/boot log. For a Windows crash event, run the PowerShell script scripts/collect-crash.ps1 within two hours and check .local/logs for the report.

Please review excerpts for personal information before sharing them. No files are uploaded automatically. Neither gameplay report has a verified fix yet.

## EA-001 — Invisible NPC models in the opening cafeteria

The local preview fixes a division by zero in the character appearance calculation. The game divides the chosen palette index by the number of options minus one. A single option now uses coordinate zero. All other palette choices keep their original behavior.

On Dual Disc Data 4 at 60 FPS, the same cafeteria conversation showed **The Diet Doctor** in the world and in the dialogue close-up after the fix. **Flirtatious TFC Member 063** also received valid palette coordinates on reload. Check that character visually on the next pass.

## EA-002 — Smiling Salesgirl model is invisible at the festival

The Smiling Salesgirl uses a single-option palette covered by the cafeteria fix. Verify her world model and dialogue close-up at the festival.

## EA-003 — Dark or black patches on multiple NPC models

Status: reported October 22, 2026; investigating. No fix confirmed.

The tester reports that parts of multiple NPC character models appear black where another color is expected, especially **Toya and Makoto** in the opening sequence and some NPCs at the festival. Whether patches move with the camera is not yet established. This symptom is distinct from the two invisible NPC reports; a shared renderer cause is unconfirmed. The current installation records Original 1x scaling, game filtering, zero texture-detail bias and original frame pacing, so the initial investigation must include a baseline renderer comparison rather than assuming the new detail/FPS settings caused it.

## EA-004 — Experimental FPS modes can accelerate gameplay

Current launcher 0.5.1 offers only **30 FPS · Stable** and **60 FPS · Stable**.
The player now reports about three hours of steady upscaled 60 FPS gameplay with
few first-use ability/effect dips and no visual issues in that span. Higher caps
have been removed from the launcher. Full campaign timing validation continues.
The history below describes the original defect and earlier testing.

Status: **60 FPS preview, partially validated in 0.4.2 / native 0.3.3**. Earlier builds only removed the console throttle and could accelerate gameplay, matching [upstream reports](https://github.com/xenia-canary/game-compatibility/issues/2). The new build corrects exploration/interface/menu steps and independent texture UV scrolling. Player testing in the opening area reports normal character movement, the menu background and runic-wall animation at 60 FPS, followed by an observation of no speedup or very little.

This is not campaign-wide validation. Battles, scripted sequences, transitions and higher rates remain unverified. Original remains the default and fallback if timing looks wrong. Movies retain their source cadence. Existing players must rebuild their native game; a launcher-only update cannot fix the old executable. See [timing details](TIMING.md).

## EA-005 — Launcher process runs without a visible window

Status: reproduced and fixed in 0.3.2. The launcher started on a build/sandbox Windows desktop. Session-scoped instance events forwarded later interactive launches to that hidden instance, which acknowledged them without displaying a window on the user's desktop. Version 0.3.2 includes the window station and desktop in instance identity. The updated launcher was opened and visually verified on the interactive desktop with Play enabled; a second launch restored that same window and left the game launch record unchanged. The game still starts only from Play. Versions 0.3.1 and older should be updated if affected.

## EA-006 — Retry loop at the first Queen of Ice encounter

Status: **fixed in launcher 0.5.3 / native 0.3.5**. Player confirmation on
October 23, 2026: the opening fight advanced the story after Ice Giga Zone.
The runtime log records Atsuma, Toya and Makoto (units 15, 25 and 35) surviving
at 1 HP, including repeated lethal hits. The health bars appeared depleted to
the player; the recorded combat HP was 1. This playtest used 60 FPS; a separate
30 FPS campaign retest has not been recorded.

Previously, fresh runs on two PCs could lose the whole party and reach Game
Over / Retry instead of the next story sequence. The fix keeps the fixed
three-character player roster at 1 HP after lethal attacks only in the opening
prologue encounter (7054, system 101). It adjusts the defeat flag and actual
damage result before death handling, preserving the original scripted ending.
The later sealed-ward Queen encounter (7051 / 109), empowered-Atsuma follow-up
(7052 / 110) and other battles retain their original behavior.

Encounter identity comes from the active combat configuration, because the
queued event request is cleared when combat begins. Party membership is checked
against the live player roster rather than ordinary-party character IDs.
Regression checks cover that cleared-request state, repeated hits, HP/damage
accounting, enemies and temporary stat copies, later encounters, prediction
mode and invalid/read-only memory. The fix applies independently of frame rate;
full campaign validation continues.
