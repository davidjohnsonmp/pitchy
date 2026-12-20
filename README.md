# Pitchy by Hiccup Audio

A pitch pedal for guitar, as an Audio Unit for Logic Pro. It bends notes and whole chords up two octaves or down three, adds harmonies that move with the pedal, and detunes. A VST3 comes along for other hosts.

![The window](docs/screenshot.png)

## Use it

Put it on a guitar track **before** any amp or distortion. Pick a setting, then move the pedal.

**Draw the bend in Logic**

1. Press **A** to show automation.
2. On the track, choose **Pitchy > Pedal**.
3. Draw. The bottom of the lane is toe up, the top is toe down. Each point reads as the bend you will hear, such as `+7.0 semitones`.

**Or do it by hand:** set the track to **Touch** or **Latch**, press play and drag the black square. Logic writes the line for you.

| Control | What it does |
| --- | --- |
| **Bend** | Your note slides to the interval you picked as the pedal goes down. |
| **Harmony** | Your note stays and a second one joins it, sliding between two intervals. |
| **Detune** | Mixes in a slightly flat copy. Shallow is 4 cents flat, Deep is 30. |
| **Classic** | The familiar bend. Best for single notes; chords stutter a little. |
| **Chords** | Bends every string on its own, so chords stay clean. |
| **1989** | Like the first pedals: darker and rougher, wobbly on chords. |
| **Live** | For playing through. Your own note has no added delay; the bent one follows 2 to 17 ms behind. |
| **Studio** | For recorded tracks. Cleanest, and exactly on time, because Logic makes up for its delay of 0.1 s. |
| **Bypass** | The switch. You can automate it. |

Drag anywhere in the box to move the square. Double-click the number to type, use the arrow keys for one semitone (with Shift, a tenth), and Option-click for toe up.

After changing between Live and Studio, stop and start playback once. Logic only takes in a new delay when playback starts.

## Install

Every push to `main` builds an installer and puts it on the **Releases** page. Download the `.pkg` there and open it.

It isn't signed with a paid Apple Developer ID, so macOS stops it the first time. Open **System Settings > Privacy & Security**, scroll down and click **Open Anyway**. Then restart Logic. The plug-in is under **Audio Units > Hiccup Audio**.

## What it is based on

The settings follow the published owner's manuals of the DigiTech Whammy (4th and 5th generation, and DT): the same ten bends, nine harmonies and two detunes, with the same intervals at toe up and toe down. The 1989 sound follows published descriptions of the first generation.

The code is written from scratch. No DigiTech software, schematic or artwork is in it, and it has not been measured against a real pedal, so expect the same moves rather than an identical sound.

Differences from the pedal:

- Picks are kept in one piece, where a pedal may stutter on them.
- Chords and Studio use more look-back than a pedal could afford.
- There is no MIDI input. Logic can link a MIDI pedal to the **Pedal** parameter itself.

DigiTech and Whammy are trademarks of their owner. Pitchy is not made, approved or sponsored by them.

## For developers

    cmake -S . -B build && cmake --build build
    ctest --test-dir build

`source/engine` is plain C++ with no framework:

- `Splicer` is Classic and 1989: variable-speed playback that hops by whole cycles. Classic finds the best hop by correlation and steers clear of picks; 1989 tracks the pitch and crossfades continuously.
- `Spectral` is Chords: a phase vocoder that stretches time, followed by variable-speed playback. Each spectral peak is rotated to carry on from the frame before, and picks are copied across untouched.
- `Attacks` finds the picks, and `Engine` ties it together.

`pitchy-render in.wav out.wav 1 chords studio 0:0,1.5:1` runs it on a file with a pedal line. Without arguments it lists the settings.

The FFT, the WAV helpers, the typeface and the installer script come from [hiccup-core](https://github.com/davidjohnsonmp/hiccup-core), which every Hiccup Audio plug-in shares. CMake fetches it at the commit pinned in `CMakeLists.txt`. To try changes to it, configure with `-DFETCHCONTENT_SOURCE_DIR_HICCUP_CORE=/path/to/hiccup-core`.

The code is under the GNU AGPL v3, as the free JUCE licence requires. The typeface is based on Josefin Sans, under the SIL Open Font License (`fonts/OFL.txt` in hiccup-core).
