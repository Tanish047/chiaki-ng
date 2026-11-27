# The first real connection

From a new PS5 to the first game played with the keyboard and mouse.

The console and account steps below come from chiaki-ng's own documentation (the `docs/setup`
folder of this source tree, also at https://chiaki-ng.github.io/chiaki-ng/) and from
PlayStation's support pages. **None of it could be tried while this build was made, because
there was no console.** Menu names on the console can differ a little between system
software versions and regions; PlayStation's own pages call the same item "Link Device" in
some regions and "Pair Device" in others.

## What you need

- A PS5 with current system software, signed in to your PlayStation Network (PSN) account.
- The PS5 and the computer on the same home network for the first connection. A network cable
  to the PS5 is the steadier choice; the computer on a cable or on 5 GHz Wi-Fi.
- This build of chiaki-ng on the computer.
- The DualSense controller, for the steps on the console itself.

## 1. On the PS5, once

1. **Settings > System > Remote Play** and turn on **Enable Remote Play**.
2. **Settings > System > Power Saving > Features Available in Rest Mode** and turn on **Stay
   Connected to the Internet** and **Enable Turning on PS5 from Network**. With these,
   chiaki-ng can wake the console from rest mode.
3. Let the console update its system software if it offers to.

## 2. In chiaki-ng: sign in to PSN, once

1. Start chiaki-ng. The PS5 should appear by itself as a tile.
   If it does not: check that both are on the same network and that the PS5 is on or in rest
   mode, then start chiaki-ng again. If it still does not, register it by its address
   (step 3, last part).
2. A box offers to register chiaki-ng with PSN. Accept. A sign-in page of Sony's opens in the
   browser; if none opens, the link has been copied for you: paste it into the browser's
   address bar.
3. Sign in with **the same PSN account as on the PS5**.
4. After signing in, the browser ends on a page that may look empty. Copy the whole address
   from the address bar, paste it into chiaki-ng and create the token there.
5. If chiaki-ng shows an error with a link to Sony's site, the code in that address has run
   out (it lasts a few minutes). Sign in again and paste the new address.

This gives chiaki-ng your PSN Account-ID, which registration needs, and a token for
connecting from outside your home later. chiaki-ng's documentation says the token is kept on
your computer and used only to talk to the PSN servers.

## 3. Register the PS5, once

**Without a number (try this first).** Click the PS5's tile, which says *Automatic
Registration Available*, answer yes, and wait until it shows as registered.

**With a number.** If the automatic way does not work:

1. On the PS5: **Settings > System > Remote Play > Link Device**. It shows a number that is
   valid for a few minutes.
2. In chiaki-ng: click the PS5's tile and answer no to automatic registration. Choose PS5 as
   the console type. The PSN Account-ID is filled in already after step 2.
3. Type the number into **Remote Play PIN**. If your PS5 asks for a login passcode, it can go
   into **Console Pin**, so chiaki-ng enters it for you.
4. Click **Register**.

**By address, when the PS5 is not found.** Gear icon > **Consoles** > **Register New**, and
put the PS5's address into **Host**. The PS5 shows it under **Settings > System > System
Software > Console Information** (IPv4 Address). The rest is as above.

## 4. Connect, and play with the keyboard and mouse

1. Click the registered PS5. The picture of the console appears.
2. Click the picture. A note says "Keyboard and mouse ON". **F10** gives the mouse back.
3. Try the keys on the PS5's home screen before any game: the arrow keys move, **Left Shift**
   is Cross (choose), **R** is Circle (back), **P** is the PS button, **Esc** is Options.
4. In the game, set its camera or aim sensitivity to the highest value and its stick dead
   zone to the lowest, if it has those settings. Then tune with **F5 / F6** (slower, faster)
   and **F7 / F8** (curve). **F9** saves. **F2** opens the settings screen.

If the picture stutters, chiaki-ng's documentation suggests 720p in its stream settings.
If chiaki-ng opens to an empty window, start it once with the `--opengl` option (on Windows,
*chiaki-ng (OpenGL)* in the Start menu).

## 5. What to check on that first evening

These parts of the keyboard and mouse code have only ever met the mock console of the
tester. The first real console is their real test. In this order, each takes a minute:

1. Every key does its button in the PS5's own menus.
2. Mouse aim in a game: slow movements, fast movements, stopping.
3. A tap with **V** (touchpad press) and the swipes on **1 2 3 4**, in a game or screen that
   uses the touchpad.
4. In a driving game: **X** held with a mouse button gives a half-pressed trigger.
5. Windows: the Windows key does nothing while playing. Mac: Control with the arrow keys
   does not open Mission Control; the tester's bottom strip says where mouse movement comes
   from.
6. Only if you want it: set `console_typing = true` (settings screen, General), start the
   stream again, open a search box on the PS5 and type. This is the least certain part; if
   the console's keyboard behaves oddly, switch it off again.

When something is wrong, write down the key, what should have happened and what did. Running
chiaki-ng with the environment variable `QT_LOGGING_RULES=chiaki.kbm.debug=true` makes it log
every key as the system reported it.

## 6. Away from home, later

chiaki-ng's documentation describes two ways:

- **Through PSN.** The console must have been registered at home first and you must be signed
  in to PSN in chiaki-ng (step 2). Away from home the PS5 shows up as *Remote Connection via
  PSN*. It does not work on every kind of network. A phone's hotspot is a way to try it
  while still at home.
- **By hand**, when that fails: a fixed address for the PS5 in the router and these ports
  forwarded to it: 9295 (UDP and TCP), 9296, 9297 and 9302 (UDP).

Keyboard and mouse play adds nothing to the connection itself; it is the same controller
data either way. More delay on the line is felt in the aim first.

## Good to know

- chiaki-ng is not made or supported by Sony.
- Some games do not allow keyboard-and-mouse conversion in their online modes. Story mode is
  the safer place.
- On a Mac, this build needs macOS 15 or later on Apple Silicon; chiaki-ng's own install page
  says the same of its Mac package.
- On a Mac, the first time chiaki-ng starts, macOS asks whether it may find devices on your
  local network. Choose **Allow**: without it chiaki-ng cannot find the PS5. To change the
  answer later: System Settings, Privacy & Security, Local Network.
