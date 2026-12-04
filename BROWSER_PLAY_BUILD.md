# Browser play build

This branch holds browser play as `chiaki-ng-browser-play.patch`. Every commit to it runs
`.github/workflows/build-browser-play-macos.yml`, which applies the patch, tests it on a Mac,
builds the app and publishes it here:

https://github.com/Tanish047/chiaki-ng/releases/download/browser-play/chiaki-ng.dmg

How to use it: BROWSER_PLAY.md (in the patch, and in the disk image).

The Mac version takes a second patch on top, `chiaki-ng-browser-play-recorder.patch`: the
recording of every browser session, to find where delay comes from. The workflow and
`build-on-this-mac.sh` apply it after the first one. The server version
(`build-on-this-server.sh`) does not use it.

## This branch: phone play

This branch (`phone`) is the Mac version with one more patch,
`chiaki-ng-browser-play-phone.patch`: on a phone or tablet the page draws the PlayStation
controller over the picture (a stick under the left thumb, swiping to look around, every
button), and a real controller in the browser is passed on. `build-on-this-mac.sh` on this
branch applies the three patches in order:

    /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Tanish047/chiaki-ng/phone/build-on-this-mac.sh)"

The `bridge` branch and its files are not changed by it. The workflow that builds the Mac app
runs for the `bridge` branch only; nothing is built on GitHub for this branch.
`bridge/test/touch_test.js` checks phone play in a Chrome set up as a phone.
