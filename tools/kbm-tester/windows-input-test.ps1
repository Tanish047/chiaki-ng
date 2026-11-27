# Check-only script for the build machines: starts the tester on Windows and plays on it
# with real input (Windows' own SendInput), then reads the tester's log to see what the mock
# console received. It is the nearest thing to a person at the keyboard that a build machine
# can do, and it runs the parts no other test reaches: raw mouse input, the hold on the
# Windows key, and giving the mouse back.
#
#   windows-input-test.ps1 -Program path\chiaki-kbm-tester.exe -Work some\empty\folder
#   windows-input-test.ps1 -Program path\chiaki.exe -Arguments --kbm-test -Work some\empty\folder
param(
    [Parameter(Mandatory = $true)][string]$Program,
    [Parameter(Mandatory = $true)][string]$Work,
    [string]$Arguments = ''
)
$ErrorActionPreference = 'Stop'

New-Item -ItemType Directory -Force $Work | Out-Null
$env:CHIAKI_KBM_SETTINGS = Join-Path $Work 'ps5_kbm_settings.toml'
$log = Join-Path $Work 'ps5_kbm_test_log.txt'

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class KbmInputTest
{
    [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT { public int dx; public int dy; public uint mouseData; public uint dwFlags; public uint time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Sequential)] public struct KEYBDINPUT { public ushort wVk; public ushort wScan; public uint dwFlags; public uint time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Explicit)] public struct InputUnion { [FieldOffset(0)] public MOUSEINPUT mi; [FieldOffset(0)] public KEYBDINPUT ki; }
    [StructLayout(LayoutKind.Sequential)] public struct INPUT { public uint type; public InputUnion u; }
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    [DllImport("user32.dll", SetLastError = true)] static extern uint SendInput(uint count, INPUT[] inputs, int size);
    [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint type);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out RECT rect);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window, int how);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr window, System.Text.StringBuilder text, int max);
    public static int Refused = 0;      // inputs Windows did not take
    public static string Title(IntPtr window)
    {
        System.Text.StringBuilder text = new System.Text.StringBuilder(256);
        GetWindowText(window, text, 256);
        return text.ToString();
    }

    static bool Send(INPUT input)
    {
        bool taken = SendInput(1, new INPUT[] { input }, Marshal.SizeOf(typeof(INPUT))) == 1;
        if (!taken) Refused++;
        return taken;
    }
    public static bool Key(ushort vk, bool down)
    {
        INPUT input = new INPUT();
        input.type = 1;
        input.u.ki.wVk = vk;
        input.u.ki.wScan = (ushort)MapVirtualKey(vk, 0);
        uint flags = down ? 0u : 2u;
        if (vk == 0x5B || vk == 0x5C) flags |= 1u;   // the Windows keys are extended keys
        input.u.ki.dwFlags = flags;
        return Send(input);
    }
    public static bool Move(int dx, int dy)
    {
        INPUT input = new INPUT();
        input.type = 0;
        input.u.mi.dx = dx;
        input.u.mi.dy = dy;
        input.u.mi.dwFlags = 1;                      // relative movement
        return Send(input);
    }
    // Moves the mouse the way a real one does: many small steps two thousandths of a second
    // apart, timed by a stopwatch. A sleep on Windows can last 16 ms, which is as long as the
    // aim waits before it centres the stick, so slept steps look like a mouse that keeps stopping.
    public static void Sweep(int dx, int dy, int steps, double everyMs)
    {
        System.Diagnostics.Stopwatch watch = System.Diagnostics.Stopwatch.StartNew();
        for (int i = 0; i < steps; i++)
        {
            Move(dx, dy);
            double until = (i + 1) * everyMs;
            while (watch.Elapsed.TotalMilliseconds < until) System.Threading.Thread.SpinWait(50);
        }
    }
    // The same, with the left button pressed part of the way through and let go later, and no
    // pause in the movement around the press: the mouse is moving at the moment of the click.
    public static void SweepWithButton(int dx, int dy, int before, int held, int after, double everyMs)
    {
        System.Diagnostics.Stopwatch watch = System.Diagnostics.Stopwatch.StartNew();
        int steps = before + held + after;
        for (int i = 0; i < steps; i++)
        {
            if (i == before) LeftButton(true);
            if (i == before + held) LeftButton(false);
            Move(dx, dy);
            double until = (i + 1) * everyMs;
            while (watch.Elapsed.TotalMilliseconds < until) System.Threading.Thread.SpinWait(50);
        }
        if (after == 0) LeftButton(false);
    }
    public static bool LeftButton(bool down)
    {
        INPUT input = new INPUT();
        input.type = 0;
        input.u.mi.dwFlags = down ? 2u : 4u;
        return Send(input);
    }
}
"@

