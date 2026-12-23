# Changelog

## 1.1.0

Not released yet. "1.0" is the version before it. The figures come from tests on synthetic strings and one public guitar recording, on Linux. They say how much of the output is not the bent note itself. They do not say how it sounds.

### Changed

- **Studio is where Pitchy starts.** Projects saved with 1.0 open in Studio as well. If you play through Pitchy, press **Live**.
- **Classic and Chords have a new engine.** It chooses how long to listen from moment to moment. In Studio, held chords a fifth up measure 9 to 17 dB cleaner than in 1.0.
- **Drawn bends land where they were drawn,** with Studio and Logic's sample-accurate automation.
- **Small bends, up to two and a half semitones,** play on from your recording for the first tenth of a second after a pick. In Live, that is for downward bends only.
- **Picks** are heard in five bands. A low chord that is left to ring is no longer taken for a new pick.
- **Live** stops sooner when you damp the strings.
- With the pedal at rest, **Live** passes your own note on untouched. 1989 still colours it.

### Worse than in 1.0

- In Live, the bent note of a low string or a chord follows 32 ms behind. In 1.0 it was 5 to 18 ms.
- In Live, letting the pedal come back to rest moves your note forward by up to that much, in 5 ms.
- In Live, a low B dived an octave in 0.4 seconds measures 14 dB less clean than in 1.0. That measure also counts the change of delay when the pedal leaves rest.

### Fixed

- **1989** stays in tune up the neck. High notes came out up to 75 cents wrong two octaves down, and more than that three octaves down. Single high notes are less rough as a result. Chords wobble as before.
- The installer carries the licences of the typeface and of the parts that JUCE brings.
- VoiceOver is told which setting, sound and timing are chosen.

## 1.0.0

The first version: ten bends, nine harmonies, two detunes and three sounds.
