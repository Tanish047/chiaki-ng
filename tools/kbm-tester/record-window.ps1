# Takes pictures of one window's place on the screen, several a second, until told to stop.
# Used to show a person what a test looked like. It photographs only the rectangle of the
# window whose handle it is given, never the rest of the screen.
#
#   record-window.ps1 -Handle 123456 -Out folder -StopFile path [-Seconds 60] [-EveryMs 150]
param(
    [Parameter(Mandatory = $true)][long]$Handle,
    [Parameter(Mandatory = $true)][string]$Out,
    [Parameter(Mandatory = $true)][string]$StopFile,
    [int]$Seconds = 60,
    [int]$EveryMs = 150
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class KbmRecorder
{
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out RECT rect);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
}
"@
[void][KbmRecorder]::SetProcessDPIAware()
New-Item -ItemType Directory -Force $Out | Out-Null
$window = [IntPtr]$Handle
$screenW = [KbmRecorder]::GetSystemMetrics(0)
$screenH = [KbmRecorder]::GetSystemMetrics(1)
$rect = New-Object KbmRecorder+RECT
$watch = [System.Diagnostics.Stopwatch]::StartNew()
$n = 0
while ($watch.Elapsed.TotalSeconds -lt $Seconds -and -not (Test-Path $StopFile) -and [KbmRecorder]::IsWindow($window)) {
    $started = $watch.ElapsedMilliseconds
    if ([KbmRecorder]::GetWindowRect($window, [ref]$rect)) {
        $left = [Math]::Max(0, $rect.Left); $top = [Math]::Max(0, $rect.Top)
        $right = [Math]::Min($screenW, $rect.Right); $bottom = [Math]::Min($screenH, $rect.Bottom)
        $w = $right - $left; $h = $bottom - $top
        if ($w -gt 50 -and $h -gt 50) {
            $bmp = New-Object System.Drawing.Bitmap $w, $h
            $g = [System.Drawing.Graphics]::FromImage($bmp)
            try {
                $g.CopyFromScreen($left, $top, 0, 0, $bmp.Size)
                $n++
                $bmp.Save((Join-Path $Out ("frame-{0:D4}-{1:D6}.jpg" -f $n, [int]$started)), [System.Drawing.Imaging.ImageFormat]::Jpeg)
            } catch { } finally { $g.Dispose(); $bmp.Dispose() }
        }
    }
    $left_ms = $EveryMs - ($watch.ElapsedMilliseconds - $started)
    if ($left_ms -gt 0) { Start-Sleep -Milliseconds $left_ms }
}
exit 0
