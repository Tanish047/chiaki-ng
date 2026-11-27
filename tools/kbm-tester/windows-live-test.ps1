# Tries chiaki-ng's keyboard and mouse play on a person's own Windows PC and keeps pictures
# of it: the app's automatic check, real play on the test screen with clicks, keys and mouse
# movement sent through Windows (SendInput), the app's main window, and the settings screen.
#
# It is careful with a PC that has other things open: it closes nothing, minimises nothing,
# and sends a click or a key only while chiaki-ng's own window is the one in front. If it is
# not, the play part stops and says so.
#
#   windows-live-test.ps1 -Folder path\chiaki-ng-Win -Work a\new\empty\folder
param(
    [Parameter(Mandatory = $true)][string]$Folder,
    [Parameter(Mandatory = $true)][string]$Work,
    [switch]$SkipMainWindow
)
$ErrorActionPreference = 'Stop'
$exe = Join-Path (Resolve-Path $Folder).Path 'chiaki.exe'
$recorder = Join-Path $PSScriptRoot 'record-window.ps1'
New-Item -ItemType Directory -Force $Work | Out-Null
$Work = (Resolve-Path $Work).Path
$frames = Join-Path $Work 'frames'
New-Item -ItemType Directory -Force $frames | Out-Null
$env:CHIAKI_KBM_SETTINGS = Join-Path $Work 'ps5_kbm_settings.toml'
$log = Join-Path $Work 'ps5_kbm_test_log.txt'

Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class KbmLive
{
    [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT { public int dx; public int dy; public uint mouseData; public uint dwFlags; public uint time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Sequential)] public struct KEYBDINPUT { public ushort wVk; public ushort wScan; public uint dwFlags; public uint time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Explicit)] public struct InputUnion { [FieldOffset(0)] public MOUSEINPUT mi; [FieldOffset(0)] public KEYBDINPUT ki; }
    [StructLayout(LayoutKind.Sequential)] public struct INPUT { public uint type; public InputUnion u; }
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; }

    [DllImport("user32.dll", SetLastError = true)] static extern uint SendInput(uint count, INPUT[] inputs, int size);
    [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint type);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out RECT rect);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT point);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window, int how);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT point);
    [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr window, uint which);
    [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint mode);
    // Windows 11 24H2 and later: the touchpad's settings. Read only here, never written.
    [StructLayout(LayoutKind.Sequential)] public struct TOUCHPAD { public uint version; public uint maxContacts; public uint legacyFeatures; public uint about; public uint choices; public uint sensitivity; public uint cursorSpeed; public uint feedbackIntensity; public uint clickForce; public uint rightClickWidth; public uint rightClickHeight; }
    [DllImport("user32.dll")] static extern bool SystemParametersInfoW(uint action, uint param, ref TOUCHPAD data, uint winIni);
    /// "none" when Windows cannot say or there is no touchpad in use; otherwise the sensitivity
    /// level (0 = most sensitive: nothing held back after key presses) and whether a mouse is attached.
    public static string Touchpad()
    {
        TOUCHPAD t = new TOUCHPAD();
        t.version = 1;
        if (!SystemParametersInfoW(0x00AE, (uint)Marshal.SizeOf(typeof(TOUCHPAD)), ref t, 0)) return "unknown";
        if ((t.about & 1) == 0) return "none";
        return "level " + t.sensitivity + ((t.about & 4) != 0 ? ", mouse attached" : ", no mouse attached") + ((t.about & 16) != 0 ? "" : ", not active");
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr window, System.Text.StringBuilder text, int max);
    public static int Refused = 0;
    public static string Title(IntPtr window)
    {
        System.Text.StringBuilder text = new System.Text.StringBuilder(256);
        GetWindowText(window, text, 256);
        return text.ToString();
    }
    public static bool PointBelongsTo(int x, int y, IntPtr window)
    {
        POINT p; p.X = x; p.Y = y;
        IntPtr at = WindowFromPoint(p);
        return at != IntPtr.Zero && (at == window || GetAncestor(at, 2) == window);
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
        if (vk == 0x5B || vk == 0x5C) flags |= 1u;
        input.u.ki.dwFlags = flags;
        return Send(input);
    }
    public static bool Move(int dx, int dy)
    {
        INPUT input = new INPUT();
        input.type = 0;
        input.u.mi.dx = dx;
        input.u.mi.dy = dy;
        input.u.mi.dwFlags = 1;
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
[void][KbmLive]::SetProcessDPIAware()
[void][KbmLive]::SetErrorMode(0x8003)     # a program that cannot start ends with a code instead of waiting behind a message box

$VK_W = 0x57; $VK_A = 0x41; $VK_D = 0x44; $VK_X = 0x58; $VK_1 = 0x31; $VK_2 = 0x32; $VK_F10 = 0x79; $VK_LWIN = 0x5B; $VK_ESCAPE = 0x1B
$TOPMOST = [IntPtr](-1)

function Hold([int]$vk, [int]$ms) {
    [void][KbmLive]::Key($vk, $true)
    Start-Sleep -Milliseconds $ms
    [void][KbmLive]::Key($vk, $false)
    Start-Sleep -Milliseconds 250
}
function Click([int]$ms) {
    [void][KbmLive]::LeftButton($true); Start-Sleep -Milliseconds $ms; [void][KbmLive]::LeftButton($false)
}
function WaitForWindow($process, [int]$halfSeconds) {
    $handle = [IntPtr]::Zero
    for ($i = 0; $i -lt $halfSeconds -and $handle -eq [IntPtr]::Zero -and -not $process.HasExited; $i++) {
        Start-Sleep -Milliseconds 500
        $process.Refresh()
        $handle = $process.MainWindowHandle
    }
    return $handle
}
function Picture([IntPtr]$handle, [string]$path) {
    $r = New-Object KbmLive+RECT
    if (-not [KbmLive]::GetWindowRect($handle, [ref]$r)) { return $false }
    $left = [Math]::Max(0, $r.Left); $top = [Math]::Max(0, $r.Top)
    $right = [Math]::Min([KbmLive]::GetSystemMetrics(0), $r.Right); $bottom = [Math]::Min([KbmLive]::GetSystemMetrics(1), $r.Bottom)
    $w = $right - $left; $h = $bottom - $top
    if ($w -le 50 -or $h -le 50) { return $false }
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try { $g.CopyFromScreen($left, $top, 0, 0, $bmp.Size); $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png) } finally { $g.Dispose(); $bmp.Dispose() }
    return $true
}
function CloseGently($process) {
    if ($process -and -not $process.HasExited) {
        [void]$process.CloseMainWindow()
        if (-not $process.WaitForExit(10000)) { $process.Kill() }
    }
}

