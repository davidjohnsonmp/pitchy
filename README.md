# Pitchy by Hiccup Audio

A pitch pedal for guitar, as an Audio Unit for Logic Pro. It bends notes and whole chords up two octaves or down three, adds harmonies that move with the pedal, and detunes. A VST3 comes along for other hosts.

![The window](docs/screenshot.png)

**New here?** Read the [manual](docs/MANUAL.md). It takes you from the download to your first bend.

## Install

Download the `.pkg` from the [Releases page](https://github.com/davidjohnsonmp/Pitchy/releases). It isn't signed with a paid Apple Developer ID, so macOS stops it each time you download a new version. The [manual](docs/MANUAL.md) shows how to open it, and how to make a first bend.

The [changelog](CHANGELOG.md) says what is new in 1.1, and what got worse. Every push to `main` builds an installer and replaces the one marked "latest build".

## Use it

Put it on a guitar track **before** any amp or distortion. Pick a setting, then move the pedal.

**Draw the bend in Logic**

1. Press **A** to show automation.
2. On the track, choose **Pitchy > Pedal**.
3. Draw. The bottom of the lane is the pedal at rest, the top is the pedal fully pressed, for bends down as well. Each point reads as the bend you will hear, such as `+7.0 semitones`.

**Or do it by hand:** set the track to **Touch** or **Latch**, press play and drag the black square. Logic writes the line for you.

**For bends that land where you drew them,** keep Pitchy on **Studio**, where it starts, and set two things in **Logic Pro > Settings > Audio > General**:

- **Compensation: All**, so that Logic makes up for Studio's delay.
- **Sample Accurate Automation: Volume, Pan, Sends, Plug-in Parameters**. Without it, very quick movements are not followed exactly.

| Control | What it does |
| --- | --- |
| **Bend** | Your note slides to the interval you picked as the pedal goes down. |
| **Harmony** | Your note stays and a second one joins it, sliding between two intervals. |
| **Detune** | Mixes in a slightly flat copy. Shallow is 4 cents flat, Deep is 30. |
| **Classic** | The one to start with. It adapts to what you play, from a fast line to a full chord. |
| **Chords** | The same, but it always listens long enough for a full chord. Steadier on chords, softer on fast lines. |
| **1989** | After descriptions of the first pedals: darker and rougher, wobbly on chords. It colours your own note as well. |
| **Studio** | For recorded tracks. The cleaner of the two, and on time, because Logic makes up for its delay of 0.1 s. |
| **Live** | For playing through. With the pedal at rest, Classic and Chords pass your own note on with no added delay; 1989 is 4 ms behind. A bent note follows about 7 ms behind on a high single note, 16 ms in the middle of the neck, and 32 ms on low strings and chords. The first tenth of a second of a small downward bend is quicker. Drawn bends land late, by up to a buffer. |
| **Bypass** | The switch. You can automate it. |

Drag anywhere in the box to move the square. Double-click the number to type, use the arrow keys for one semitone (with Shift, a tenth), and Option-click to go back to rest.

After changing between Live and Studio, stop and start playback once. Logic only takes in a new delay when playback starts.

Projects saved with version 1.0 open in Studio, because 1.0 left everyone in Live. If you play through Pitchy, press **Live**.

## What it is based on

The settings follow the published owner's manuals of the DigiTech Whammy (4th and 5th generation, and DT): the same ten bends, nine harmonies and two detunes, with the same intervals at toe up and toe down. The 1989 sound follows published descriptions of the first generation.

The code is written from scratch. No DigiTech software, schematic or artwork is in it. It has not been compared with a real pedal, or with any other plug-in.

Good to know:

- With Logic's sample-accurate automation off, Pitchy hears where the pedal is once per buffer. With buffers of up to 1024 samples, Studio works straight lines out from that, as long as their corners are 60 ms apart or more. Corners 40 ms apart, or a buffer of 2048, can put it more than half a semitone off on an octave bend. A sudden jump can be up to half a buffer late or early: 11 ms at 1024 samples.
- When it hears a pick, it plays the pick from your recording in one piece. It misses some, mostly ones with little click in fast lines, and their attack comes out softer.
- Studio works on sound from before and after each moment, which is why it can't be played through.
- There is no MIDI input. Logic can link a MIDI pedal to the **Pedal** parameter itself.

DigiTech and Whammy are trademarks of their owner. Pitchy is not made, approved or sponsored by them.

## For developers

    cmake -S . -B build && cmake --build build
    ctest --test-dir build
    cmake --build build --target audit_tests    # what an audit found; it lists what is still open

`source/engine` is plain C++ with no framework:

- `Spectral` is Classic and Chords: a phase vocoder that stretches time, followed by variable-speed playback. Each spectral peak is rotated to carry on from the frame before. From a pick on, the recording itself is played: about 20 ms of it on a wide bend, up to 130 ms on one of two and a half semitones or less (in Live, only downwards).
- `Focus` picks the length of the vocoder's window from moment to moment, out of five from 11 to 171 ms. It looks at the sound twice, a few milliseconds apart, and prefers the window through which every partial has simply kept turning. Chords only gets the two longest.
- `Vintage` is 1989: variable-speed playback that tracks the pitch and always crossfades between two playing points.
- `Attacks` finds the picks, by listening for a click in five bands at once, and `PedalLine` turns the one position per block that most hosts send back into the line that was drawn. `Engine` ties it all together.

An Audio Unit host can also send ramps, and changes that fall inside a block. JUCE drops both, so CMake patches its download of JUCE to pass them on (`cmake/juce-automation.patch`, `ExactAutomation.h`). On a Mac, `pitchy_au_tests` loads the installed plug-in and checks that every kind of automation lands on time.

`pitchy-render in.wav out.wav 1 classic studio 0:0,1.5:1` runs it on a file with a pedal line. Without arguments it lists the settings.

The FFT, the WAV helpers, the typeface and the installer script come from [hiccup-core](https://github.com/davidjohnsonmp/hiccup-core), which every Hiccup Audio plug-in shares. CMake fetches it at the commit pinned in `CMakeLists.txt`. To try changes to it, configure with `-DFETCHCONTENT_SOURCE_DIR_HICCUP_CORE=/path/to/hiccup-core`.

The code is under the GNU AGPL v3, as the free JUCE licence requires. The typeface is based on Josefin Sans, under the SIL Open Font License. Its licence, and those of the parts that JUCE brings, are in `packaging/macos/resources/THIRD-PARTY-NOTICES.txt` and inside both plug-ins, under `Contents/Resources`.
