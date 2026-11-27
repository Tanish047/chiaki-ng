# Built-in keyboard and mouse play

This build of chiaki-ng turns the keyboard and mouse into a controller by itself. It replaces
the separate `ps5_kbm.py` script, the `vgamepad` package, the ViGEmBus driver and tools such
as reWASD. Nothing is installed in the operating system and no virtual controller is created:
the keys and mouse movement are turned into controller input inside chiaki-ng and sent to the
console the same way a real controller's input is. The same code runs on macOS (Apple Silicon
and Intel) and on Windows.

## Playing

1. Start a stream as usual.
2. Click the game picture. The pointer disappears and a note says "Keyboard and mouse ON".
3. Play. **F10** gives the mouse back. So does switching to another program.

A real controller keeps working at the same time. A key that is already held when you click
(W, for example) carries on as soon as its key repeat starts. Double-clicking the picture to
capture does not fire a shot.

| Key | Button | Key | Button |
| --- | --- | --- | --- |
| W A S D | move | Mouse | look / aim |
| Left mouse button | R2 | Right mouse button | L2 |
| Left Shift | Cross | Space | Square |
| R | Circle | F | Triangle |
| Q | R1 | Tab | L1 |
| Left Ctrl (Mac: Option) | L3 | C or middle mouse | R3 |
| X (hold) | walk slowly, triggers half pressed | V | touchpad press |
| 1 2 3 4 | touchpad swipe left, right, up, down | Arrow keys | D-pad |
| Esc | Options | M | Create |
| P | PS button | Mouse wheel | D-pad left / right |

While playing: **F5 / F6** aim slower / faster, **F7 / F8** aim curve down / up, **F9** saves
the aim settings, **F4** changes to the next key set, **F2** opens the settings screen (and
gives the mouse back for it). F11 is chiaki-ng's own full screen key.

While the mouse is captured, chiaki-ng's own shortcuts (Ctrl+O for the menu and so on) are
off, because Ctrl is a controller button. Press F10 first.

**Everything works at once, as on a controller.** Walk with W A S D, look with the mouse and
fire with the mouse button at the same moment; add a jump or a reload on top. Every key and
button that is down is in the controller state together, and each one is put into that
state the moment it arrives, without waiting for the others or for a timer.

If a shot does not fire while you walk and you are **playing on a laptop touchpad**, that is
Windows, not the keys: see "Windows" under "Notes for each system".

### Driving: triggers pressed part of the way

A mouse button is down or up, but L2 and R2 are levers. Two things stand in for that:

- Hold the **soft** key (X by default) and the triggers go only part of the way:
  `soft_scale` under `[triggers]`, 0.5 by default, so half. X also slows walking, so one key
  means "gently" on foot and in a car. Give `soft` its own key if you want them apart.
- `ramp_ms` under `[triggers]` makes a trigger travel from released to full in that many
  thousandths of a second instead of at once. 150 to 300 gives a gentler throttle and brake.
  Letting go is always at once. It is 0 (off) by default, because in a shooter the shot
  should come at once.

That is two levels and a ramp, not a pressure-sensitive pedal.

### Touchpad swipes

`swipe_left`, `swipe_right`, `swipe_up` and `swipe_down` (keys 1 to 4) each make one swipe
across the middle of the touchpad: a finger goes down, travels for `swipe_ms` (160 by
default, under `[touchpad]`) and lifts. Up to four wait in line. They are fixed strokes; free
finger movement on the touchpad is not offered.

### Key sets for different games

One settings file can hold a set of keys per game. The keys under `[bindings]` are the
default set. A set of its own looks like this:

    [bindings.driving]          # every key of this set; it replaces the default keys
    w = "r2"
    s = "l2"
    a = "ls_left"
    d = "ls_right"

    [mouse.driving]             # optional: values this set changes
    full_speed = 2500
    [triggers.driving]
    ramp_ms = 200

`[mouse.NAME]`, `[movement.NAME]`, `[triggers.NAME]`, `[wheel.NAME]` and `[touchpad.NAME]`
change single values; what a set does not mention is as in the default set. A name has
lower-case letters, digits, `-` and `_`. **F4** goes to the next set while playing (the
choice is remembered as `profile` under `[general]`), and F9 saves the aim values for the set
in use. The hotkeys and the `[general]` switches are the same for every set. A mistake in any
set, used or not, is reported when the file is read.