$os = Get-CimInstance Win32_OperatingSystem
Write-Host ("INFO  this PC: {0}, build {1}; graphics: {2}; screen {3} x {4}" -f $os.Caption, $os.BuildNumber, ((Get-CimInstance Win32_VideoController | ForEach-Object { $_.Name }) -join ', '), [KbmLive]::GetSystemMetrics(0), [KbmLive]::GetSystemMetrics(1))

# ---------------------------------------------------------------- 1. the app's own check
Write-Host ""
Write-Host "== 1. The app's automatic check, with nothing to lean on but Windows' own folders"
$oldPath = $env:PATH
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$check = Start-Process -FilePath $exe -ArgumentList '--kbm-check' -PassThru -RedirectStandardOutput "$Work\check-out.txt" -RedirectStandardError "$Work\check-err.txt"
$null = $check.Handle                     # without this, Windows PowerShell forgets the exit code
$env:PATH = $oldPath
if (-not $check.WaitForExit(90000)) { $check.Kill(); Write-Host "RESULT 1: the check did not finish in 90 seconds and was stopped"; exit 1 }
Get-Content "$Work\check-out.txt" | Select-Object -Last 2 | ForEach-Object { Write-Host $_ }
Write-Host ("exit code {0} (0x{1:X8})" -f $check.ExitCode, [uint32]($check.ExitCode -band 0xFFFFFFFFL))
if ($check.ExitCode -ne 0) {
    Get-Content "$Work\check-err.txt" | Select-Object -Last 15 | ForEach-Object { Write-Host $_ }
    Write-Host "RESULT 1: the app did not pass its own check on this PC; nothing further was tried"
    exit 1
}

