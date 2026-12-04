#!/bin/bash
# The phone play version. Builds chiaki-ng with browser play on this Mac, with the controller
# on the screen for phones and tablets added (BROWSER_PLAY.md, "Playing on a phone or tablet"),
# and puts it in Applications, with the two helpers (Start chiaki-ng with browser play, Make a
# free link) on the Desktop. It takes the place of a chiaki-ng installed by the Mac version's
# line; that line (from the bridge branch) puts the version without phone play back.
#
# In Terminal, paste this line and press Return:
#
#   /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Tanish047/chiaki-ng/phone/build-on-this-mac.sh)"
#
# It takes about 15 to 45 minutes and about 10 GB of disk. It may ask for this Mac's password
# (for Apple's command line tools and Homebrew). What it builds stays in ~/chiaki-ng-build;
# the log is ~/chiaki-ng-build/build.log. Running it again builds the newest version.

set -euo pipefail

REPO="${CHIAKI_BUILD_REPO:-https://github.com/Tanish047/chiaki-ng.git}"
BRANCH="${CHIAKI_BUILD_BRANCH:-phone}"
PATCH_SHA="2800d795eaf41be75bef2021445aaa070ee8625483609380960386126bb4e471"
RECORDER_SHA="65b7055cc1c055da506655374246f6e88801deedba5606f8cedf6d8c5da0cfdb"
PHONE_SHA="fb3afc14fbd6b4a4878b9626272253c7e29c56b5afea207bbc3807951059b3f4"
WORK="$HOME/chiaki-ng-build"
LOG="$WORK/build.log"
CI_MODE="${CHIAKI_BUILD_CI:-0}" # 1: a test run on a build machine, nobody at the keyboard
RELINK_OPENSSL4=0

mkdir -p "$WORK"
exec > >(tee -a "$LOG") 2>&1

say() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }
finish_brew() {
	if [ "$RELINK_OPENSSL4" = 1 ]; then brew link openssl@4 >/dev/null 2>&1 || true; fi
	RELINK_OPENSSL4=0
}
fail() {
	trap - ERR
	finish_brew
	printf '\n\033[1;31mStopped: %s\033[0m\n' "$*"
	printf 'The whole log is in %s. Send a screenshot of the last lines, or that file, to Tanish.\n' "$LOG"
	exit 1
}
trap 'fail "the step above went wrong (line $LINENO)."' ERR
# runs a command for at most $1 seconds
limited() {
	local secs="$1"; shift
	if command -v perl >/dev/null 2>&1; then perl -e 'alarm shift; exec @ARGV or exit 127' "$secs" "$@"; else "$@"; fi
}

# ---------- this Mac ----------
[ "$(uname -s)" = "Darwin" ] || fail "this script is for a Mac."
MACOS="$(sw_vers -productVersion)"
ARCH="$(uname -m)"
say "Building chiaki-ng with browser play on macOS $MACOS ($ARCH), started $(date '+%H:%M'). This takes about 15 to 45 minutes."
if [ "$ARCH" != "arm64" ]; then
	echo "This Mac has an Intel chip. Homebrew no longer has ready-made libraries for Intel Macs, so they are built here: this can take several hours."
elif [ "${MACOS%%.*}" -lt 15 ]; then
	echo "This Mac runs macOS $MACOS. Homebrew has ready-made libraries for macOS 15 and newer only, so they are built here: this can take several hours. Updating macOS first makes it much faster."
fi
FREE_GB="$(df -g "$HOME" | awk 'NR==2 {print $4}')"
if [ "${FREE_GB:-0}" -lt 10 ]; then
	fail "only ${FREE_GB} GB are free on this Mac; about 10 GB are needed. Free some space and run it again."
fi
if [ "$CI_MODE" != 1 ] && pgrep -x chiaki >/dev/null 2>&1; then
	fail "chiaki-ng is open. Quit it (chiaki-ng menu, Quit chiaki-ng) and run this again."
