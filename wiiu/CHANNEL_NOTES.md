# Wii U channel build and troubleshooting notes

**Known working build as of December 18, 2026** — RacingGame Test v4, title ID `0005000010524700`, on a US Wii U running 5.5.6 U and Tiramisu. The user confirmed the channel reaches gameplay. The SD build also ran at an apparent steady 60 FPS. The original RacingGame ID `000500001F524700` and the `--compat` build have no equivalent v4 hardware confirmation.

**Open issue** — Gameplay audio is unimplemented. The user heard a faint buzz. Its cause is unknown. The silent boot sound is only for the system splash. When investigating, compare TV and GamePad audio during the splash, menu and race on both SD and channel builds. Keep that work separate from packaging changes.

## What went wrong

| Symptom | Evidence and mistake | Prevention |
| --- | --- | --- |
| Menu error 157-1101 on both title IDs | The original verifier checked the RPX and content records but missed required launch media. Logs 56–60, 62 and 64 show ACP failing to load `meta/bootMovie.h264` immediately before the error. | Include the movie and sound. Check the packed filesystem paths and contents. Changing IDs, replacing the OTP and reinstalling did not solve this error. |
| Black GamePad and noisy TV after installation | Logs 61 and 63 show the Wii U Menu accessing an invalid address after installation. The exact cause remains unknown. | Separate installer completion, return to the Menu and game launch in the test record. Stop after a freeze and collect logs before trying another install. |
| v2 reported USB disconnected and later appeared as `???` | Log 65 records 162-0000 and a failed open of `00000007.h3` in the SD installer folder. Adding the movie had shifted the RPX into slot 7. The v2 manifest therefore had no such file. Why the installer requested it remains unclear. | Keep existing content IDs and hash types stable. Add new content at the end. Extract each release into its own clean folder. Never copy an old hash file into a new package. |
| v2 froze at 0% on system memory | Log 66 records a separate invalid memory access during the system memory attempt. The cause remains unresolved. | Avoid moving a failed test to system memory. Use the working SD build while investigating. |
| v3 reached the Dustline Oval splash and froze | Log 67 shows `ACP_AutoInit` followed by a panic in `nn_acp` before game startup. I had reduced `cos.xml` to groups 1, 3 and 13, omitting FS and ACP. | v4 restored the service permissions. The RPX, boot media and 16 MiB code limit stayed unchanged. Preserve the working permission list and masks. The tests did not isolate a single permission bit. |

The splash is drawn by the system. Seeing it confirms progress through launch preparation. Confirm the actual game menu and a playable race before declaring success.

## Preserve the working layout

- [title.py](title.py) creates the artwork, copies [bootMovie.h264](bootMovie.h264) and generates the silent stereo `bootSound.btsnd`. Keep the movie in source control. The working H.264 stream is 256×128, 50 frames, approximately 29.97 FPS.
- Keep `meta.xml`, `iconTex.tga`, `bootLogoTex.tga`, `bootTvTex.tga`, `bootDrcTex.tga`, `bootMovie.h264` and `bootSound.btsnd` under `meta/`. Only the missing movie was explicitly identified in the launch logs.
- [package.py](package.py) stages the v4 RPX as `code/game.rpx`. The `argstr` in the staged `code/cos.xml` must match the filename exactly. Check the staged files because the source XML uses the original ID and executable name.
- Keep title IDs consistent across the ticket, TMD, `app.xml` and `meta.xml`. Match the version across the TMD and both XML files. v4 uses group `5247` and product code `WUP-P-RGTE` for RacingGame Test.
- Preserve [cos.xml](cos.xml). The packager checks for nonzero masks for FS (11), MCP (13) and ACP (18). That check covers only three of the 15 working entries.
- [Pack.java](Pack.java) moves the boot movie rule to the end of the pinned NUSPacker rules. Keep the following mapping for this layout. If adding new assets, review both the rules and the validation in `package.py`.

| Content ID | Contents | Companion .h3 |
| --- | --- | --- |
| 0 | Filesystem table | No |
| 1, 2 | app.xml, cos.xml | No |
| 3 | meta.xml | Yes |
| 4 | TV, GamePad and icon artwork, boot sound | Yes |
| 5 | Boot logo | Yes |
| 6 | Game RPX | No |
| 7 | Content folder including the font license | Yes |
| 8 | Boot movie | Yes |

## Before the next release

1. Preserve the working v4 ZIP and the original `build/wiiu/RacingGameTest-WiiU.zip` outside the build directory. The current `--test-id` path reads the original ZIP to reuse the title key. If it is missing, the script generates a new key. Keep the local OTP outside the repo and SD app folders. Never include it in an archive or log.
2. Follow the [Windows rebuild steps](README.md#rebuild-on-windows). Use `--test-id` for the tested channel. Running without a flag builds the original ID. Before a new release, update the hardcoded archive suffix and both staged version fields together. Rebuilding v4 overwrites its ZIP.
3. Test the SD RPX first. Verify all nine package records, required launch files, hashes and ZIP integrity. Compare extracted files with the ZIP. Local validation cannot prove the Wii U Menu will start the channel.
4. For a hardware test, use a powered console and charged GamePad. Use the separate USB test channel and a clean SD installer folder. Check installer completion, return to Menu, splash, main menu, TV and GamePad rendering, controls, driving, HOME exit and relaunch. Record the version, destination and last successful step.
5. If installation fails or the system freezes, stop. Preserve the logs and package. Use [Data Management](https://en-americas-support.nintendo.com/app/answers/detail/a_id/1161/) for identifiable failed copies. Avoid deleting an unidentified `???` entry or editing console storage through FTP.

## Get evidence without repeating the crash

On this console, WinSCP exposed the logs at **`/logs/`**. Copy them to `build/wiiu/logs/`. Download only. The last recorded failure was `67.log` with `67.dsc`. Check **`68.log` and `68.dsc`** next if no other errors have intervened. The 100 numbered slots rotate from 99 to 0. Grab adjacent pairs if several events occurred. A freeze may leave no new record.

Use the timestamp inside each log and the final lifetime error counter. FTP timestamps here were 1970. Check the title ID and version and read the lines before the first error. A file can include older events. Search for `10524700`, `1F524700`, `Failed open file`, `LoadMetaDataFromPath`, `ACP_AutoInit`, `OSPanic` and `invalid access`. Keep logs private or redact console and account identifiers before sharing.

The SD channel checker can confirm registration and metadata. On this console, file open result `-10` meant permission denied. No checksum was obtained. Its hardcoded CRCs describe older builds. The OSv10 lookup also failed on this setup, which alone did not establish missing firmware.

## Local reference fingerprints

SHA-256 for the tested release files. ZIP metadata and ticket generation can change archive hashes across rebuilds.

- `RacingGameTest-WiiU-v4.zip` — `F7272936F21E1D148154205CF409C9BFA1A4210920A1629DF6A32C352E94D1CD`
- `RacingGame.rpx` — `F323C3B8B8BA1B54807FC8D686F0AE6955B3919C4289FFDA5EF5A42F9C308410`
