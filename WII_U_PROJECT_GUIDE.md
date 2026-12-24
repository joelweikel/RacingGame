# Wii U homebrew channel guide

Use this standalone guide when developing an RPX application that can run from SD and as an installed Wii U Menu channel. It draws on hardware tests with a US Wii U running 5.5.6 U and Tiramisu. Other environments and packaging tools may behave differently.

To carry this guide into another repository, copy this file to its root and add the following line to that project's `AGENTS.md`.

> Before working on the Wii U version, read `WII_U_PROJECT_GUIDE.md` and the project's hardware test notes.

## Establish a working baseline

1. Build the PowerPC executable with devkitPPC and wut, then convert the ELF to RPX with `elf2rpl`. Keep the matching ELF and symbols for crash analysis.
2. For Tiramisu, place the RPX under `sd:/wiiu/apps/MyApp/MyApp.rpx` and run it through Homebrew Launcher. Include any external assets the app expects. Test the TV, GamePad, controls and exit.
3. Package that same RPX as a channel. Compare the executable extracted from the finished package with the SD binary using SHA-256. A working SD build isolates many game-code problems, but the installed channel has its own startup configuration.
4. Save each known working ZIP, its checksum, the matching source revision, tool versions and packaging settings. Keep these outside any directory the next build overwrites.

## Check the staged title

This example shows the unpacked input to a channel packager. The installer receives the packed output.

```text
MyApp/
  code/
    app.xml
    cos.xml
    MyApp.rpx
  content/
    ...runtime assets and applicable licenses...
  meta/
    meta.xml
    iconTex.tga
    bootTvTex.tga
    bootDrcTex.tga
    bootLogoTex.tga
    bootMovie.h264
    bootSound.btsnd
```

| Check | What to verify |
| --- | --- |
| Identity | Choose a project-specific title ID and check for collisions. Keep the ID consistent across the ticket, title metadata (TMD), `app.xml` and `meta.xml`. Use a separate ID for a test channel that must coexist with a release. |
| Version | Match the numeric version in the TMD and both XML files. Check hexadecimal versus decimal formatting. Record the destination, version and channel name so testers can identify the correct copy. |
| Executable | Match the executable name and case in the staged `cos.xml` argument string to the actual RPX. Inspect the files after any build-time renaming. |
| Permissions | Start from a working application profile. Review the masks for filesystem (FS, group 11), management (MCP, 13) and application control (ACP, 18). Preserve services needed by system initialization even when game code never calls them directly. Avoid granting blanket access. |
| Launch media | Verify every referenced file exists, is nonempty and decodes correctly. The system may read the movie before the application starts. A silent boot sound has no effect on gameplay audio. |
| Private files | Keep console backups, OTP files and keys outside the source tree, SD app folder, logs and release archives. Preserve private packaging inputs securely for future updates. |

One working media profile used a 128×128 RGBA icon, 1280×720 RGB TV image, 854×480 RGB GamePad image, 170×42 RGBA logo and a raw 256×128 H.264 movie with 50 frames at about 29.97 FPS. Treat these as reference settings for that template. Use original or appropriately licensed assets.

## Validate the finished package

- Pin the packager version. Retain a manifest of content IDs, indices, types and file assignments for each release. Compare it with the previous working version before shipping an update.
- Preserve existing content assignments where possible. In one build, adding a boot movie shifted the executable into a slot previously occupied by hashed content. The installer requested the old slot's `.h3` file. Appending the movie in a new slot preserved the previous layout. The exact slot numbers depend on the project.
- Check the ticket, TMD, certificate, content sizes and hashes. Verify that every content record has the correct `.app` and any required `.h3` companion. Never fabricate a missing hash file or borrow one from another build.
- Read the packed filesystem table and compare the actual launch files with the staged bytes. A valid ZIP can still omit a required file. Add a regression test that rejects a missing boot movie or missing startup permission.
- Extract into a clean, versioned folder such as `sd:/install/MyApp-v2/`. Check that `title.tmd` sits directly inside it. Compare the copied files with the release archive before testing.

## Test on hardware

Use a charged GamePad and stable power. For initial channel tests, prefer a dedicated USB test installation. Keep the working SD build available. After an installation failure, stop and collect evidence before changing storage targets or retrying.

Record each milestone separately. Installation completing, returning to the Wii U Menu, displaying the system splash, rendering the first application frame, accepting input, playing audio, exiting with HOME and relaunching can fail independently. Verify a visible, responsive scene on both displays. An emulator FPS counter can advance while the screen is black.

## Diagnose by the last successful step

| Symptom | First evidence to collect |
| --- | --- |
| Installer reports a disconnected USB device or shows 162-0000 | Find the first failed path in the installation log. A path under `/vol/mcp_rawpkg/install/` points to the source package. Compare the requested file with the TMD, SD copy and prior manifest before blaming the drive. |
| Freeze after the installer finishes | Identify the process in the stack trace. The Wii U Menu itself can crash while returning from installation. Record whether the installer reported success first. |
| Channel appears as `???` | Treat the installation as incomplete until identified. Check the title ID and destination. Avoid deleting unknown entries or editing internal storage through FTP. |
| Menu error 157-1101 | Look for `LoadMetaDataFromPath` and the exact missing path. In one confirmed case ACP could not open `meta/bootMovie.h264`. The general error code alone does not identify the missing resource. |
| Splash appears, then the console freezes | Search for `ACP_AutoInit`, `OSPanic` and `nn_acp`. If initialization starts and immediately panics, compare the staged permission profile with a working channel before changing rendering code. |
| Diagnostic reports file open `-10` | The diagnostic lacked permission to read the file. Record the checksum as unavailable. This result does not establish corruption. |
| Faint buzz or silent gameplay | Compare splash, menu and gameplay on TV and GamePad. Check whether the app initializes audio and submits samples. Test SD and channel builds separately. |

## Preserve useful logs

Use read-only downloads. The tested WinSCP setup exposed `/logs/`. Other FTP configurations may expose `/storage_slc/sys/log/` or `/vol/storage_slc01/sys/log/`. Never edit or delete system logs on the console.

The tested console rotated through 100 numbered slots. If the last event was `67.log`, check `68.log` and `68.dsc` next, wrapping from 99 to 0. Include adjacent pairs if multiple errors occurred. A hard freeze may produce no new entry. Use timestamps inside the files and the lifetime error counter because FTP timestamps can be misleading.

Match the title ID and version, then read the lines immediately before the error. Logs can contain earlier events. Redact identifiers before sharing. Record confirmed findings separately from suspected causes.

## Release record template

```text
Build date / source revision / tool versions
Console region / firmware / environment
Title ID / version / installation destination
ZIP and RPX SHA-256
Previous working build / manifest changes
SD result / install result / return to Menu
Splash / first frame / controls / audio / HOME / relaunch
Log numbers / first failing line / affected process
Confirmed cause / open questions / next test
```
