#!/bin/bash
# Builds ps5-bridge (browser play as a server) on this Ubuntu computer and starts it as a
# service: a cloud server (Oracle Cloud's free Ampere server, any other) or a small computer
# next to the router. It plays a PS5 in a web browser, with the browser's keyboard and mouse.
# Nothing is shown or played on the server itself.
#
# Signed in to the server (SSH), paste this line and press Return:
#
#   bash -c "$(curl -fsSL https://raw.githubusercontent.com/Tanish047/chiaki-ng/bridge/build-on-this-server.sh)"
#
# It takes about 5 to 15 minutes and about 3 GB of disk while it builds. It uses sudo to
# install Ubuntu's packages and the two services. Made for Ubuntu 24.04 on an Arm (aarch64)
# or Intel/AMD (x86_64) computer. Running it again builds the newest version and keeps the
# settings, the PIN and the pairing with the PS5.
#
# Afterwards:   ps5-bridge setup    how this server reaches the PS5 (once)
#               ps5-bridge show     the link for the player and the PIN

set -euo pipefail

REPO="${CHIAKI_BUILD_REPO:-https://github.com/Tanish047/chiaki-ng.git}"
BRANCH="${CHIAKI_BUILD_BRANCH:-bridge}"
PATCH_SHA="2800d795eaf41be75bef2021445aaa070ee8625483609380960386126bb4e471"
SERVER_PATCH_SHA="3b9b5dabbb570b8c88412ef1d5630ce5ecc56f07e3af503ada6a89fab693b9aa"
WORK="$HOME/ps5-bridge-build"
LOG="$WORK/build.log"
CI_MODE="${CHIAKI_BUILD_CI:-0}" # 1: a test run on a build machine, nobody at the keyboard
PORT=8090
UDP_FIRST=50000
UDP_LAST=50100

mkdir -p "$WORK"
exec > >(tee -a "$LOG") 2>&1

say() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }
fail() {
	trap - ERR
	printf '\n\033[1;31mStopped: %s\033[0m\n' "$*"
	printf 'The whole log is in %s. Send the last lines, or that file, to Tanish.\n' "$LOG"
	exit 1
}
trap 'fail "the step above went wrong (line $LINENO)."' ERR

# ---------- this computer ----------
[ "$(uname -s)" = "Linux" ] || fail "this script is for a Linux server (Ubuntu). On a Mac, use build-on-this-mac.sh."
command -v apt-get >/dev/null 2>&1 || fail "this script needs Ubuntu (or Debian): there is no apt-get here."
ARCH="$(uname -m)"
case "$ARCH" in
	aarch64|arm64) CF_ARCH=arm64 ;;
	x86_64|amd64) CF_ARCH=amd64 ;;
	*) fail "this computer's processor ($ARCH) is not one this was made for (aarch64 or x86_64)." ;;
esac
OS_NAME="Linux"; OS_ID=""; OS_VERSION=""
if [ -r /etc/os-release ]; then
	# shellcheck disable=SC1091
	. /etc/os-release
	OS_NAME="${PRETTY_NAME:-Linux}"; OS_ID="${ID:-}"; OS_VERSION="${VERSION_ID:-}"
fi
say "Building ps5-bridge on $OS_NAME ($ARCH), started $(date '+%H:%M'). This takes about 5 to 15 minutes."
if [ "$OS_ID" = "ubuntu" ]; then
	case "$OS_VERSION" in
		24.04) ;;
		2[0-3].*) fail "this is Ubuntu $OS_VERSION. Ubuntu 24.04 or newer is needed (its Qt is new enough). On Oracle Cloud, make the server again with the image Canonical Ubuntu 24.04." ;;
		*) echo "This was made and tested on Ubuntu 24.04. This is Ubuntu $OS_VERSION: it should work, but has not been tried." ;;
	esac
else
	echo "This was made and tested on Ubuntu 24.04. This is $OS_NAME: it may work, but has not been tried."
fi

if [ "$(id -u)" = 0 ]; then
	SUDO=""
	RUN_USER="root"
else
	command -v sudo >/dev/null 2>&1 || fail "sudo is needed to install packages and the service, and it is not on this computer."
	if [ "$CI_MODE" = 1 ]; then
		sudo -n true 2>/dev/null || fail "sudo asks for a password here, and nobody is at the keyboard."
	else
		sudo -v || fail "sudo is needed to install packages and the service."
	fi
	SUDO="sudo"
	RUN_USER="$(id -un)"
