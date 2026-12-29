# Pitchy 1.2.0

A pitch pedal for guitar, as an Audio Unit for Logic Pro and a VST3. This version follows a line that you draw in Logic to the sample, puts its flat parts on exact notes, and has a new engine for Classic and Chords. There was no 1.1.

- **Read first if you play through Pitchy:** press **Live**. It starts in Studio, which works 0.1 seconds late and is for recorded tracks. Projects from 1.0 open in Studio too. In Live, high single notes follow sooner than in 1.0, and low strings and chords later, by up to 30 ms.
- **Read first if you draw bends:** set two things in Logic, which are in section 3 of the [manual](https://github.com/davidjohnsonmp/Pitchy/blob/v1.2.0/docs/MANUAL.md). In projects from 1.0, exact notes are off until you tick the box.
- **All changes,** including what got worse: the [changelog](https://github.com/davidjohnsonmp/Pitchy/blob/v1.2.0/CHANGELOG.md).
- **How to install and use it:** the manual. The installer is not signed with a paid Apple Developer ID, so macOS stops it at first. The manual has the steps.

## What was tested

The last line on this page has the results of the automatic checks of this very installer, on an Intel Mac: Pitchy's own tests, Apple's auval, automation, and pluginval.

Not tested: other guitars, real pedals and other plug-ins.

## Source and licence

Source code: this repository, at the commit in the last line; hiccup-core at commit `17e67ee8944d06e19f0ecc149cf62ceef79f1989`; [JUCE](https://github.com/juce-framework/JUCE) 9.0.4, with the change in `cmake/juce-automation.patch`. Licence: GNU AGPL v3 or later. VST is a registered trademark of Steinberg Media Technologies GmbH.
