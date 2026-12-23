# Pitchy: manual

For Pitchy 1.1.0 on a Mac with Logic Pro. Pitchy bends notes and whole chords up two octaves or down three, adds a harmony that moves with a pedal, and detunes.

## 1. Install

You need macOS 10.15 or later, and an administrator's password.

This installer is not signed with a paid Apple Developer ID, so macOS cannot check who made it and stops it at first. Continue only if you downloaded it from the **Releases** page of this repository.

1. Download the file ending in `.pkg` from the **Releases** page.
2. Double-click it. When macOS says that it cannot check the file for malicious software, click **Done**, not **Move to Bin**.
3. Within an hour, open the Apple menu, then **System Settings**, then **Privacy & Security**. Scroll down to **Security**.
4. Beside the name of the installer, click **Open Anyway** (some versions of macOS show **Open** first). Enter your login password.
5. Follow the installer. It puts the plug-in in `/Library/Audio/Plug-Ins`.
6. Quit Logic Pro and open it again.

You will need steps 2 to 4 again for each new version. If the button is missing, double-click the installer again: it appears only for about an hour after macOS has stopped the file. On a Mac that a school or an employer manages, it may be switched off.

## 2. Your first bend

1. Open a project with a guitar on an audio track, recorded without an amplifier or distortion.
2. On that track, click an empty **Audio FX** slot and choose **Audio Units > Hiccup Audio > Pitchy**. Put it above any amplifier.
3. In Pitchy, click **1 octave up** under **Bend**.
4. Press play and drag the black square up the box. The note rises with it. Double-click the number to type a value, and Option-click the box to go back to rest.

The height in the box is the pitch. For a bend upwards, the pedal rests at the bottom. For a bend downwards, it rests at the top.

## 3. Draw a bend

1. Press **A** to show automation.
2. On the track, choose **Pitchy > Pedal**.
3. Draw a line. The bottom of the lane is the pedal at rest, and the top is the pedal all the way down, whichever way it bends. Each point shows the bend that you will hear, such as `+7.0 semitones`.

To play the line by hand instead, set the track to **Touch** or **Latch**, press play and drag the square.

So that a bend lands where you drew it, keep Pitchy on **Studio** and set two things in **Logic Pro > Settings > Audio > General**:

- **Compensation: All**
- **Sample Accurate Automation: Volume, Pan, Sends, Plug-in Parameters**

## 4. The controls

| Control | What it does |
| --- | --- |
| **Bend** | Your note slides to the interval that you chose. |
| **Harmony** | Your note stays, and a second one joins it and slides between two intervals. |
| **Detune** | Mixes in a copy that is slightly flat: 4 cents for **Shallow**, 30 for **Deep**. |
| **Sound** | **Classic** adapts to what you play. **Chords** always listens long enough for a full chord, which softens fast lines. **1989** is darker and rougher, and colours your own note too. |
| **Studio** | For recorded tracks. It works 0.1 seconds behind, which Logic makes up for. |
| **Live** | For playing through. See section 5. |
| **Bypass** | Switches the pedal off. It can be automated. |

With the keyboard: Tab moves between controls. On the pedal, the arrow keys move it by a semitone, or by a tenth of one with Shift.

After you change between **Live** and **Studio**, stop playback and start it again once. Logic takes in the new delay only when playback starts.

## 5. Playing through it

Press **Live**. With the pedal at rest, Classic and Chords pass your own note on with no added delay. A bent note follows a little later, because a low sound takes longer to recognise:

| What you play | How far behind |
| --- | --- |
| High single notes | about 7 ms |
| Single notes in the middle of the neck | about 16 ms |
| Low strings and chords | about 32 ms |

Your interface and Logic's buffer add their own delay to this. Move the pedal by hand in Live. Drawn bends land late there, by up to a buffer.

## 6. What to expect

- Pitchy has been measured with synthetic strings and one public guitar recording. It has not been compared with a real pedal or with any other plug-in.
- Wide bends of low chords in **Live** are the hardest case, and the least clean.
- Very soft picks in fast lines are sometimes missed. Their attack comes out softer.
- If Logic gives the pedal's place only once per buffer, lines with corners closer than 60 ms are not followed exactly.
- 1989 is up to 24 cents flat on low notes three octaves down, where little of the note itself is left to hear.

## 7. If something goes wrong

| What you see | What to do |
| --- | --- |
| Pitchy is not in Logic's list | Quit Logic and open it again. Then look in **Logic Pro > Settings > Plug-in Manager**, under Hiccup Audio. |
| Everything is late while you play | Press **Live**, then stop playback and start it again. |
| Drawn bends come late | Press **Studio**, then stop playback and start it again. |
| You hear no bend | Check that **Bypass** is off, and that the number in the box is not 0.0. |

## 8. Remove it

Delete `Pitchy.component` from `/Library/Audio/Plug-Ins/Components` and `Pitchy.vst3` from `/Library/Audio/Plug-Ins/VST3`, then restart Logic.