fi
FREE_MB="$(df -Pm "$HOME" | awk 'NR==2 {print $4}')"
if [ "${FREE_MB:-0}" -lt 3500 ]; then
	fail "only ${FREE_MB} MB are free here; about 3.5 GB are needed while building. Free some space and run it again."
fi
MEM_MB="$(awk '/^MemTotal:/ {print int($2/1024)}' /proc/meminfo 2>/dev/null || echo 2048)"
CORES="$(nproc 2>/dev/null || echo 1)"
# about 1.2 GB of memory for every compiler that runs at the same time
JOBS=$(( MEM_MB / 1200 ))
[ "$JOBS" -lt 1 ] && JOBS=1
[ "$JOBS" -gt "$CORES" ] && JOBS="$CORES"
echo "$CORES processor cores, $MEM_MB MB of memory: building with $JOBS at a time."
if [ "$MEM_MB" -lt 1500 ] && [ "$(awk '/^SwapTotal:/ {print int($2/1024)}' /proc/meminfo)" -lt 1000 ]; then
	echo "This computer has little memory and no swap space. Should the build stop with \"Killed\", add swap and run this again:"
	echo "  sudo fallocate -l 2G /swapfile && sudo chmod 600 /swapfile && sudo mkswap /swapfile && sudo swapon /swapfile"
fi

# ---------- Ubuntu's packages ----------
say "Installing what the build needs from Ubuntu (compiler, Qt, FFmpeg, SDL ...)"
export DEBIAN_FRONTEND=noninteractive
APT_OPTS=(-y -q -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold -o DPkg::Lock::Timeout=300)
$SUDO apt-get update -q
$SUDO env DEBIAN_FRONTEND=noninteractive NEEDRESTART_MODE=a apt-get install "${APT_OPTS[@]}" --no-install-recommends \
	build-essential cmake ninja-build git pkg-config curl ca-certificates \
	python3 python3-protobuf protobuf-compiler \
	qt6-base-dev libgl1-mesa-dev \
	libsdl2-dev libavcodec-dev libavutil-dev libavformat-dev libopus-dev \
	libssl-dev libjson-c-dev libminiupnpc-dev libevent-dev zlib1g-dev
QT_VERSION="$(dpkg-query -W -f='${Version}' qt6-base-dev 2>/dev/null || true)"
echo "Qt from Ubuntu: ${QT_VERSION:-unknown}"

# ---------- the source ----------
say "Getting chiaki-ng's source and putting browser play into it"
SRC="$WORK/src"
BUILD="$WORK/build"
rm -rf "$SRC" "$BUILD"
git clone --quiet --depth 1 --branch "$BRANCH" --recurse-submodules --shallow-submodules "$REPO" "$SRC"
cd "$SRC"
echo "Source: $(git log -1 --format='%h %s')"
for f in chiaki-ng-browser-play.patch chiaki-ng-browser-play-server.patch; do
	[ -f "$f" ] || fail "$f is not in the source. Is this the bridge branch?"
done
echo "$PATCH_SHA  chiaki-ng-browser-play.patch" | sha256sum -c - || fail "the browser play patch is not the expected one."
echo "$SERVER_PATCH_SHA  chiaki-ng-browser-play-server.patch" | sha256sum -c - || fail "the server patch is not the expected one."
# first browser play as the Mac has it, then what the server adds to it
git apply --exclude=.github/workflows/build-browser-play-macos.yml chiaki-ng-browser-play.patch
git apply chiaki-ng-browser-play-server.patch
[ -f gui/src/bridgeserver.cpp ] && [ -f bridge/src/h265.cpp ] || fail "the server's source files did not arrive."