# ---------------------------------------------------------------- 2. play on the test screen
Write-Host ""
Write-Host "== 2. Play on the test screen with real clicks, keys and mouse movement"
$stopFile = Join-Path $Work 'stop-recording.txt'
$process = $null; $rec = $null
$window = [IntPtr]::Zero
$stopped = ''
$stillInFront = $false; $startOpened = $false; $inFrontAtStart = $false
$touchpadBefore = [KbmLive]::Touchpad()
$touchpadPlaying = ''
$touchpadAfter = ''
$mouseBefore = New-Object KbmLive+POINT
[void][KbmLive]::GetCursorPos([ref]$mouseBefore)
$rect = New-Object KbmLive+RECT
try {
    $process = Start-Process -FilePath $exe -ArgumentList '--kbm-test' -PassThru
    $window = WaitForWindow $process 60
    if ($window -eq [IntPtr]::Zero) { throw "the test screen's window did not appear" }
    Start-Sleep -Milliseconds 1500
    $inFrontBefore = [KbmLive]::Title([KbmLive]::GetForegroundWindow())
    [void][KbmLive]::SetWindowPos($window, $TOPMOST, 0, 0, 0, 0, 0x3)      # above other windows; moves and resizes nothing
    [void][KbmLive]::ShowWindow($window, 9)
    [void][KbmLive]::SetForegroundWindow($window)
    Start-Sleep -Milliseconds 700
    [void][KbmLive]::GetWindowRect($window, [ref]$rect)
    $width = $rect.Right - $rect.Left; $height = $rect.Bottom - $rect.Top
    for ($try = 0; $try -lt 3 -and [KbmLive]::GetForegroundWindow() -ne $window; $try++) {
        # what a person would do: click the window's own title bar. Only if that point really is this window.
        $tx = $rect.Left + [int]($width * 0.35); $ty = $rect.Top + 14
        if (-not [KbmLive]::PointBelongsTo($tx, $ty, $window)) { break }
        [void][KbmLive]::SetCursorPos($tx, $ty)
        Start-Sleep -Milliseconds 300
        Click 80
        Start-Sleep -Milliseconds 900
    }
    $inFrontAtStart = [KbmLive]::GetForegroundWindow() -eq $window
    Write-Host ("INFO  test window at {0}, {1}, size {2} x {3}; in front before: '{4}'; test window in front now: {5}" -f $rect.Left, $rect.Top, $width, $height, $inFrontBefore, $inFrontAtStart)

    $rec = Start-Process -FilePath "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -WindowStyle Hidden -PassThru -ArgumentList @('-NoProfile', '-File', "`"$recorder`"", '-Handle', $window.ToInt64(), '-Out', "`"$frames`"", '-StopFile', "`"$stopFile`"", '-Seconds', '70')
    Start-Sleep -Milliseconds 2500                                         # the recorder needs a moment to start; the picture begins with the idle screen

    # Every step first makes sure the test window is still the one in front. If not, nothing more is sent.
    do {
        $cx = $rect.Left + [int]($width * 0.30); $cy = $rect.Top + [int]($height * 0.42)
        if (-not $inFrontAtStart -or -not [KbmLive]::PointBelongsTo($cx, $cy, $window)) { $stopped = 'before the first click: the test window was not in front'; break }
        [void][KbmLive]::SetCursorPos($cx, $cy)
        Start-Sleep -Milliseconds 400
        Click 80                                                           # captures the mouse and keyboard
        Start-Sleep -Milliseconds 1500
        if ([KbmLive]::GetForegroundWindow() -ne $window) { $stopped = 'after the capturing click'; break }
        $touchpadPlaying = [KbmLive]::Touchpad()

        Hold $VK_W 1000                                                    # walk forward
        for ($i = 0; $i -lt 70; $i++) { [void][KbmLive]::Move(9, 0); Start-Sleep -Milliseconds 10 }    # look right
        Start-Sleep -Milliseconds 400
        for ($i = 0; $i -lt 110; $i++) { [void][KbmLive]::Move(-9, 0); Start-Sleep -Milliseconds 10 }  # look left
        Start-Sleep -Milliseconds 400
        for ($i = 0; $i -lt 40; $i++) { [void][KbmLive]::Move(9, -2); Start-Sleep -Milliseconds 10 }   # back, and a little up
        Start-Sleep -Milliseconds 500
        if ([KbmLive]::GetForegroundWindow() -ne $window) { $stopped = 'after looking around'; break }

        Click 600                                                          # R2 fully pressed
        Start-Sleep -Milliseconds 350
        Click 150; Start-Sleep -Milliseconds 250; Click 150               # two quick shots
        Start-Sleep -Milliseconds 400
        [void][KbmLive]::Key($VK_X, $true); Start-Sleep -Milliseconds 200
        Click 600                                                          # R2 half way, with X held
        [void][KbmLive]::Key($VK_X, $false); Start-Sleep -Milliseconds 400
        if ([KbmLive]::GetForegroundWindow() -ne $window) { $stopped = 'after the triggers'; break }

        Hold $VK_1 60                                                      # touchpad swipe
        Start-Sleep -Milliseconds 500
        Hold $VK_2 60                                                      # and the other way
        Start-Sleep -Milliseconds 500

        # everything together, as a game is played: walk, look and fire held at the same moment
        [void][KbmLive]::Key($VK_W, $true); Start-Sleep -Milliseconds 400
        [KbmLive]::SweepWithButton(3, 0, 150, 250, 50, 2)       # 0.9 s of steady mouse movement, the button held for the middle 0.5 s
        Start-Sleep -Milliseconds 150
        Click 120; Start-Sleep -Milliseconds 150; Click 120               # two more shots, still walking
        Start-Sleep -Milliseconds 200
        [void][KbmLive]::Key($VK_W, $false); Start-Sleep -Milliseconds 500
        if ([KbmLive]::GetForegroundWindow() -ne $window) { $stopped = 'after walking, looking and firing together'; break }

        # A pressed against D: the stick goes to the middle. That press is shown as cancelled and
        # is not timed, not even when D is let go 0.4 s later and the stick does go left.
        [void][KbmLive]::Key($VK_D, $true); Start-Sleep -Milliseconds 250
        [void][KbmLive]::Key($VK_A, $true); Start-Sleep -Milliseconds 400
        [void][KbmLive]::Key($VK_D, $false); Start-Sleep -Milliseconds 250
        [void][KbmLive]::Key($VK_A, $false); Start-Sleep -Milliseconds 400
        if ([KbmLive]::GetForegroundWindow() -ne $window) { $stopped = 'after the press against its opposite'; break }

        Hold $VK_LWIN 80                                                   # must not open the Start menu while playing
        Start-Sleep -Milliseconds 1500
        $stillInFront = [KbmLive]::GetForegroundWindow() -eq $window
        if (-not $stillInFront) { $stopped = 'the Windows key took the front away while playing'; break }
        Hold $VK_W 700                                                     # and play carries on
        Hold $VK_F10 80                                                    # give the mouse back
        Start-Sleep -Milliseconds 1200
        $touchpadAfter = [KbmLive]::Touchpad()

        if ([KbmLive]::GetForegroundWindow() -ne $window) { $stopped = 'after F10'; break }
        Hold $VK_LWIN 80                                                   # for comparison, with the mouse free
        Start-Sleep -Milliseconds 1500
        $startOpened = [KbmLive]::GetForegroundWindow() -ne $window
        if ($startOpened) { Hold $VK_ESCAPE 60; Start-Sleep -Milliseconds 600 }
    } while ($false)
    Start-Sleep -Milliseconds 800
} catch {
    $stopped = "an error: $_"
} finally {
    Set-Content -Path $stopFile -Value 'stop'
    if ($process -and -not $process.HasExited) {
        # never leave the mouse held by a test window nobody is sitting at
        if ($window -ne [IntPtr]::Zero -and [KbmLive]::GetForegroundWindow() -eq $window -and ($stopped -ne '') -and ($stopped -notlike 'before the first click*')) { Hold $VK_F10 80 }
        CloseGently $process
    }
    if ($rec) { if (-not $rec.WaitForExit(8000)) { $rec.Kill() } }
    [void][KbmLive]::SetCursorPos($mouseBefore.X, $mouseBefore.Y)
}
if ($stopped) { Write-Host "INFO  the play part stopped early: $stopped" }
Write-Host ("INFO  pictures taken of the test window: {0}" -f @(Get-ChildItem $frames -Filter *.jpg).Count)

