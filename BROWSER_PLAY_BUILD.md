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