# ---------- build ----------
say "Building (this is the long part; the last lines of progress are shown as it goes)"
cmake -S "$SRC" -B "$BUILD" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCHIAKI_ENABLE_GUI=OFF -DCHIAKI_ENABLE_SERVER=ON \
	-DCHIAKI_ENABLE_CLI=OFF -DCHIAKI_ENABLE_TESTS=OFF \
	-DCHIAKI_ENABLE_STEAMDECK_NATIVE=OFF -DCHIAKI_ENABLE_STEAM_SHORTCUT=OFF \
	-DCHIAKI_ENABLE_SETSU=OFF -DCHIAKI_ENABLE_SPEEX=OFF -DCHIAKI_ENABLE_PI_DECODER=OFF \
	-DCHIAKI_USE_SYSTEM_CURL=OFF -DCURL_USE_LIBPSL=OFF -DUSE_LIBIDN2=OFF -DUSE_NGHTTP2=OFF \
	-DCURL_USE_LIBSSH2=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON \
	-DPYTHON_EXECUTABLE=/usr/bin/python3 -DPython_EXECUTABLE=/usr/bin/python3 -DPython3_EXECUTABLE=/usr/bin/python3 \
	> "$WORK/cmake-configure.txt" 2>&1 || { tail -n 40 "$WORK/cmake-configure.txt"; fail "the build could not be set up (the lines above say why)."; }
grep -E "FFMPEG Decoder|Found SDL2|Found OpenSSL" "$WORK/cmake-configure.txt" | sed 's/^-- /  /' || true
ninja -C "$BUILD" -j "$JOBS" ps5-bridge > "$WORK/ninja.txt" 2>&1 &
NINJA_PID=$!
while kill -0 "$NINJA_PID" 2>/dev/null; do
	sleep 30
	LAST="$(grep -oE '^\[[0-9]+/[0-9]+\]' "$WORK/ninja.txt" 2>/dev/null | tail -n 1 || true)"
	[ -n "$LAST" ] && echo "  built $LAST"
done
if ! wait "$NINJA_PID"; then
	grep -E -B2 -A12 "error|FAILED|Killed" "$WORK/ninja.txt" | tail -n 60 || tail -n 40 "$WORK/ninja.txt"
	fail "the build failed (the lines above say where). \"Killed\" means it ran out of memory: add swap (see the top of this run) and run it again."
fi
[ -x "$BUILD/server/ps5-bridge" ] || fail "the build finished without making ps5-bridge."

# ---------- check it, before anything is installed ----------
say "Checking the new ps5-bridge on this computer (no PS5 needed)"
CHECK_HOME="$(mktemp -d)"
if env HOME="$CHECK_HOME" XDG_CONFIG_HOME="$CHECK_HOME/.config" timeout 120 "$BUILD/server/ps5-bridge" check > "$WORK/check.txt" 2>&1; then
	grep -E "^(ok  |FAIL|Automatic check)" "$WORK/check.txt" || true
else
	grep -E "^(ok  |FAIL|Automatic check)" "$WORK/check.txt" || tail -n 30 "$WORK/check.txt"
	fail "the new ps5-bridge did not pass its own check. Nothing was installed or changed."
fi

# ---------- install ----------
say "Installing ps5-bridge"
$SUDO install -m 0755 "$BUILD/server/ps5-bridge" /usr/local/bin/ps5-bridge
RUN_HOME="$HOME"
CONF_DIR="$RUN_HOME/.config/ps5-bridge"
CONF="$CONF_DIR/server.ini"
# the PIN, the pairing with the PS5 and the PlayStation Network sign-in are kept in these two
# folders: for this user only
mkdir -p "$CONF_DIR" "$RUN_HOME/.config/Chiaki"
chmod 700 "$CONF_DIR" "$RUN_HOME/.config/Chiaki"
if [ ! -f "$CONF" ]; then
	PIN="$(od -An -N4 -tu4 /dev/urandom | awk '{printf "%06d", $1 % 1000000}')"
	cat > "$CONF" <<EOF
[web]
port=$PORT
bind=0.0.0.0
pin=$PIN
udp_first=$UDP_FIRST
udp_last=$UDP_LAST
public_url=

[ps5]
route=direct
host=
nickname=
duid=
passcode=

[stream]
codec=auto
resolution=720
fps=60
bitrate=8000

[idle]
seconds=60
sleep_ps5=false
EOF
	chmod 600 "$CONF"
	echo "New settings file: $CONF"
