# Check-only script for the build machines: fetches what a build recipe made for the commit
# at the head of a branch, through GitHub's own interface, and prints a fingerprint of every
# file so that the files that are checked can be told from any others.
#
#   fetch-build.ps1 -Branch kbm-full -Workflow build-msys2.yml -Artifacts name1,name2 -Out folder
param(
    [Parameter(Mandatory = $true)][string]$Branch,
    [Parameter(Mandatory = $true)][string]$Workflow,
    [Parameter(Mandatory = $true)][string[]]$Artifacts,
    [Parameter(Mandatory = $true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$headers = @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = 'application/vnd.github+json'; 'X-GitHub-Api-Version' = '2022-11-28' }
$api = "https://api.github.com/repos/$env:GITHUB_REPOSITORY"

$sha = (Invoke-RestMethod -Headers $headers -Uri "$api/branches/$Branch").commit.sha
$runs = @((Invoke-RestMethod -Headers $headers -Uri "$api/actions/workflows/$Workflow/runs?head_sha=$sha&status=success&per_page=1").workflow_runs)
if ($runs.Count -eq 0) {
    Write-Host "There is no finished build by $Workflow for commit $sha (branch $Branch) yet."
    exit 1
}
$run = $runs[0]
Write-Host "Branch $Branch is at commit $sha. Its build: run $($run.id), $($run.html_url)"

$list = @((Invoke-RestMethod -Headers $headers -Uri "$api/actions/runs/$($run.id)/artifacts?per_page=100").artifacts)
New-Item -ItemType Directory -Force $Out | Out-Null
$root = (Resolve-Path $Out).Path
foreach ($name in $Artifacts) {
    $artifact = $list | Where-Object { $_.name -eq $name } | Select-Object -First 1
    if (-not $artifact) {
        Write-Host "That build has nothing named '$name'. It has: $(($list | ForEach-Object { $_.name }) -join ', ')"
        exit 1
    }
    $zip = Join-Path $root "download.zip"
    Invoke-WebRequest -Headers $headers -Uri $artifact.archive_download_url -OutFile $zip
    Expand-Archive -Path $zip -DestinationPath (Join-Path $root $name) -Force
    Remove-Item $zip
}
Get-ChildItem -Recurse -File $root | ForEach-Object {
    '{0}  {1,11}  {2}' -f (Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower(), $_.Length, $_.FullName.Substring($root.Length + 1)
}
exit 0