function Hold([int]$vk, [int]$ms) {
    [void][KbmInputTest]::Key($vk, $true)
    Start-Sleep -Milliseconds $ms
    [void][KbmInputTest]::Key($vk, $false)
    Start-Sleep -Milliseconds 250
}

$VK_W = 0x57; $VK_A = 0x41; $VK_D = 0x44; $VK_X = 0x58; $VK_1 = 0x31; $VK_F10 = 0x79; $VK_LWIN = 0x5B; $VK_ESCAPE = 0x1B

if ($Arguments) {
    $process = Start-Process -FilePath (Resolve-Path $Program).Path -ArgumentList $Arguments -PassThru
} else {
    $process = Start-Process -FilePath (Resolve-Path $Program).Path -PassThru
}
$window = [IntPtr]::Zero
for ($i = 0; $i -lt 60 -and $window -eq [IntPtr]::Zero -and -not $process.HasExited; $i++) {
    Start-Sleep -Milliseconds 500
    $process.Refresh()
    $window = $process.MainWindowHandle
}
if ($window -eq [IntPtr]::Zero) {
    Write-Host "RESULT: the tester's window did not appear. This machine may have no desktop to show one on."
    if (-not $process.HasExited) { $process.Kill() }
    exit 1
}
Start-Sleep -Milliseconds 1500
# A build machine can have a window of its own sitting in front (one of them shows a
# "Microsoft account" window). Whatever is there is noted, everything is minimised, and the
# tester is kept above other windows for the length of this test.
$blocker = [KbmInputTest]::GetForegroundWindow()
$inTheWay = [KbmInputTest]::Title($blocker)
$inTheWayOwner = ''
if ($blocker -ne [IntPtr]::Zero -and $blocker -ne $window) {
    $ownerId = [uint32]0
    [void][KbmInputTest]::GetWindowThreadProcessId($blocker, [ref]$ownerId)
    $owner = Get-Process -Id $ownerId -ErrorAction SilentlyContinue
    if ($owner) { $inTheWayOwner = $owner.ProcessName }
    # Only on GitHub's own throw-away build machines, never on somebody's PC: a window that
    # is not ours and has a title is asked to close, and its program is ended if it stays.
    $keep = @('explorer', 'pwsh', 'powershell', 'conhost', 'cmd', 'WindowsTerminal', 'OpenConsole', 'Runner.Worker', 'Runner.Listener', 'csrss', 'winlogon', 'dwm', 'System', 'Idle')
    if ($env:GITHUB_ACTIONS -eq 'true' -and $inTheWay -and $owner -and $ownerId -ne $process.Id -and ($keep -notcontains $owner.ProcessName)) {
        [void][KbmInputTest]::PostMessage($blocker, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)   # WM_CLOSE
        Start-Sleep -Milliseconds 1500
        if ([KbmInputTest]::GetForegroundWindow() -eq $blocker) {
            try { Stop-Process -Id $ownerId -Force -ErrorAction Stop; $inTheWayOwner += ', ended' } catch { $inTheWayOwner += ', could not be ended' }
            Start-Sleep -Milliseconds 1500
        } else {
            $inTheWayOwner += ', closed'
        }
    }
}
try { (New-Object -ComObject Shell.Application).MinimizeAll() } catch { }
Start-Sleep -Milliseconds 800
[void][KbmInputTest]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x3)
# Windows lets a program bring a window to the front only in some situations. A tap on Alt
# is the usual way to be allowed to; minimising and restoring is the second try.
Hold 0x12 40
[void][KbmInputTest]::ShowWindow($window, 9)
[void][KbmInputTest]::SetForegroundWindow($window)
Start-Sleep -Milliseconds 700
if ([KbmInputTest]::GetForegroundWindow() -ne $window) {
    [void][KbmInputTest]::ShowWindow($window, 6)
    Start-Sleep -Milliseconds 400
    [void][KbmInputTest]::ShowWindow($window, 9)
    [void][KbmInputTest]::SetForegroundWindow($window)
    Start-Sleep -Milliseconds 700
}
# Still not in front (a search panel or a menu can open when another window closes): do what
# a person would do, up to five times. Escape closes the panel, and a click on the tester's
# own title bar brings the tester forward without starting play.
$rect = New-Object KbmInputTest+RECT
$tries = 0
for (; $tries -lt 5 -and [KbmInputTest]::GetForegroundWindow() -ne $window; $tries++) {
    Hold $VK_ESCAPE 40
    Start-Sleep -Milliseconds 500
    [void][KbmInputTest]::ShowWindow($window, 9)
    [void][KbmInputTest]::SetForegroundWindow($window)
    Start-Sleep -Milliseconds 500
    if ([KbmInputTest]::GetForegroundWindow() -ne $window) {
        [void][KbmInputTest]::GetWindowRect($window, [ref]$rect)
        [void][KbmInputTest]::SetCursorPos($rect.Left + 200, $rect.Top + 12)
        Start-Sleep -Milliseconds 300
        [void][KbmInputTest]::LeftButton($true); Start-Sleep -Milliseconds 80; [void][KbmInputTest]::LeftButton($false)
        Start-Sleep -Milliseconds 900
    }
}
$front = [KbmInputTest]::GetForegroundWindow()
$inFront = $front -eq $window