else
	echo "Keeping the settings in $CONF"
	PORT="$(awk -F= '/^\[/{s=$0} s=="[web]" && $1=="port" {print $2}' "$CONF" | tr -d ' \r' | head -n 1)"
	case "$PORT" in ''|*[!0-9]*) PORT=8090 ;; esac
	U1="$(awk -F= '/^\[/{s=$0} s=="[web]" && $1=="udp_first" {print $2}' "$CONF" | tr -d ' \r' | head -n 1)"
	U2="$(awk -F= '/^\[/{s=$0} s=="[web]" && $1=="udp_last" {print $2}' "$CONF" | tr -d ' \r' | head -n 1)"
	case "$U1$U2" in ''|*[!0-9]*) ;; *) if [ "$U1" -ge 1024 ] && [ "$U2" -ge "$U1" ]; then UDP_FIRST="$U1"; UDP_LAST="$U2"; fi ;; esac
fi

# The free https address: a Cloudflare quick tunnel (no account, no domain) carries the page
# and its few messages. The game's picture does not pass through it: that goes straight
# between this server and the browser.
say "Installing the free https address (Cloudflare quick tunnel)"
LINK_OK=1
if ! command -v cloudflared >/dev/null 2>&1; then
	DEB="$WORK/cloudflared.deb"
	if curl -fL --retry 3 -sS "https://github.com/cloudflare/cloudflared/releases/latest/download/cloudflared-linux-$CF_ARCH.deb" -o "$DEB" \
		&& $SUDO dpkg -i "$DEB" >/dev/null 2>&1; then
		rm -f "$DEB"
	else
		LINK_OK=0
		echo "cloudflared could not be installed. ps5-bridge works without it at http://<this server's address>:$PORT (see the end of this run)."
	fi
fi
$SUDO tee /usr/local/bin/ps5-bridge-link >/dev/null <<'EOF'
#!/bin/bash
# Keeps a free https address for ps5-bridge (a Cloudflare quick tunnel) and writes it to
# ~/.config/ps5-bridge/link.txt, where "ps5-bridge show" reads it. Every start gives a new
# address. Run by the ps5-bridge-link service.
CONF="$HOME/.config/ps5-bridge/server.ini"
STATE="$HOME/.config/ps5-bridge/link.txt"
PORT="$(awk -F= '/^\[/{s=$0} s=="[web]" && $1=="port" {print $2}' "$CONF" 2>/dev/null | tr -d ' \r' | head -n 1)"
case "$PORT" in ''|*[!0-9]*) PORT=8090 ;; esac
mkdir -p "$(dirname "$STATE")"
: > "$STATE"
# wait for ps5-bridge itself
for _ in $(seq 1 60); do
	curl -s -o /dev/null --max-time 2 "http://127.0.0.1:$PORT/api/status" && break
	sleep 2
done
# When an address ends, a new one is asked for 15 seconds later. When Cloudflare gives none (it
# limits how many it hands out), the waits double each time, up to five minutes.
WAIT=15
while :; do
	STARTED="$(date +%s)"
	SHOWN=""
	cloudflared tunnel --no-autoupdate --url "http://127.0.0.1:$PORT" 2>&1 | while IFS= read -r line; do
		URL="$(printf '%s' "$line" | grep -oE 'https://[a-z0-9-]+\.trycloudflare\.com' | grep -v '^https://api\.' | head -n 1)"
		if [ -n "$URL" ] && [ -z "$SHOWN" ]; then
			SHOWN=1
			printf '%s\n' "$URL" > "$STATE"
			echo "Link for the player: $URL"
		elif printf '%s' "$line" | grep -q 'status 429'; then
			echo "Cloudflare gives out no free address right now (too many were asked for from this network)."
		elif printf '%s' "$line" | grep -qE ' ERR | FTL |provisioning failed'; then
			echo "$line"
		fi
	done
	: > "$STATE"
	if [ $(( $(date +%s) - STARTED )) -ge 300 ]; then WAIT=15; fi
	echo "The address has ended. Asking for a new one in $WAIT seconds."
	sleep "$WAIT"
	WAIT=$(( WAIT * 2 ))
	if [ "$WAIT" -gt 300 ]; then WAIT=300; fi
done
EOF
$SUDO chmod 0755 /usr/local/bin/ps5-bridge-link

