# Changelog

## 1.2.0

Not released yet. The version before it is 1.0: there was no 1.1, and what was meant for it is in here. The figures come from tests on synthetic strings, on Linux. They say how much of the output is not the bent note itself, and how late it is. They do not say how it sounds.

### Drawn lines in Logic

- **Bends land where they were drawn,** with Studio and Logic's sample-accurate automation. In a test part of jumps and swoops of 28 ms, all of them came within half a millisecond.
- **Exact notes on flat parts.** Where the line is flat, you hear the nearest semitone: drawn at 6.9, it plays 7. What rises or falls stays as you drew it. A new Pitchy starts with it on. In projects from before, it is off, and there is a box to tick.
- **A clear warning** if Live follows a drawn line more than 5 ms late. It says how late, and has a button that changes to Studio. In Studio, there is a warning if the host only says where the line is once per buffer.
- **In Live,** a jump is followed at once if the host cuts its buffer there, or if it is a wide one. Everything else is late by a buffer or so: 2 ms on a track that you play through with 64 samples, up to 16 or 32 ms on one that plays back.
- **A report for when it doesn't work:** Option-click the version number in the window. Pitchy copies what the host has said about the pedal, for you to paste.

### Sound and delay

- **Studio is where Pitchy starts.** Projects saved with 1.0 open in Studio as well. If you play through Pitchy, press **Live**.
- **Classic and Chords have a new engine.** It goes by the length of a note's own cycle where there is one note, and chooses from moment to moment how long to listen where there are more. In Studio, an octave up, single notes measure 15 to 24 dB cleaner than in 1.0, and chords 7 to 20.
- **Live is quicker on high single notes, and cleaner on all of them.** An octave up, a note from the 12th fret of the top string is 4 ms behind, where it was 6.5, and 8 dB cleaner. Lower ones are 6 to 20 dB cleaner. The lowest are later as well: see below.
- **Small bends, up to two and a half semitones,** play on from your recording for the first tenth of a second after a pick. In Live, that is for downward bends only.
- **Picks** are heard in five bands. A low chord that is left to ring is no longer taken for a new pick.
- **Live** stops reliably when you damp the strings: a chord is at least 55 dB down after 15 ms. In 1.0, Chords always rang on, and Classic did now and then.
- With the pedal at rest, **Live** passes your own note on untouched. 1989 still colours it.

### Worse than in 1.0

- In Live, the bent note of a low string follows 12 to 23 ms behind, and a chord 13 to 30 ms. In 1.0, that was 8 to 10 ms and, for most chords, 5 to 17.
- In Live, the bent note jumps forward or back by up to that much, in 5 ms, when the pedal leaves rest or comes back to it.
- In Live, low chords that are bent up measure up to 5 dB less clean than in 1.0.

### Fixed

- **1989** stays in tune up the neck. High notes came out up to 75 cents wrong two octaves down, and more than that three octaves down. Single high notes are less rough as a result. Chords wobble as before.
- The line that the pedal draws keeps its shape as it slides to the left. Peaks and corners used to wobble. It now moves in step with the screen as well.
- The installer carries the licences of the typeface and of the parts that JUCE brings.
- VoiceOver is told which setting, sound and timing are chosen.

## 1.0.0

The first version: ten bends, nine harmonies, two detunes and three sounds.