# click inside the practice range: this captures the mouse and keyboard
[void][KbmInputTest]::GetWindowRect($window, [ref]$rect)
[void][KbmInputTest]::SetCursorPos($rect.Left + 300, $rect.Top + 300)
Start-Sleep -Milliseconds 300
[void][KbmInputTest]::LeftButton($true); Start-Sleep -Milliseconds 80; [void][KbmInputTest]::LeftButton($false)
Start-Sleep -Milliseconds 1500

Hold $VK_W 600                                          # walk: left stick up
for ($i = 0; $i -lt 60; $i++) { [void][KbmInputTest]::Move(10, 0); Start-Sleep -Milliseconds 10 }   # look right
Start-Sleep -Milliseconds 400
[void][KbmInputTest]::LeftButton($true); Start-Sleep -Milliseconds 600; [void][KbmInputTest]::LeftButton($false)   # R2 fully
Start-Sleep -Milliseconds 300
[void][KbmInputTest]::Key($VK_X, $true); Start-Sleep -Milliseconds 150
[void][KbmInputTest]::LeftButton($true); Start-Sleep -Milliseconds 500; [void][KbmInputTest]::LeftButton($false)   # R2 half way
[void][KbmInputTest]::Key($VK_X, $false); Start-Sleep -Milliseconds 300
Hold $VK_1 60                                           # touchpad swipe left
Start-Sleep -Milliseconds 500

