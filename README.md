# BP Align

BP Align is a VST3 plug-in by Blind Producers that aligns doubles, harmonies and backing vocals to a lead vocal. It adjusts the timing of each take while preserving its pitch. The host saves the alignment with the project and leaves the original audio files untouched.

## Download and install

BP Align requires a host that supports **ARA 2 with VST3**. Without ARA, the plug-in passes audio through unchanged.

| System | Installer |
| --- | --- |
| macOS 13 or later on Apple silicon | [Download BP Align for Mac (PKG)](https://github.com/BlindProducers/bp-align/releases/latest/download/BP-Align-macOS-arm64.pkg) |
| Windows 10 version 1803 or later on x64 | [Download BP Align for Windows (EXE)](https://github.com/BlindProducers/bp-align/releases/latest/download/BP-Align-Windows-x64.exe) |

Run the installer, then open your host and rescan plug-ins. Both installers are unsigned. The Mac plug-in is ad hoc signed and has not been notarized.

The installer places **BP Align.vst3** and a copy of this guide in your user VST3 folder. If BP Align does not appear, check that your host scans this folder.

- **Mac** — In Finder, hold Option and choose **Go → Library**, then open **Audio → Plug-Ins → VST3**.
- **Windows** — Open `%LOCALAPPDATA%\Programs\Common\VST3` in File Explorer.

[Release notes and previous versions](https://github.com/BlindProducers/bp-align/releases)

## Align a backing vocal

1. Place the lead and backing takes at their intended positions in the song. BP Align compares only the sections that overlap on the timeline.
2. Enable BP Align as an ARA effect on both tracks.
3. On the lead track, choose **Use as guide**. The guide captures the phrasing of the original take.
4. On the backing track, choose **Align vocals**. The button changes to **Check progress** while BP Align works. Wait for **Vocals aligned** before saving or exporting.
5. During playback, toggle **Play original** to compare the original and aligned audio for all items in that instance. Closing the editor returns to the aligned version.

Repeat step 4 for each additional backing track. To remove an edit, select the affected item and choose **Clear alignment**.

### Choose items

BP Align selects the first item on the track. If the host provides several items, use **Item** to select a different take or **All items**. In REAPER, an item is a clip on the project timeline.

If the lead and backing takes appear in the same instance, select the lead and choose **Use as guide**. Then select **All items** and choose **Align vocals**. BP Align skips the guide. Items that share an ARA audio modification share the same edit.

### Adjust the timing

| Control | Range | Default | When to change it |
| --- | --- | --- | --- |
| Alignment strength | 0–100% | 90% | Lower it to keep more of the backing singer’s phrasing. At 0%, the original timing stays intact. |
| Maximum shift | 20–500 ms | 150 ms | Raise it for takes that drift farther apart. Lower it if BP Align matches a syllable to a nearby one. |

Choose **Align vocals** again after changing either control. Each pass starts from the original recording.

## Keyboard and screen readers

BP Align supports VoiceOver on macOS and sends announcements directly to NVDA for speech and braille on Windows. If NVDA is unavailable, BP Align sends a Windows UI Automation notification.

**Tab** and **Shift+Tab** cycle through available controls. **Enter** or **Space** activates a button. The screen reader includes the guide name when it reads the alignment button.

| Slider shortcut | Action |
| --- | --- |
| Up or Right | Increase strength by 5% or maximum shift by 10 ms |
| Down or Left | Decrease strength by 5% or maximum shift by 10 ms |
| Shift + Arrow | Adjust by 1% or 1 ms |
| Page Up or Page Down | Adjust by 25% or 50 ms |
| Home or End | Jump to the minimum or maximum |
| Backspace or Delete | Restore the default |
| Enter or Return | Type a value, then press the same key to apply it |
| Escape | Cancel text entry |

## Troubleshooting

**The guide is missing or out of date.** Choose **Use as guide** again after editing the lead, switching songs or reopening a project. Instances in the same host process share the last guide, even across projects. Instances in separate processes cannot share a guide.

**No matching vocals.** Check that the selected items contain the same phrase and overlap on the timeline. If the backing vocal starts well before or after the lead, try a larger **Maximum shift**.

**Only some items aligned.** BP Align keeps successful edits and reports a partial match. Unmatched items retain their previous timing. Select an individual item to retry it.

## Build from source

Use Git, CMake 3.24 or later and a C++20 compiler. CMake fetches JUCE 8.0.14 and the Celemony ARA SDK 2.3.0.

### Apple silicon

Install the Xcode command line tools.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

### Windows x64

Install Visual Studio 2022 with **Desktop development with C++** and the Windows SDK. The SDK’s MIDL compiler builds the NVDA controller interface.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel 3
ctest --test-dir build -C Release --output-on-failure
```

Both builds write the plug-in to `build/BPAlign_artefacts/Release/VST3`. The [release workflow](https://github.com/BlindProducers/bp-align/actions/workflows/release.yml) builds both installers on each push to `main`. It runs timing, ARA and accessibility tests, installs each package on a clean runner and checks the installed plug-in with Steinberg’s VST3 validator before publishing both downloads together.
