# Pitchy 1.1.0

*Draft. Not published.*

A pitch pedal for guitar, as an Audio Unit for Logic Pro and a VST3. This version has a new engine for Classic and Chords, starts in Studio, and puts drawn bends where they were drawn.

- **Read first if you play through Pitchy:** press **Live**. Projects from 1.0 open in Studio. In Live, the bent note of a low string or a chord follows about 32 ms behind, which is later than in 1.0.
- **All changes,** including what got worse: `CHANGELOG.md`.
- **How to install and use it:** `docs/MANUAL.md`. The installer is not signed with a paid Apple Developer ID, so macOS stops it at first. The manual has the steps.

## What was tested

*To be filled in from the Mac build of the release itself: tests, auval, automation and pluginval, on Intel and on Apple silicon.*

Not tested: Logic Pro itself, other guitars, real pedals and other plug-ins.

## Source and licence

Source code: this repository at commit `<hash>`; hiccup-core at commit `17e67ee8944d06e19f0ecc149cf62ceef79f1989`; [JUCE](https://github.com/juce-framework/JUCE) 9.0.4, with the change in `cmake/juce-automation.patch`. Licence: GNU AGPL v3 or later. VST is a registered trademark of Steinberg Media Technologies GmbH.