### Typing text

When the console opens its on-screen keyboard (a search box, a name), the keyboard can type
into it: letters go into the text, Backspace deletes, Enter sends, Esc cancels, F10 still
gives the mouse back. The mouse keeps working as a controller meanwhile.

This is **off by default** (`console_typing = false` under `[general]`). It needs the console
to report its keyboard, and chiaki-ng itself keeps that part of the connection switched off
in its desktop program. Switching it on makes the stream ask for it. That has not been tried
with a console here. If the console's keyboard misbehaves with it on, set it back to false.
In the tester (see below) T opens a mock keyboard, so the typing itself can be tried.

## Settings

**The settings screen.** F2 during a stream, or `chiaki --kbm-settings` without one. Every key
and value is there: choose a key set or make a new one, add a key by pressing it, choose
what it does from a list, change the aim, trigger and touchpad values, the hotkeys and the
general switches. Save writes the file and, during a stream, the new keys work at once. The
screen writes the file fresh, so the comments of a hand-written file do not survive that:
a file the screen did not write itself (the first one with its comments, or one you wrote)
is kept next to the new one with `.bak` at the end, and a file with a mistake in it with
`.mistake.bak`. A value the screen cannot show exactly (it rounds, and has a highest and a
lowest value) is written back as it was unless you change it there. A key can be a hotkey
or press a button, not both; the screen says so when you try.

**The file.** `ps5_kbm_settings.toml` in your home folder (`/Users/you` on a Mac,
`C:\Users\you` on Windows). It is created on the first stream, with a comment on every
setting. It has the same format as the file of the `ps5_kbm.py` script, so an existing file
can be copied there. It can be changed with a text editor instead of the screen; start the
stream again afterwards. Set the `CHIAKI_KBM_SETTINGS` environment variable to use a file
somewhere else.

With a mistake in the file, the default keys are used and the on-screen note names the line.

`enabled = false` under `[general]` switches all of this off.

`min_press_ms` under `[general]` (40 by default) is the shortest a key press or click is sent
for. A tap from a macro key or another program can last less than a thousandth of a second,
too short for a game that looks at the controller once per frame; such a tap is held for this
long instead. Presses longer than that are not changed. 0 switches it off.

## Testing without a console

    chiaki --kbm-test      a mock console and a small practice range
    chiaki --kbm-check     the automatic checks as text (exit code 0 = all correct)
    chiaki --kbm-settings  the settings screen

On a Mac the program is inside the app: `chiaki-ng.app/Contents/MacOS/chiaki --kbm-test`.

The test window follows the same path as a real stream as far as it can without a console:

    keys and mouse -> controller state        the code a real stream uses
      -> packets                              built by the library functions the real sender uses
      -> mock console                         decodes the packet bytes with a decoder of its own
      -> controller picture, practice range   drawn only from what the mock console decoded

Click the window, then play: W A S D move, the mouse turns and aims, the left mouse button
fires at the orange targets, and every other button and every swipe does something you can
see (jump, weapon, map, pause and so on). On the right are the controller with the pressed
buttons lit and the finger on its touchpad, the values the mock console received, whether
everything arrived the same as it was sent, and the bytes of the last packets (a window too
low for the whole column leaves its last blocks out; make it taller). The practice range
looks at the controller once per frame, like a game.

Two things are there for judging play. The latency is shown twice: large in a panel in the
top right corner of the practice range, where it is seen while playing, and at the top of
the right-hand column.

- **Held now, all at once**: every key and mouse button that is down at this moment, and
  the controller state they make together. Hold W, move the mouse and press the left
  button: all three must be listed, and the mock console above must show the left stick,
  the right stick and R2 together.
- **Latency, key to mock console**: for every press, the time from the program being
  handed the key or click to the mock console having it. The panel shows the newest press
  large, the four before it under it, and the average and the slowest of the last 50. A
  press shown as **cancelled** was made against its opposite key (D while A is held): the
  stick goes to the middle, nothing new is sent for that key, and there is nothing to time.
  On a perfect test line this is chiaki-ng's own share and is well under a
  thousandth of a second; with a worse line (L, K) the line's delay is in the number. It is
  **not** the delay you will feel in a game. That also has the keyboard or mouse itself, the
  network, the console, the game and, largest of all, the picture coming back, and none of
  those can be measured without a console.