$failed = 0
function Check([string]$what, [bool]$ok) {
    if ($ok) { Write-Host "PASS  $what" } else { Write-Host "FAIL  $what"; $script:failed++ }
}
if (Test-Path $log) {
    $text = Get-Content $log -Raw
    $walks = ([regex]::Matches($text, 'console: left stick \(0, -32767\)')).Count
    $offs = ([regex]::Matches($text, 'Keyboard and mouse OFF')).Count
    $timed = [regex]::Matches($text, 'latency: "([^"]+)" was at the mock console ([0-9.]+) ms')
    $wPresses = @($timed | Where-Object { $_.Groups[1].Value -eq 'w' }).Count
    $times = @($timed | ForEach-Object { [double]::Parse($_.Groups[2].Value, [System.Globalization.CultureInfo]::InvariantCulture) })
    Check "the test window came to the front" $inFrontAtStart
    Check "a click captured the mouse and keyboard" ($text -match 'Keyboard and mouse ON')
    Check "the mouse is read from Windows itself (raw input), not in basic mode" ($text -match 'captured\. Mouse movement: read from the operating system')
    Check "W arrived at the mock console as left stick up" ($walks -ge 1)
    Check "mouse movement arrived as right stick to the right" ($text -match 'right stick \([1-9][0-9]*, ')
    Check "mouse movement arrived as right stick to the left" ($text -match 'right stick \(-[1-9][0-9]*, ')
    Check "the left mouse button arrived as R2 fully pressed" ($text -match 'console: R2 255')
    Check "X with the left mouse button arrived as R2 half pressed" ($text -match 'console: R2 128')
    Check "key 1 arrived as a touchpad swipe from the right" ($text -match 'console: touch [0-9]+ down at 1460, 540')
    Check "walking and firing were at the mock console at the same moment" ($text -match 'together at the console: [^\r\n]*R2 \+ left stick up')
    Check "walking, firing and looking, all three at the same moment" ($text -match 'together at the console: [^\r\n]*R2 \+ left stick up \+ right stick')
    Check "the Windows key while playing left the test window in front" $stillInFront
    Check "play carried on after the Windows key (the third W press arrived)" ($wPresses -ge 3)
    Check "nothing but F10 gave the mouse back (one OFF note)" ($offs -eq 1)
    Check "no packet was refused" (-not ($text -match 'console refused a packet'))
    if ($times.Count -gt 0) {
        $average = ($times | Measure-Object -Average).Average
        $slowest = ($times | Measure-Object -Maximum).Maximum
        Write-Host ("INFO  latency, from the program being handed a press to the mock console having it: {0} presses timed, average {1:F2} ms, slowest {2:F2} ms" -f $times.Count, $average, $slowest)
        Check "every press was timed, and at the mock console within a tenth of a second" ($times.Count -ge 8 -and $slowest -lt 100)
    } else {
        Check "every press was timed, and at the mock console within a tenth of a second" $false
    }
    Check "A pressed against D was left untimed, also after D was let go" (($text -match 'latency: "a" not timed') -and -not ($text -match 'latency: "a" was at the mock console'))
    # a laptop touchpad: Windows' protection against touches while typing must be off while playing, and back afterwards
    Write-Host ("INFO  touchpad before: {0}; while playing: {1}; after: {2}" -f $touchpadBefore, $touchpadPlaying, $touchpadAfter)
    if ($touchpadBefore -match '^level ([1-4]), no mouse attached$') {
        Check "Windows' touchpad protection was switched off while playing (level 0)" ($touchpadPlaying -match '^level 0,')
        Check "and Windows' touchpad level was put back afterwards" ($touchpadAfter -eq $touchpadBefore)
        $noted = (Get-ItemProperty 'HKCU:\Software\chiaki-ng-kbm' -ErrorAction SilentlyContinue).TouchpadSensitivityToPutBack
        Check "nothing is left noted for putting back" ($null -eq $noted)
    } else {
        Write-Host "INFO  no touchpad level to change on this PC (no touchpad in use, a mouse attached, most sensitive already, or Windows before 11 24H2)"
        Check "Windows' touchpad level is the same after the test" ($touchpadAfter -eq $touchpadBefore)
    }
    $lines = @($text -split "`r?`n" | Where-Object { $_ -match 'Touchpad:' })
    $lines | Select-Object -First 1 | ForEach-Object { Write-Host "LOG   $($_.Trim())" }
    Write-Host ("INFO  inputs Windows did not take: {0}" -f [KbmLive]::Refused)
    Write-Host ("INFO  with the mouse free, the Windows key " + $(if ($startOpened) { "opened the Start menu, as it should" } else { "did not change the window in front" }))
    $lines = @($text -split "`r?`n" | Where-Object { $_ -match 'system:|captured\.|Mouse movement' })
    $lines | Select-Object -First 4 | ForEach-Object { Write-Host "LOG   $($_.Trim())" }
} else {
    Write-Host "FAIL  the test screen wrote no log at $log"; $failed++
}
Write-Host "RESULT 2: $failed check(s) failed"

