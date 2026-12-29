# Pitchy: manual

For Pitchy 1.2.0 on a Mac with Logic Pro. Pitchy bends notes and whole chords up two octaves or down three, adds a harmony that moves with a pedal, and detunes.

- **New to Pitchy:** read sections 1 and 2.
- **You want to play through it now:** read sections 1 and 5.
- **You have used Pitchy 1.0:** read section 6 before you install.

A few words that this manual uses: a **semitone** is one fret, and a **cent** is a hundredth of a semitone. **Automation** is a line on a track that moves a control for you. Logic works on sound in small blocks, and the size of a block is called the **buffer**.

## 1. Install

You need macOS 10.15 or later, and an administrator's password.

This installer is not signed with a paid Apple Developer ID, so macOS cannot check who made it and stops it at first. Continue only if you downloaded it from the [Releases page](https://github.com/davidjohnsonmp/Pitchy/releases).

1. On the Releases page, choose **Pitchy v1.2.0**, not the one called **latest build**. Under **Assets**, download `Pitchy-1.2.0-macOS.pkg`.
2. Double-click it. When macOS says that it cannot check the file for malicious software, click **Done**, not **Move to Bin**.
3. Within an hour, choose **Apple menu > System Settings > Privacy & Security** and scroll down to **Security**. On macOS 12 or earlier, choose **Apple menu > System Preferences > Security & Privacy > General**.
4. Beside the name of the installer, click **Open Anyway** (some versions of macOS show **Open** first). Enter your login password.
5. In the installer, click **Continue**, then **Agree** to the licence: Pitchy is free software. Leave both boxes ticked. Logic needs only the Audio Unit. Enter your password again when it asks.
6. Quit Logic Pro and open it again.

You will need steps 2 to 4 again for each new version. If the button is missing, double-click the installer again: it appears only for about an hour after macOS has stopped the file. On a Mac that a school or an employer manages, it may be switched off.

## 2. Your first bend

1. Open a project with a guitar on an audio track, recorded with the guitar plugged straight into your audio interface. This is called a DI recording. Amplifier plug-ins on the track are fine.
2. On that track, click an empty **Audio FX** slot and choose **Audio Units > Hiccup Audio > Pitchy**. If Logic offers **Mono** and **Stereo**, choose the one that matches your track. If Pitchy lands below an amplifier, drag it above.
3. In Pitchy, click **1 octave up** under **Bend**. A black row is the one that is chosen.
4. Press play and drag the black square up the box. The note rises with it.

You can also double-click the number, type a value such as 7 and press **Return**. **Esc** cancels. Option-click the box to go back to rest. Drag the bottom right corner to make the window larger.

The height in the box is the pitch. For a bend upwards, the pedal rests at the bottom. For a bend downwards, it rests at the top.

## 3. Draw a bend

1. Press **A** to show automation.
2. A small menu appears at the left of the track. It usually says **Volume**. Click it and choose **Pitchy > Pedal**.
3. Click the line where the bend starts, to make a point. Click again where it ends. Drag the second point up. Each point shows how far it bends, such as `+7.0 semitones`.

The bottom of the lane is the pedal at rest, and the top is the pedal fully pressed. **This is also true for bends down:** to bend down, draw the line up. In Pitchy's window, the square then moves down.

**You don't have to hit a note exactly.** With **Exact notes on flat parts** ticked in Pitchy's window, a line that is flat at 6.9 semitones plays 7, and one that is flat at 7.2 does too. What rises or falls stays as you drew it, however slow or quick. Untick the box if you want quarter tones. A new Pitchy starts with the box ticked. In a project from before version 1.2 it is not, so that the project sounds as it did.

**To play the line by hand instead,** click **Read** at the left of the track and choose **Touch**. Press play and drag the square. When you let go, the pedal returns to the line that was there before. **Latch** keeps it where you left it. When you have finished, choose **Read** again.

**So that a bend lands where you drew it,** keep Pitchy on **Studio** and set two things in **Logic Pro > Settings > Audio > General**:

- **Compensation: All**
- **Sample Accurate Automation: Volume, Pan, Sends, Plug-in Parameters**

If you cannot see them, turn on **Logic Pro > Settings > Advanced > Enable Complete Features**.

If Logic says only now and then where the line is, Pitchy notices after a few jumps, and tells you in a black band. The cross closes it for good in this project.

## 4. The controls

| Control | What it does |
| --- | --- |
| **Bend** | Your note slides to the interval that you chose. |
| **Harmony** | Your note stays, and a second one joins it. You hear the second note even with the pedal at rest. In **5th to 6th up**, for example, it is a 5th above yours at rest and a 6th above with the pedal fully pressed. |
| **Detune** | Mixes in a copy that is slightly flat: 4 cents for **Shallow**, 30 for **Deep**. The pedal sets how much of it you hear. |
| **Sound** | **Classic** adapts to what you play. **Chords** always listens long enough for a full chord, which softens fast lines. **1989** is darker and rougher, and colours your own note too. |
| **Exact notes on flat parts** | Where a drawn line is flat, you hear the nearest semitone. See section 3. What you set by hand in the window sounds as you set it. |
| **Studio** | For recorded tracks. It works 0.1 seconds late, which Logic makes up for. |
| **Live** | For playing through. See section 5. |
| **Bypass** | Switches the pedal off. |

Logic can automate **Pedal**, **Setting** (the bend, harmony or detune that is chosen), **Sound** and **Bypass**.

After you change between **Live** and **Studio**, start playback once and stop it. Logic takes in the new delay only when playback starts.

**With the keyboard,** press Tab to move. In a list, the up and down arrows choose. On a button, press **Return**. On the pedal, the arrow keys move by a semitone, or by a tenth of one with Shift, and **Return** lets you type a number.

## 5. Playing through it

1. In Pitchy, press **Live**.
2. Start playback once and stop it.
3. On the track, click **I** (input monitoring), so that you hear your guitar through Logic.
4. In **Logic Pro > Settings > Audio > Devices**, choose a small **I/O Buffer Size**, such as 64 or 128. If you hear clicks, choose a larger one.

With the pedal at rest, Classic and Chords pass your own note on with no added delay. A bent note follows a little later, because a low sound takes longer to recognise:

| What you play | How far behind |
| --- | --- |
| High single notes, from the 12th fret of the top strings | 3 to 5 ms |
| Single notes in the middle of the neck | 5 to 12 ms |
| Single notes on the low strings | 12 to 25 ms |
| Chords | 13 to 30 ms, least on small bends down |

Your interface and Logic's buffer add their own delay to this.

You can play through Pitchy while a drawn line moves the pedal. On a track that you play through, Logic works with the small buffer from step 4, and Live follows the line 1 to 3 ms late with 64 samples. On a track that only plays back, buffers are longer and Live follows up to 16 or 32 ms late. A black band then says so. **Use Studio** in that band changes over: then stop and start playback once.

## 6. If you used Pitchy 1.0

Version 1.2 replaces it in every project. There was no version 1.1.

- **Old projects open in Studio.** If you play through Pitchy, press **Live**, then start playback once and stop it.
- **Classic and Chords work in a new way,** so an old project will not come out exactly the same. If you need a finished track to stay as it is, export it as audio before you install 1.2.
- **In Live, high single notes follow sooner than in 1.0, and low strings and chords later:** up to 30 ms, where it was 6 to 17.

The [changelog](../CHANGELOG.md) has the rest.

## 7. What to expect

- Pitchy has been measured with synthetic strings and one public guitar recording. It has not been compared with a real pedal or with any other plug-in.
- Wide bends of low chords in **Live** are the hardest case, and the least clean.
- In **Live**, the bent note jumps by up to 30 ms when the pedal leaves rest or comes back to it.
- Very soft picks in fast lines are sometimes missed. Their attack comes out softer.
- If **Sample Accurate Automation** is off, jumps and very quick movements in a drawn line are not followed exactly.
- With **Exact notes on flat parts**, a line counts as flat if it rises or falls by less than a semitone in three seconds.
- 1989 is up to 24 cents flat on low notes three octaves down, where little of the note itself is left to hear.

## 8. If something goes wrong

| What you see | What to do |
| --- | --- |
| Pitchy is not in Logic's list | Quit Logic and open it again. Then look in **Logic Pro > Settings > Plug-in Manager**, under Hiccup Audio. |
| Everything is late while you play | Press **Live**, then start playback once and stop it. |
| Drawn bends come late | Press **Studio**, then start playback once and stop it. If you are already in **Studio**, check the two settings in section 3. |
| They still don't land where you drew them | Play the part. Then hold **Option** and click the version number at the top of Pitchy's window. That copies a report of what Logic has said about the pedal. Paste it into an [issue](https://github.com/davidjohnsonmp/Pitchy/issues). |
| A bend plays a note that you did not draw | Untick **Exact notes on flat parts**. |
| The square does not stay where you put it | The track has a drawn line, which moves it. Choose **Touch** instead of **Read**, or delete the line. |
| You hear no bend | Check that **Bypass** is off, and that the number in the box is not 0.0. |

## 9. Remove it

1. Quit Logic.
2. In Finder, choose **Go > Go to Folder**, type `/Library/Audio/Plug-Ins/Components` and press Return. Move `Pitchy.component` to the Bin. macOS asks for your password.
3. Do the same with `Pitchy.vst3` in `/Library/Audio/Plug-Ins/VST3`.

Projects that used Pitchy will open without it. Their drawn lines stay in the project.