# ---------- the firewall on this computer ----------
# The page (TCP $PORT) and the picture (UDP $UDP_FIRST to $UDP_LAST). Oracle's Ubuntu images
# refuse everything but SSH until a rule says otherwise; elsewhere there is often no firewall.
say "Opening this computer's own firewall for the page and the picture"
if command -v ufw >/dev/null 2>&1 && $SUDO ufw status 2>/dev/null | grep -q "^Status: active"; then
	$SUDO ufw allow "$PORT/tcp" >/dev/null && $SUDO ufw allow "$UDP_FIRST:$UDP_LAST/udp" >/dev/null && echo "ufw: allowed TCP $PORT and UDP $UDP_FIRST to $UDP_LAST"
elif command -v iptables >/dev/null 2>&1 && $SUDO iptables -S INPUT >/dev/null 2>&1; then
	if $SUDO iptables -S INPUT | grep -qE -- "-j (REJECT|DROP)|-P INPUT (DROP|REJECT)"; then
		$SUDO iptables -C INPUT -p tcp --dport "$PORT" -m comment --comment ps5-bridge -j ACCEPT 2>/dev/null \
			|| $SUDO iptables -I INPUT 1 -p tcp --dport "$PORT" -m comment --comment ps5-bridge -j ACCEPT
		$SUDO iptables -C INPUT -p udp --dport "$UDP_FIRST:$UDP_LAST" -m comment --comment ps5-bridge -j ACCEPT 2>/dev/null \
			|| $SUDO iptables -I INPUT 1 -p udp --dport "$UDP_FIRST:$UDP_LAST" -m comment --comment ps5-bridge -j ACCEPT
		if command -v netfilter-persistent >/dev/null 2>&1; then
			$SUDO netfilter-persistent save >/dev/null 2>&1 || true
		elif [ -d /etc/iptables ]; then
			$SUDO sh -c 'iptables-save > /etc/iptables/rules.v4' || true
		fi
		echo "iptables: allowed TCP $PORT and UDP $UDP_FIRST to $UDP_LAST (and saved, where this computer keeps its rules)"
	else
		echo "This computer's firewall refuses nothing: no rule needed."
	fi
else
	echo "No firewall found on this computer: no rule needed."
fi

# ---------- the services ----------
HAVE_SYSTEMD=0
if command -v systemctl >/dev/null 2>&1 && [ -d /run/systemd/system ]; then HAVE_SYSTEMD=1; fi
if [ "$HAVE_SYSTEMD" = 1 ]; then
	say "Starting ps5-bridge as a service (it starts with the computer from now on)"
	$SUDO tee /etc/systemd/system/ps5-bridge.service >/dev/null <<EOF
[Unit]
Description=PS5 browser play (ps5-bridge)
After=network-online.target
Wants=network-online.target

[Service]
User=$RUN_USER
Environment=HOME=$RUN_HOME
Environment=XDG_RUNTIME_DIR=/run/ps5-bridge
RuntimeDirectory=ps5-bridge
RuntimeDirectoryMode=0700
WorkingDirectory=$RUN_HOME
ExecStart=/usr/local/bin/ps5-bridge run
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF
	$SUDO tee /etc/systemd/system/ps5-bridge-link.service >/dev/null <<EOF
[Unit]
Description=Free https address for ps5-bridge (Cloudflare quick tunnel)
After=network-online.target ps5-bridge.service
Wants=network-online.target

[Service]
User=$RUN_USER
Environment=HOME=$RUN_HOME
ExecStart=/usr/local/bin/ps5-bridge-link
Restart=always
RestartSec=15

[Install]
WantedBy=multi-user.target
EOF
	$SUDO systemctl daemon-reload
	$SUDO systemctl enable ps5-bridge.service >/dev/null 2>&1
	$SUDO systemctl restart ps5-bridge.service
	if [ "$LINK_OK" = 1 ]; then
		$SUDO systemctl enable ps5-bridge-link.service >/dev/null 2>&1
		$SUDO systemctl restart ps5-bridge-link.service
	fi
else
	say "This computer has no systemd: starting ps5-bridge for this check only"
	echo "To keep it running, start it yourself:  ps5-bridge run   (and, for the free address,  ps5-bridge-link)"
	cd "$RUN_HOME"
	nohup /usr/local/bin/ps5-bridge run > "$WORK/run.txt" 2>&1 &
	echo $! > "$WORK/run.pid"
fi