The range has two views; **C** changes between them while the mouse is free.

- **Camera view** (the first one shown): from behind the player, as in a third-person game.
  The right stick does not turn the camera directly. It goes through the kind of response a
  console game applies: nothing inside a dead zone (12 % of the stick), a curve that makes
  small pushes gentle, a top turning speed (220 degrees a second sideways, 130 up and down)
  and slower turning while L2 aims. The crosshair is the middle of the picture, the targets
  stand at different heights, and a shot hits exactly when the crosshair is on a target. This
  is the view for judging how aiming with the mouse feels, and for tuning with F5 to F8.
  The numbers are typical ones chosen for this test. They are not GTA's, which are not
  published; the real game will feel somewhat different.
- **Map view**: the range from above, with the right stick turning at a plain, even rate.

Also while the mouse is free: **S** opens the settings screen, and **T** makes the mock
console ask for text, to try typing.

Two automatic checks run from your settings file. Each key and button is pressed on its own;
the first check compares the controller state chiaki-ng would send with what the settings
say, the second sends that state through the packets and compares what the mock console
decoded.

While the mouse is free, **L** and **K** make the line between chiaki-ng and the mock console
worse, the way a real network is: L loses 5, 20 or 50 of every 100 packets, K delivers them
30, 80 or 150 thousandths of a second late and slightly out of order. The repeats chiaki-ng
sends for exactly that case can then be watched doing their job: the window shows how long
the mock console was behind at worst, and that it catches up.

Every start writes `ps5_kbm_test_log.txt` next to the settings file: each key and click as
the system reported it, each note, and each change the mock console saw, with times. A
"together" line lists everything in use at the mock console at one moment, and a "latency"
line times each press. It is the file to send along when something looks wrong. It shows,
for one thing, whether a click ever arrived while a key was down.

What this does not cover is everything after the packets: the real network, its encryption
and the real console and game.

The tester can also be built on its own, with only Qt 6 and a compiler:

    cmake -S tools/kbm-tester -B build-kbm-tester -DCMAKE_BUILD_TYPE=Release
    cmake --build build-kbm-tester

The mapping maths can be checked with only a C++ compiler:

    c++ -std=c++17 -I gui/include gui/src/kbmcore.cpp test/kbm_selftest.cpp -o kbm_selftest
    ./kbm_selftest ~/ps5_kbm_settings.toml

## Notes for each system

**macOS.** On a Mac laptop the F keys need Fn held (Fn+F10), unless "Use F1, F2, etc. keys as
standard function keys" is on in System Settings. Another key can be set under `[hotkeys]`
or on the settings screen. The Control key is `"left ctrl"`, the Option key `"left alt"` and
the Command key `"left meta"` in the settings file.

- macOS keeps some Control combinations for itself: Control+arrow keys (Mission Control and
  Spaces) and, with more than one keyboard language installed, Control+Space. Two things are
  done about that without being asked. On a Mac the default key for L3 is **Option**, not
  Control, so the default keys do not meet those shortcuts at all. And while the mouse is
  captured the system is asked to switch its own shortcuts off (`block_system_keys`, on by
  default), and they come back when the mouse is released. macOS may ignore that request
  unless chiaki-ng is allowed under System Settings, Privacy & Security, Accessibility; with
  the default keys that does not matter.
- Mouse movement: when the mouse is one that macOS's GameController framework knows (macOS 11
  and later), its own movement is read, which has no pointer acceleration in it (`raw = true`
  under `[mouse]`, on by default). Otherwise, and for a trackpad, the system's movement is
  used, which has the pointer acceleration; switching off "Pointer acceleration" in System
  Settings, Mouse helps then. Which one is in use is decided from what arrives, so a silent
  source cannot leave the camera dead. The tester's bottom strip says which it is.
- Caps Lock reports one event per switch of its light, so as a binding it acts as a short
  press each time.
- If both Shift keys are down, macOS reports only the first press and the last release.
- The macOS-only code is built on a Mac with Apple's tools, and the automatic checks pass
  there. Nobody has pressed a key or moved a mouse on a Mac with it yet: reading the mouse
  and keeping the system's shortcuts away are still to be tried by hand.