fi
# keep the Mac awake while this runs (the display may still turn off)
caffeinate -ims -w $$ >/dev/null 2>&1 &

# ---------- Apple's command line tools (compiler, git) ----------
if ! xcode-select -p >/dev/null 2>&1; then
	say "Installing Apple's command line tools"
	xcode-select --install >/dev/null 2>&1 || true
	echo "A window asks to install the command line tools: click Install, accept, and wait until it says the software was installed."
	until xcode-select -p >/dev/null 2>&1; do sleep 15; done
	echo "The command line tools are installed."
fi

# ---------- Homebrew and the libraries ----------
find_brew() {
	if [ -x /opt/homebrew/bin/brew ]; then echo /opt/homebrew/bin/brew
	elif [ -x /usr/local/bin/brew ]; then echo /usr/local/bin/brew
	fi
}
BREW="$(find_brew)"
if [ -z "$BREW" ]; then
	say "Installing Homebrew (it asks for this Mac's password; the letters do not show while you type)"
	if [ "$CI_MODE" = 1 ]; then export NONINTERACTIVE=1; fi
	/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
	BREW="$(find_brew)"
	[ -n "$BREW" ] || fail "Homebrew did not install."
fi
eval "$("$BREW" shellenv)"
export HOMEBREW_NO_INSTALL_CLEANUP=1 HOMEBREW_NO_ENV_HINTS=1 HOMEBREW_NO_AUTO_UPDATE=1
BP="$(brew --prefix)"

say "Installing the libraries chiaki-ng needs (Qt, FFmpeg and about a dozen more). The first time this downloads a few GB."
brew update || echo "(Homebrew could not update its list; carrying on with the one it has)"
brew install qt@6 ffmpeg opus openssl@3 cmake ninja nasm protobuf@29 speexdsp libplacebo json-c miniupnpc libevent
if ! command -v pkg-config >/dev/null 2>&1; then brew install pkgconf; fi
# a newer OpenSSL linked into Homebrew's folders would be picked up instead of 3; it is put back at the end
if [ -L "$BP/include/openssl" ] && readlink "$BP/include/openssl" | grep -q 'openssl@4'; then
	brew unlink openssl@4 && RELINK_OPENSSL4=1
fi

# chiaki-ng's code generator needs Python's protobuf module: a private copy, nothing installed for the system
if [ ! -x "$WORK/venv/bin/python3" ]; then python3 -m venv "$WORK/venv"; fi
"$WORK/venv/bin/python3" -m pip install --quiet --disable-pip-version-check --upgrade 'protobuf>=5,<6' setuptools
export VIRTUAL_ENV="$WORK/venv" PATH="$WORK/venv/bin:$PATH"
PY="$WORK/venv/bin/python3"

# ---------- chiaki-ng with browser play ----------
say "Downloading chiaki-ng with browser play"
SRC="$WORK/chiaki-ng"
rm -rf "$SRC"
git clone --quiet --depth 1 --branch "$BRANCH" --recurse-submodules "$REPO" "$SRC"
cd "$SRC"
if [ -d bridge/src ]; then
	echo "Browser play is already part of this version ($(git rev-parse --short HEAD))."
else
	echo "$PATCH_SHA  chiaki-ng-browser-play.patch" | shasum -a 256 -c - || fail "the browser play patch is not the expected one."
	git apply --exclude=.github/workflows/build-browser-play-macos.yml chiaki-ng-browser-play.patch
	echo "Browser play is added ($(git rev-parse --short HEAD))."
fi
# The session recorder, an addition to browser play for the Mac: every browser session is
# written down, one line a second, to find where delay comes from (BROWSER_PLAY.md).
if [ -f gui/src/bridgerecorder.cpp ]; then
	echo "The session recorder is already part of this version."
else
	echo "$RECORDER_SHA  chiaki-ng-browser-play-recorder.patch" | shasum -a 256 -c - || fail "the session recorder patch is not the expected one."
	git apply chiaki-ng-browser-play-recorder.patch
	echo "The session recorder is added."
