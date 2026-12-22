# BP Align

BP Align matches the timing of a backing vocal to a lead. It runs as a JUCE VST3 in an ARA 2 host on Apple silicon, macOS 13 or later. A regular VST3 insert without ARA passes audio through unchanged.

## Align vocals

1. Place the takes at their intended positions in the song. Enable BP Align as an ARA effect on the lead and each backing track.
2. On the lead, choose **Use as guide**. BP Align selects the first item on the track. If the track has several items, use **Item** to choose another one or **All items**.
3. On the backing track, choose **Align vocals**. Wait for “Vocals aligned” before saving or bouncing. Repeat for the other backing tracks.
4. Toggle **Play original** during playback to compare the whole instance. Closing the editor returns to the aligned version. **Clear alignment** removes the selected edits.

The guide is a snapshot of the original vocal’s timing and tone. Instances in the same host process share the last guide you copied, including across open projects. Copy it again after moving or editing the lead, switching songs, or reopening a project. Separate plug-in processes cannot share a guide.

BP Align matches overlapping parts of the takes. If one instance contains the lead and backing items, copy the lead first. Then choose **All items** to align the other takes. Items that share an ARA audio modification share its edits.

If only some items match, BP Align announces a partial match. Items without a match keep their previous timing.

## Timing controls

- **Alignment strength** sets how far the backing vocal moves toward the guide. The default is 90%. At 0% the backing vocal keeps its timing.
- **Maximum shift** limits the search to either side of each syllable. The default is 150 ms. Lower it if nearby syllables get swapped. Raise it for loose doubles.

Choose **Align vocals** again to apply new settings. Each pass starts from the original recording. The project saves the timing map with the ARA edit. The original files stay untouched.

## Keyboard

Tab and Shift Tab cycle through available controls. Return or Space activates a button. VoiceOver reads the guide name on the alignment button and announces completion or errors.

| Slider key | Action |
| --- | --- |
| Up or Right | Increase by 5% or 10 ms |
| Down or Left | Decrease by 5% or 10 ms |
| Shift with an arrow | Change by 1% or 1 ms |
| Page Up or Page Down | Change by 25% or 50 ms |
| Home or End | Go to the minimum or maximum |
| Backspace or Delete | Reset to the default |
| Return | Type a value and press Return to apply |
| Escape | Cancel typing |

## Build and test

Use Xcode command line tools, Git and CMake 3.24 or newer. CMake fetches JUCE 8.0.14 and the Celemony ARA SDK 2.3.0.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 6
ctest --test-dir build -C Release --output-on-failure
```

The VST3 is in `build/BPAlign_artefacts/Release/VST3`. Copy the bundle into the user VST3 folder and rescan plug-ins in the host.

The timing test checks onset alignment, pitch, duration and stereo coherence. The offline host test binds two instances to separate ARA documents, checks editor accessibility, renders the original and aligned audio, and verifies project recall and sample-rate conversion.
