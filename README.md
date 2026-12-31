# Currentern

English | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md)

Intro page with short demos: <https://cubays.github.io/cubays-currentern/>

Patterns past 128 steps in the Pattern Editor, plus Alt-resize of a pattern event to repeat or cut its pattern to the event length.

Needs Cubase Pro 16.0.10.208 and Cubays 1.2.0 or later.

## What it does

The Pattern Editor's 128-step limit is lifted (up to 16,384 steps, default 2,048), and Pattern Editor painting and playback are optimized so long patterns stay smooth.

Try it: in the Project window, drag a pattern event's right edge to a longer length, press Alt after the mouse button is down, and release. The event's pattern now repeats to cover the whole event, in the same undo step as the resize.

## Install

1. Install Cubays and Cubase Pro 16.0.10.208 (the only supported build).

   Currentern is not affiliated with Steinberg. A licensed Cubase is required; neither Currentern nor Cubays touches Cubase's licensing.
2. In Cubase, open Settings > Mods and choose "Install .zip", then pick the Currentern release zip (or unpack it into `%APPDATA%\Cubays\mods\`).
3. Restart Cubase: a mod that patches Cubase code takes effect at the next start.

## Usage

Alt-resize (setting "Alt-resize sets the pattern length", on by default): resize a pattern event by its right edge and release with a modifier held.

- **Alt**: the event's pattern is set to cover the event length. Longer: the loop repeats cyclically (Fit-to-Pattern-Length lanes scale, lanes with their own resolution keep their loop); the new length is rounded up so tied notes and lane loops stay intact, so the pattern can end up a little longer than the event (30 -> 32 steps, say). Shorter: the pattern is cut to exactly the event length (ties: see below). Every event using that pattern is affected.
- **Shift+Alt**: a new pattern is appended as a copy of the event's pattern, repeated or cut to the event length, and only this event is switched to it. The original and its other events stay untouched. Nothing happens at 1,000 patterns. The new pattern becomes the active one, so an open Pattern Editor follows it.
- Keyboard nudges (Alt+Arrow key commands) do not unroll, even with Alt held: a resize the keyboard ends is left as Cubase does it. Without a modifier (or with Ctrl) a resize is stock Cubase. The pattern change and the resize are one undo step.
- Release in place also works: press the right edge, press Alt (or Shift+Alt) after the mouse button is down, and release without moving, or drag back to the same length. The pattern is changed to the event length in a "Size" undo step of its own. Pressing the start edge does nothing.
- Press Alt after the mouse button is down. Held at mouse-down on the edge, Cubase starts its own Repeat Event (Size Objects tool modifier) or Split instead, and no resize happens.
- Drag tip: while you drag the right edge with Alt held, the cursor text gets a second line when other events using the pattern would sound different ("Also changes 2 other events"; only events that play past the new pattern length count); with Shift+Alt the line is "New pattern copy" (the other events stay unchanged). The line appears once the mouse moves: pressing or releasing Alt without moving does not refresh it.
- Highlight: in the same situation (Alt overwrite, other events would sound different) those events get an orange frame in the Project window while you drag, and lose it when you release or cancel. Like the tip, it follows Alt after the next mouse move.
- With several events resized at once: Alt changes a shared pattern once, to the longest of their new lengths; Shift+Alt gives each event its own copy.

## Settings

Settings > Mods > Currentern.

- **Maximum pattern steps** (128 to 16,384, default 2,048): maximum length in steps for patterns and lanes. Lowering it never shortens existing patterns; it only limits new growth.
- **Alt-resize sets the pattern length** (on): turns the Alt-resize above on or off.
- **Swap Alt and Shift+Alt** (off; needs the setting above): Alt alone makes the copy and Shift+Alt sets the shared pattern, everywhere the two are read (release, release in place, drag tip). Takes effect at once, no restart.
- **Wrap ties that cross an Alt cut** (off): see Ties on a cut.
- **Clear leftover tie steps on an Alt cut** (on): see Ties on a cut.

### Ties on a cut

When an Alt or Shift+Alt resize cuts a pattern, it is cut to exactly the event length, with no extra steps kept for ties. Every cut lane then goes through Cubase's own tie-repairing shrink (the one the step count boxes use, behind the tie guard below), which also repairs the leftover tail steps at the start of the lane. A tie that starts at or past the cut is gone with its steps. Lanes with their own step count or resolution keep their loop and are not cut; Fit lanes are cut in proportion, and a tie in any cut lane is judged against that lane's own new last step (lanes are read in their stored order, whatever the pattern's direction). The two tie settings choose between Currentern's behaviour (the defaults) and Cubase's own; neither changes the Pattern Editor's own step count boxes, which always behave as Cubase does. Both apply at once and affect only the Alt cut.

- **Wrap ties that cross an Alt cut** (off by default). Off: a tie that crosses the cut ends at the cut. Its head is inside the new length, and it becomes a tie from the head to the last step of the lane (a plain note when that leaves one step), whether the tie is complete or not. It is not wrapped round to the start of the lane, and the steps in front of its head keep what they had (only the part of its own old run that wrapped round the old end of the lane, at the start of the lane, becomes plain steps). If a note or another tie lies between the head and the cut, the tie ends in front of it, and the rest of its old run behind that point is made plain, so that Cubase's repair does not rewrite the tie over the note. On: the crossing tie is not rewritten before Cubase's shrink, as in the step count boxes: its tail is wrapped round to the first steps of the lane, keeping its length where free steps allow, up to the first note or tie there (a tie that something obstructs can silence a note there, as in Cubase); a head whose tail is missing is left to Cubase's repair, which makes it a single note when it lies on one of the last two steps or is longer than the new lane and otherwise leaves its old length, so it can ring past the end of the lane.
- **Clear leftover tie steps on an Alt cut** (on by default). Silent leftovers of broken ties (continuation steps whose head is gone, as Half Resolution leaves them) make Cubase's repair silence a note inside the new length, turn a single note into a longer tie, or wrap, shorten or clear a tie that crosses the cut. On: the silent leftovers that would do that are cleared first, in Alt and Shift+Alt cuts only, so no note inside the new length is silenced or lengthened and, with the wrap setting off, no sounding tie that crosses the cut is wrapped, shortened or cleared by them. This covers ties whose head step is on; a tie whose head step is off plays nothing and is not protected. Clearing one also resets that step's step value, which can shift the length of the previous note slightly. Where the clear cannot prevent such a change, the cut logs it. Off: the leftovers are left to Cubase's repair, with the effects above.

The four combinations:

- Defaults (end at the cut, clear on): crossing ties end at the cut, and no leftover silences a note or lengthens a single note (apart from the logged cases above).
- End at the cut, clear off: crossing ties end at the cut, but the leftovers of other broken ties can still make Cubase's repair silence a note or turn a single note into a longer tie, and can wrap, shorten or clear a crossing tie.
- Wrap, clear off: lane by lane the step count boxes' result (the tie guard's repairs of data Cubase cannot store aside), leftovers included.
- Wrap, clear on: Cubase's wrap, on a lane from which the leftovers that would silence a note or lengthen a single note are removed first; a crossing tie is wrapped as Cubase wraps it on that lane, and where an incomplete crossing tie is in the way of a note, its steps in the new length are cleared instead of letting the wrap run over the note, so it can end up as an incomplete head (not wrapped, not ended at the cut) that keeps its old length and can ring past the end of the lane, while the note keeps sounding; only the sounding steps and the lengths of ties inside the new length are guaranteed there.

## Limits

- Projects containing patterns longer than 128 steps load and play back in unmodified Cubase 16, but selecting or editing steps at index 128 or higher in unmodified Cubase's Pattern Editor will crash or misdraw. Keep Currentern enabled when editing long-pattern projects, or convert long patterns to MIDI Parts before sharing with unmodified installations.
- Tie data: a tie is stored with at most 127 steps. Every lane resize that goes through Cubase's tie-repairing resize (the step count boxes, Alt-resize) first makes tie data that Cubase itself never writes plain, and checks the ties the native repair wrote afterwards: complete ties of up to 127 steps, incomplete ties Cubase left (for example after Half Resolution) and every step that sounds are kept; what cannot be stored (such as the 127/127 steps Cubase's own growth past 128 steps can leave) becomes plain steps. Only when Cubase's repair, run on a copy of the lane's tie data, would index outside the lane for a shrink are the incomplete ties made plain too, then put back one at a time (the first 256, in lane order) while the repair stays inside the lane (logged); a repeated Alt cut to the same length changes nothing. Undo / redo, Double / Half Resolution and loading do not pass through it.
- Alt-resize is skipped, with a log line, for patterns at the maximum step count, swing that cannot keep its phase in repeated copies, and a Fit lane that cannot be cut exactly.
- Press Alt only after the mouse button is down. With Alt already held as you press on the edge, Cubase starts Repeat Event or Split instead, and the pattern is not changed.
- A resize made with the keyboard (Alt+Arrow key commands) does not repeat or cut the pattern; drag with the mouse.
- The drag tip and the orange frames follow Alt and Shift+Alt only after the next mouse move.

If one of these gets in your way, [open an issue](https://github.com/Cubays/cubays-currentern/issues). Fixes are welcome as a pull request; the [contribution guide](https://github.com/Cubays/cubays/blob/main/CONTRIBUTING.md) says what to send.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## Building

Not affiliated with Steinberg. A licensed Cubase is required, and so is Cubays (the mod loader); this repository
contains neither, it builds only the mod. Cubays never touches Cubase's licensing.

Needs Windows x64, Visual Studio 2022 with the C++ workload (MSVC x64) and CMake 3.21 or newer. In an "x64 Native
Tools" prompt (or any shell where `cl` and `nmake` work):

```
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

The staged mod folder (`mod.json`, `currentern.dll`, `CHANGELOG.md`, `CHANGELOG.zh-CN.md`) and `currentern-1.2.1.zip` come out in `dist\`. To install, copy
`dist\currentern` to `%APPDATA%\Cubays\mods\currentern`, or use Cubays' "Install .zip". The mod is built against the Cubays mod
SDK in `sdk/` (MIT); `sdk/CUBAYS_VERSION` names the Cubays version that copy came from. The guide for mod authors is `sdk/docs/MODS.md` (task index: `sdk/docs/API-INDEX.md`).