fi
# Phone play, a third patch on top: a touch screen gets the PlayStation controller drawn over
# the picture, and a real controller in the browser is passed on (BROWSER_PLAY.md).
if [ -f bridge/test/touch_test.js ]; then
	echo "Phone play is already part of this version."
else
	[ -f chiaki-ng-browser-play-phone.patch ] || fail "this branch has no phone play patch. The phone play version is on the phone branch."
	echo "$PHONE_SHA  chiaki-ng-browser-play-phone.patch" | shasum -a 256 -c - || fail "the phone play patch is not the expected one."
	git apply chiaki-ng-browser-play-phone.patch
	echo "Phone play is added."
fi

SDL="$WORK/sdl"
if [ ! -f "$SDL/lib/libSDL2-2.0.0.dylib" ] || [ ! -f "$SDL/lib/libSDL3.dylib" ]; then
	say "Building SDL (controllers and sound)"
	rm -rf "$SDL" "$WORK/sdl-src"
	# the script works in the folder above its own, so it gets a folder of its own
	mkdir -p "$WORK/sdl-src/scripts"
	cp scripts/build-sdl2-compat.sh "$WORK/sdl-src/scripts/"
	INSTALL_PREFIX="$SDL" bash "$WORK/sdl-src/scripts/build-sdl2-compat.sh"
	rm -rf "$WORK/sdl-src"
fi
cp "$SDL/lib/pkgconfig/sdl2-compat.pc" "$SDL/lib/pkgconfig/sdl2.pc"
export PKG_CONFIG_PATH="$SDL/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

say "Building chiaki-ng (the longest step)"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCHIAKI_ENABLE_CLI=OFF -DCHIAKI_ENABLE_STEAMDECK_NATIVE=OFF \
	-DCHIAKI_ENABLE_BRIDGE=ON -DPYTHON_EXECUTABLE="$PY" -DPython_EXECUTABLE="$PY" \
	-DOPENSSL_ROOT_DIR="$BP/opt/openssl@3" -DOPENSSL_INCLUDE_DIR="$BP/opt/openssl@3/include" \
	-DOPENSSL_CRYPTO_LIBRARY="$BP/opt/openssl@3/lib/libcrypto.dylib" -DOPENSSL_SSL_LIBRARY="$BP/opt/openssl@3/lib/libssl.dylib" \
	-DCMAKE_PREFIX_PATH="$SDL;$BP/opt/openssl@3;$BP/opt/qt@6;$BP/opt/protobuf@29"
export CPATH="$BP/opt/ffmpeg/include"
cmake --build build --target chiaki

say "Checking the keyboard and mouse handling"
CHECK_HOME="$(mktemp -d)"
if limited 180 env HOME="$CHECK_HOME" QT_QPA_PLATFORM=offscreen build/gui/chiaki.app/Contents/MacOS/chiaki --kbm-check > "$WORK/kbm-check.txt" 2>&1; then
	grep -E "Automatic check|Mock console" "$WORK/kbm-check.txt" || true
else
	echo "(the keyboard and mouse self-check did not finish here; it does not stop chiaki-ng from working. Details: $WORK/kbm-check.txt)"
fi
rm -rf "$CHECK_HOME"

# ---------- the app, packed as the release build packs it ----------
say "Packing the app"
APP="$WORK/chiaki-ng.app"
rm -rf "$APP"
cp -a build/gui/chiaki.app "$APP"
cp scripts/qtwebengine_import.qml gui/src/qml/
"$BP/opt/qt@6/bin/macdeployqt" "$APP" -qmldir="$PWD/gui/src/qml" -libpath="$BP/lib"
mkdir -p "$APP/Contents/Resources/vulkan/icd.d"
if [ ! -d "$WORK/MoltenVK/MoltenVK/dynamic/dylib/macOS" ]; then
	curl -fsSL -o "$WORK/MoltenVK-macos.tar" https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-macos.tar
	tar -xf "$WORK/MoltenVK-macos.tar" -C "$WORK"
	rm -f "$WORK/MoltenVK-macos.tar"