# A build machine can put a window of its own in front in the middle of the test (a search
# panel, a sign-in window). That releases the mouse, as it should, and the steps after it
# would then be sent to nothing. It is noted every time. On GitHub's own machines the tester
# is then brought back and captured again, so that the remaining steps can still be tried.
$taken = @()
function CaptureLost {
    try {
        $stream = [System.IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
        $reader = New-Object System.IO.StreamReader($stream)
        $soFar = $reader.ReadToEnd()
        $reader.Dispose(); $stream.Dispose()
    } catch { return $false }
    return ([regex]::Matches($soFar, 'Keyboard and mouse OFF')).Count -ge ([regex]::Matches($soFar, 'Keyboard and mouse ON')).Count
}
function KeepPlaying([string]$when) {
    if (-not (CaptureLost)) { return }
    $place = New-Object KbmInputTest+RECT
    $now = [KbmInputTest]::GetForegroundWindow()
    $id = [uint32]0
    [void][KbmInputTest]::GetWindowThreadProcessId($now, [ref]$id)
    $who = Get-Process -Id $id -ErrorAction SilentlyContinue
    $script:taken += ("{0}, in front then: '{1}' ({2})" -f $when, [KbmInputTest]::Title($now), $(if ($who) { $who.ProcessName } else { 'unknown' }))
    if ($env:GITHUB_ACTIONS -ne 'true') { return }
    for ($i = 0; $i -lt 5 -and [KbmInputTest]::GetForegroundWindow() -ne $window; $i++) {
        Hold $VK_ESCAPE 40
        Start-Sleep -Milliseconds 500
        [void][KbmInputTest]::ShowWindow($window, 9)
        [void][KbmInputTest]::SetForegroundWindow($window)
        Start-Sleep -Milliseconds 500
        if ([KbmInputTest]::GetForegroundWindow() -ne $window) {
            [void][KbmInputTest]::GetWindowRect($window, [ref]$place)
            [void][KbmInputTest]::SetCursorPos($place.Left + 200, $place.Top + 12)
            Start-Sleep -Milliseconds 300
            [void][KbmInputTest]::LeftButton($true); Start-Sleep -Milliseconds 80; [void][KbmInputTest]::LeftButton($false)
            Start-Sleep -Milliseconds 900
        }
    }
    if ([KbmInputTest]::GetForegroundWindow() -eq $window) {
        [void][KbmInputTest]::GetWindowRect($window, [ref]$place)
        [void][KbmInputTest]::SetCursorPos($place.Left + 300, $place.Top + 300)
        Start-Sleep -Milliseconds 300
        [void][KbmInputTest]::LeftButton($true); Start-Sleep -Milliseconds 80; [void][KbmInputTest]::LeftButton($false)   # captures again
        Start-Sleep -Milliseconds 1500
    }
}

# everything together, as a game is played: walk, look and fire held at the same moment
KeepPlaying 'before walking, looking and firing together'
[void][KbmInputTest]::Key($VK_W, $true); Start-Sleep -Milliseconds 300
[KbmInputTest]::SweepWithButton(3, 0, 150, 200, 50, 2)  # 0.8 s of steady mouse movement, the button held for the middle 0.4 s
Start-Sleep -Milliseconds 200
[void][KbmInputTest]::Key($VK_W, $false); Start-Sleep -Milliseconds 500

# A pressed against D: the stick goes to the middle. That press is shown as cancelled and is
# not timed, not even when D is let go 0.4 s later and the stick does go left.
KeepPlaying 'before the press against its opposite'
[void][KbmInputTest]::Key($VK_D, $true); Start-Sleep -Milliseconds 250
[void][KbmInputTest]::Key($VK_A, $true); Start-Sleep -Milliseconds 400
[void][KbmInputTest]::Key($VK_D, $false); Start-Sleep -Milliseconds 250
[void][KbmInputTest]::Key($VK_A, $false); Start-Sleep -Milliseconds 400

# the Windows key while playing: it must not open the Start menu or take the window out of front
KeepPlaying 'before the Windows key'
Hold $VK_LWIN 80
Start-Sleep -Milliseconds 1500
$stillInFront = [KbmInputTest]::GetForegroundWindow() -eq $window
Hold $VK_W 500                                          # and play carries on
Hold $VK_F10 80                                         # give the mouse back
Start-Sleep -Milliseconds 800

# for comparison, the Windows key with the mouse free: Windows may open the Start menu now
Hold $VK_LWIN 80
Start-Sleep -Milliseconds 1500
$startOpened = [KbmInputTest]::GetForegroundWindow() -ne $window
if ($startOpened) { Hold $VK_ESCAPE 60 }

[void]$process.CloseMainWindow()
if (-not $process.WaitForExit(10000)) { $process.Kill() }
Start-Sleep -Milliseconds 500

if (-not (Test-Path $log)) {
    Write-Host "RESULT: the tester wrote no log file at $log"
    exit 1
}
$text = Get-Content $log -Raw
Write-Host "---------------- the tester's own log ----------------"
Write-Host $text
Write-Host "------------------------------------------------------"

Write-Host ("INFO  this machine: screen {0} x {1}, session {2}, interactive: {3}" -f [KbmInputTest]::GetSystemMetrics(0), [KbmInputTest]::GetSystemMetrics(1), [System.Diagnostics.Process]::GetCurrentProcess().SessionId, [Environment]::UserInteractive)
Write-Host ("INFO  tester window at {0}, {1} to {2}, {3}; in front when the test began: '{4}' ({5}); in front before the click: '{6}' (extra tries: {7})" -f $rect.Left, $rect.Top, $rect.Right, $rect.Bottom, $inTheWay, $inTheWayOwner, [KbmInputTest]::Title($front), $tries)
Write-Host ("INFO  inputs Windows did not take: {0}" -f [KbmInputTest]::Refused)
$failed = 0
function Check([string]$what, [bool]$ok) {
    if ($ok) { Write-Host "PASS  $what" } else { Write-Host "FAIL  $what"; $script:failed++ }
}
$walks = ([regex]::Matches($text, 'console: left stick \(0, -32767\)')).Count
$offs = ([regex]::Matches($text, 'Keyboard and mouse OFF')).Count
# one "latency" line for every press that reached the mock console
$timed = [regex]::Matches($text, 'latency: "([^"]+)" was at the mock console ([0-9.]+) ms')
$wPresses = @($timed | Where-Object { $_.Groups[1].Value -eq 'w' }).Count
$times = @($timed | ForEach-Object { [double]::Parse($_.Groups[2].Value, [System.Globalization.CultureInfo]::InvariantCulture) })
Check "the tester's window came to the front" $inFront
Check "a click captured the mouse and keyboard" ($text -match 'Keyboard and mouse ON')
Check "the mouse is read from Windows itself (raw input), not in basic mode" ($text -match 'captured\. Mouse movement: read from the operating system')
Check "W arrived at the mock console as left stick up" ($walks -ge 1)
Check "mouse movement arrived as right stick to the right" ($text -match 'right stick \([1-9][0-9]*, ')
Check "the left mouse button arrived as R2 fully pressed" ($text -match 'console: R2 255')
Check "X with the left mouse button arrived as R2 half pressed" ($text -match 'console: R2 128')
Check "key 1 arrived as a touchpad swipe from the right" ($text -match 'console: touch [0-9]+ down at 1460, 540')
Check "walking and firing were at the mock console at the same moment" ($text -match 'together at the console: [^\r\n]*R2 \+ left stick up')
Check "walking, firing and looking, all three at the same moment" ($text -match 'together at the console: [^\r\n]*R2 \+ left stick up \+ right stick')
Check "the Windows key while playing left the tester in front" $stillInFront
Check "play carried on after the Windows key (the third W press arrived)" ($wPresses -ge 3)
foreach ($one in $taken) { Write-Host "INFO  the mouse was given back in the middle of the test, and not by the tester's own doing: $one" }
if ($taken.Count -eq 0) {
    Check "nothing but F10 gave the mouse back (one OFF note)" ($offs -eq 1)
} else {
    Check ("nothing but F10 and the {0} time(s) another window came to the front gave the mouse back" -f $taken.Count) ($offs -eq 1 + $taken.Count)
}
Check "no packet was refused" (-not ($text -match 'console refused a packet'))
if ($times.Count -gt 0) {
    $average = ($times | Measure-Object -Average).Average
    $slowest = ($times | Measure-Object -Maximum).Maximum
    Write-Host ("INFO  latency, from the program being handed a press to the mock console having it: {0} presses timed, average {1:F2} ms, slowest {2:F2} ms" -f $times.Count, $average, $slowest)
    Check "every press was timed, and at the mock console within a tenth of a second" ($times.Count -ge 6 -and $slowest -lt 100)
} else {
    Check "every press was timed, and at the mock console within a tenth of a second" $false
}
Check "A pressed against D was left untimed, also after D was let go" (($text -match 'latency: "a" not timed') -and -not ($text -match 'latency: "a" was at the mock console'))
Write-Host ("INFO  with the mouse free, the Windows key " + $(if ($startOpened) { "took the front away from the tester, as it should (Start menu)" } else { "did not change the window in front on this machine, so the Windows-key check above proves little here" }))
Write-Host "RESULT: $failed check(s) failed"
if ($failed -ne 0) { exit 1 }
exit 0