- A trackpad together with keys has not been tried on a Mac. macOS has no setting like the
  Windows one described below; if a tap does not register while a key is held, press the
  trackpad to click instead of tapping, or use a mouse.

**Windows.** No driver is installed. While the mouse is captured, the Sticky Keys, Filter
Keys and Toggle Keys shortcuts are switched off (tapping Shift five times would otherwise
interrupt the game) and put back afterwards.

- The **Windows key** does nothing to the game while the mouse is captured: neither the left
  nor the right one opens the Start menu, and Windows-key combinations do not fire
  (`block_system_keys`, on by default). The two keys can be given a button of their own as
  `"left meta"` and `"right meta"`. This holds only while the game window is in front; every
  other program keeps its Windows key, and F10 gives it back at once.
- Alt+Tab still changes to another program and releases the mouse, and so does Ctrl+Esc
  (L3 with Options on the default keys). Ctrl+Alt+Del and Win+L belong to Windows alone.
- **A laptop touchpad and keys together.** Windows ignores a touchpad's taps, and movement
  that starts, for a moment after every key press, so that a palm does not move the pointer
  while typing. With a key held down that moment never ends: no shot fires while you walk.
  It is the "Touchpad sensitivity" setting (Settings, Bluetooth & devices, Touchpad, Taps);
  "Most sensitive" switches the protection off. chiaki-ng does that by itself while the
  mouse is captured and puts your own level back when it is released
  (`touchpad_with_keys`, on by default), when these hold: Windows 11 version 24H2 or later,
  a Precision Touchpad, and no mouse attached. With a mouse attached nothing is changed,
  because the mouse is what is played with and the protection is wanted then: a palm that
  brushes the touchpad must not fire a shot. To play on the touchpad, unplug the mouse.
  Should chiaki-ng
  end without warning while playing, your level goes back the next time it starts. On
  older Windows, set "Most sensitive" yourself for play, or use a mouse. The tester's
  bottom strip says what was found and done.

**Both.** Keys are named by the letter they type. With a keyboard language that is not Latin
switched on (Gujarati, Hindi, Russian ...), they are named by their position on a US keyboard
instead, so W A S D stay where they are.

**Linux.** Works in a basic mode that re-centres the pointer (X11 only).

## What it does not do

- Motion (gyro) aiming.
- Free finger movement on the touchpad. It is a press and four fixed swipes.
- Pressure-sensitive triggers and stick. L2 and R2 are full, or the soft amount, with an
  optional ramp; the left stick is full tilt or the walk amount.
- Rumble, haptics and adaptive triggers have nowhere to go without a controller in the hand.
- Typing into the console's keyboard is there but off, and untried with a console (see
  "Typing text").
- Changing to a key set by itself when a game starts. F4 or the settings screen does it.

## Good to know

- Some online games ban keyboard-and-mouse conversion. Story mode is the safer place.
- Mouse aim through a stick feels a little heavier than in a PC game. Set the game's camera
  sensitivity to the maximum and its dead zone to the minimum, then tune with F5 to F8.

## Where the code is

| File | What it does |
| --- | --- |
| `gui/src/kbmcore.cpp` | settings file reader and mapping maths, standard C++ only |
| `gui/src/kbminput.cpp` | key names, capture, hotkeys, hand-over to the stream session |
| `gui/src/kbmmouse_mac.mm`, `gui/src/kbmmouse_win.cpp` | relative mouse movement from the system, and the system's own keys |
| `gui/src/kbmsettingsdialog.cpp` | the settings screen |
| `gui/src/kbmtest.cpp` | `--kbm-test` and `--kbm-check` |
| `gui/src/kbmwire.cpp` | test only: controller state to packets, with the library's own functions |
| `gui/src/kbmmockconsole.cpp` | test only: the mock console that decodes the packets |
| `gui/src/kbmmockgame.cpp` | test only: the practice range and the controller picture |
| `tools/kbm-tester/` | builds the tester as a program of its own |
| `test/kbm_selftest.cpp` | self-test of the maths |
| `FIRST_CONNECTION.md` | from a new PS5 to the first game with keyboard and mouse |