fi
cp "$WORK/MoltenVK/MoltenVK/dynamic/dylib/macOS/"* "$APP/Contents/Resources/vulkan/icd.d"
"$BP/opt/qt@6/bin/macdeployqt" "$APP" -qmldir="$PWD/gui/src/qml" -libpath="$BP/lib"
HELPER="$APP/Contents/Frameworks/QtWebEngineCore.framework/Helpers/QtWebEngineProcess.app"
if [ -d "$HELPER" ] && [ ! -e "$HELPER/Contents/Frameworks" ]; then
	ln -s ../../../../../../../Frameworks "$HELPER/Contents/Frameworks"
fi
# SDL next to the program (sdl2-compat looks for libSDL3.dylib there), as in the release build
cp -L "$SDL/lib/libSDL3.dylib" "$APP/Contents/MacOS/libSDL3.dylib"
cp -L "$SDL/lib/libSDL2-2.0.0.dylib" "$APP/Contents/MacOS/libSDL2-2.0.0.dylib"
chmod u+w "$APP/Contents/MacOS/"libSDL*.dylib
install_name_tool -id @executable_path/libSDL3.dylib "$APP/Contents/MacOS/libSDL3.dylib"
install_name_tool -id @executable_path/libSDL2-2.0.0.dylib "$APP/Contents/MacOS/libSDL2-2.0.0.dylib"
for old in "$SDL/lib/libSDL2-2.0.0.dylib" @rpath/libSDL2-2.0.0.dylib "$BP/lib/libSDL2-2.0.0.dylib" /usr/local/lib/libSDL2-2.0.0.dylib; do
	install_name_tool -change "$old" @executable_path/libSDL2-2.0.0.dylib "$APP/Contents/MacOS/chiaki" 2>/dev/null || true
done
if [ ! -e "$APP/Contents/Frameworks/vulkan" ] && [ ! -L "$APP/Contents/Frameworks/vulkan" ]; then
	ln -s libvulkan.1.dylib "$APP/Contents/Frameworks/vulkan"
fi
codesign --force --entitlements gui/entitlements.xml --deep --sign - "$APP"
codesign --verify --deep "$APP"
if otool -L "$APP/Contents/MacOS/chiaki" | grep -q "$WORK/sdl"; then
	fail "the app still points at SDL in the build folder."
fi

# ---------- into Applications, helpers onto the Desktop ----------
DEST="/Applications/chiaki-ng.app"
if [ ! -w /Applications ]; then
	mkdir -p "$HOME/Applications"
	DEST="$HOME/Applications/chiaki-ng.app"
fi
rm -rf "$DEST"
ditto "$APP" "$DEST"
mkdir -p "$HOME/Desktop"
for h in "Start chiaki-ng with browser play.command" "Make a free link for another network.command"; do
	cp "scripts/macos/$h" "$HOME/Desktop/$h"
	chmod +x "$HOME/Desktop/$h"
done
cp BROWSER_PLAY.md "$WORK/BROWSER_PLAY.md"
VERSION="$(git rev-parse --short HEAD)"
finish_brew

# the build folder is no longer needed; SDL, MoltenVK and Python stay for the next run
cd "$WORK"
rm -rf "$SRC" "$APP"
trap - ERR

say "Done at $(date '+%H:%M'). chiaki-ng with browser play ($VERSION) is in $(dirname "$DEST")."
echo "On the Desktop: \"Start chiaki-ng with browser play\" and \"Make a free link for another network\"."
echo "Every browser session is recorded, to find where delay comes from: \"Show recordings\" in the browser play window opens the folder."
echo "This is the phone play version: on a phone or tablet, open the same link and the controller appears on the screen."
echo "Next: the \"Host the game\" guide, from step 2 (Switch on Remote Play)."
