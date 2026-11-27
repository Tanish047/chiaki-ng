# Check-only script for the build machines: runs a program's own automatic keyboard and mouse
# check (--kbm-check) with nothing on the search path but Windows' own folders, so that the
# folder the program is in has to bring every other file it needs.
#
#   run-check.ps1 -Program path\chiaki.exe [-MayFail]
param(
    [Parameter(Mandatory = $true)][string]$Program,
    [string]$Work = (Join-Path $env:RUNNER_TEMP 'kbm-check'),
    [switch]$MayFail
)
$ErrorActionPreference = 'Stop'
# A program that cannot find one of its files must end with an error code, not wait behind a
# message box that nobody is there to press. Programs started from here inherit this.
Add-Type -Namespace KbmCheck -Name Native -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint mode);'
[void][KbmCheck.Native]::SetErrorMode(0x8003)   # no critical-error, crash or missing-file boxes

$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
New-Item -ItemType Directory -Force $Work | Out-Null
$env:CHIAKI_KBM_SETTINGS = Join-Path $Work 'ps5_kbm_settings.toml'
$path = (Resolve-Path $Program).Path
$p = Start-Process -FilePath $path -ArgumentList '--kbm-check' -Wait -PassThru -RedirectStandardOutput "$Work\out.txt" -RedirectStandardError "$Work\err.txt"
Get-Content "$Work\out.txt"
Get-Content "$Work\err.txt"
$code = $p.ExitCode
Write-Host ("exit code {0} (0x{1:X8})" -f $code, [uint32]($code -band 0xFFFFFFFFL))
if ($code -eq -1073741515) { Write-Host "0xC0000135 is Windows' code for: a file this program needs was not found." }
if ($code -ne 0 -and -not $MayFail) { exit 1 }
exit 0