# ---------- is it answering? ----------
ANSWER=""
for _ in $(seq 1 30); do
	ANSWER="$(curl -s --max-time 3 "http://127.0.0.1:$PORT/api/status" || true)"
	[ -n "$ANSWER" ] && break
	sleep 1
done
case "$ANSWER" in
	*'"ondemand":true'*) echo "ps5-bridge is answering on port $PORT: $ANSWER" ;;
	*)
		[ "$HAVE_SYSTEMD" = 1 ] && $SUDO journalctl -u ps5-bridge -n 30 --no-pager 2>/dev/null || tail -n 30 "$WORK/run.txt" 2>/dev/null || true
		fail "ps5-bridge was installed but is not answering on port $PORT (its last lines are above)."
		;;
esac
LINK=""
if [ "$HAVE_SYSTEMD" = 1 ] && [ "$LINK_OK" = 1 ]; then
	for _ in $(seq 1 45); do
		LINK="$(head -n 1 "$CONF_DIR/link.txt" 2>/dev/null || true)"
		[ -n "$LINK" ] && break
		sleep 2
	done
fi
if [ "$HAVE_SYSTEMD" != 1 ] && [ -f "$WORK/run.pid" ] && [ "$CI_MODE" != 1 ]; then
	kill "$(cat "$WORK/run.pid")" 2>/dev/null || true
fi
PUBLIC_IP="$(curl -4 -fsS --max-time 8 https://api.ipify.org 2>/dev/null || curl -4 -fsS --max-time 8 https://checkip.amazonaws.com 2>/dev/null || true)"
PUBLIC_IP="$(printf '%s' "$PUBLIC_IP" | tr -cd '0-9.')"

# ---------- tidy up ----------
cd "$HOME"
rm -rf "$SRC" "$BUILD" "$CHECK_HOME"

if [ "$HAVE_SYSTEMD" = 1 ]; then
	say "Done, at $(date '+%H:%M'). ps5-bridge is installed and running."
else
	say "Done, at $(date '+%H:%M'). ps5-bridge is installed. Start it with:  ps5-bridge run"
fi
PIN_NOW="$(awk -F= '/^\[/{s=$0} s=="[web]" && $1=="pin" {print $2}' "$CONF" | tr -d ' \r' | head -n 1)"
cat <<EOF

  What is left to do, once:

  1. Tell it how to reach the PS5 (it asks a few questions):

         ps5-bridge setup

  2. Recommended, in the cloud provider's own firewall (Oracle Cloud: Networking >
     Virtual cloud networks > the network > Security Lists > Add Ingress Rules;
     source 0.0.0.0/0):

         UDP  $UDP_FIRST to $UDP_LAST    the game's picture (without it, it still works from most
                                 home networks, but not from all)
         TCP  $PORT              only if the address without https, below, is wanted

  Then give the player the link and the PIN:

EOF
if [ -n "$LINK" ]; then
	echo "         Link:  $LINK"
	echo "         PIN:   $PIN_NOW"
	echo "         Both:  $LINK/#pin=$PIN_NOW"
	echo
	echo "  This free address is a new one whenever the server or the link service restarts."
	echo "  The current one, any time:   ps5-bridge show"
else
	if [ "$LINK_OK" != 1 ]; then
		echo "         ps5-bridge show     (no free https address: cloudflared could not be installed)"
	elif [ "$HAVE_SYSTEMD" = 1 ]; then
		echo "         ps5-bridge show     (the free https address was not ready yet; try it in a minute)"
	else
		echo "         ps5-bridge show     (the free https address is there once ps5-bridge-link is running too)"
	fi
	echo "         PIN:   $PIN_NOW"
fi
[ -n "$PUBLIC_IP" ] && echo "  Without https (works, but the mouse is less smooth and Esc is not captured):  http://$PUBLIC_IP:$PORT"
echo
echo "  Settings (picture size, bitrate, idle time):  $CONF"
if [ "$HAVE_SYSTEMD" = 1 ]; then
	echo "  After changing them:                          sudo systemctl restart ps5-bridge"
	echo "  What it is doing right now:                   journalctl -u ps5-bridge -f"
else
	echo "  After changing them:                          stop ps5-bridge (Ctrl+C) and start it again"
fi
echo "  The keys and mouse mapping:                   $RUN_HOME/ps5_kbm_settings.toml"
echo "  This run's log:                               $LOG"