# ---------------------------------------------------------------- 3. the settings screen
Write-Host ""
Write-Host "== 3. The settings screen"
$settings = Start-Process -FilePath $exe -ArgumentList '--kbm-settings' -PassThru
$sw = WaitForWindow $settings 60
if ($sw -eq [IntPtr]::Zero) {
    Write-Host "RESULT 3: no settings window appeared"
    if (-not $settings.HasExited) { $settings.Kill() }
} else {
    [void][KbmLive]::SetWindowPos($sw, $TOPMOST, 0, 0, 0, 0, 0x13)        # above other windows, without taking the keyboard
    Start-Sleep -Milliseconds 1500
    $ok = Picture $sw (Join-Path $Work 'settings-screen.png')
    $settings.Refresh()
    Write-Host "RESULT 3: the settings screen opened, titled '$($settings.MainWindowTitle)'; picture taken: $ok"
    CloseGently $settings
}

# ---------------------------------------------------------------- 4. the main window
if (-not $SkipMainWindow) {
    Write-Host ""
    Write-Host "== 4. chiaki-ng's main window, started as a user would"
    $env:QT_FORCE_STDERR_LOGGING = '1'
    $main = Start-Process -FilePath $exe -PassThru -RedirectStandardOutput "$Work\main-out.txt" -RedirectStandardError "$Work\main-err.txt"
    $null = $main.Handle
    $mw = WaitForWindow $main 60
    if ($main.HasExited) {
        Write-Host ("RESULT 4: the app ended by itself with code {0} (0x{1:X8})" -f $main.ExitCode, [uint32]($main.ExitCode -band 0xFFFFFFFFL))
    } elseif ($mw -eq [IntPtr]::Zero) {
        Write-Host "RESULT 4: the app runs but showed no window in 30 seconds"
        $main.Kill()
    } else {
        [void][KbmLive]::SetWindowPos($mw, $TOPMOST, 0, 0, 0, 0, 0x13)
        Start-Sleep -Seconds 6
        $ok1 = Picture $mw (Join-Path $Work 'main-window-1.png')
        Start-Sleep -Seconds 5
        $ok2 = Picture $mw (Join-Path $Work 'main-window-2.png')
        $main.Refresh()
        $alive = -not $main.HasExited
        Write-Host "RESULT 4: main window titled '$($main.MainWindowTitle)'; still running after 11 seconds: $alive; pictures taken: $ok1, $ok2"
        CloseGently $main
    }
    Write-Host "--- what the app wrote (lines that say which graphics it used, or that something failed) ---"
    Get-Content "$Work\main-err.txt" -ErrorAction SilentlyContinue | Where-Object { $_ -match 'Vulkan|OpenGL|Failed|rror|renderer|GPU|device' } | Where-Object { $_ -notmatch '    VK_' } | Select-Object -First 25 | ForEach-Object { Write-Host $_ }
}

# ---------------------------------------------------------------- pack the pictures into one file
$ErrorActionPreference = 'Continue'
& "$env:SystemRoot\System32\tar.exe" -a -c -f (Join-Path $Work 'frames.zip') -C $Work frames
Write-Host ""
Write-Host "DONE"
exit 0
