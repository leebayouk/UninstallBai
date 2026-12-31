param(
    [string]$Version = "",
    [string]$Notes = "",
    [string]$RepoName = "UninstallBai",
    [switch]$Private
)

$ErrorActionPreference = "Stop"

foreach ($tool in @("git", "cmake", "gh")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Write-Error "Missing required tool: $tool. Install it and re-run."
        exit 1
    }
}

if (-not $Version) {
    $Version = Read-Host "Enter release version (example: 1.2.0)"
}
$Version = $Version.Trim().TrimStart("v", "V")
if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    Write-Error "Version must be in X.Y.Z format (example: 1.2.0)."
    exit 1
}

if (-not $Notes) {
    $Notes = Read-Host "Enter release notes (press Enter for default)"
    if (-not $Notes) {
        $Notes = "UninstallBai v$Version release."
    }
}

gh auth status *> $null
if ($LASTEXITCODE -ne 0) {
    Write-Host "Logging into GitHub CLI..." -ForegroundColor Cyan
    gh auth login
    if ($LASTEXITCODE -ne 0) { exit 1 }
}

if (-not (Test-Path ".git")) {
    git init -b main
}

$remoteUrl = ""
try {
    $remoteUrl = (git remote get-url origin 2>$null).Trim()
} catch {
    $remoteUrl = ""
}

if (-not $remoteUrl) {
    $visibility = if ($Private) { "--private" } else { "--public" }
    Write-Host "Creating GitHub repository '$RepoName'..." -ForegroundColor Cyan
    git add .
    git commit -m "Initial commit"
    gh repo create $RepoName $visibility --source=. --remote=origin --push
    if ($LASTEXITCODE -ne 0) { exit 1 }
    $remoteUrl = (git remote get-url origin).Trim()
}

$githubRepo = ""
if ($remoteUrl -match 'github\.com[:/]([^/]+/[^/.]+?)(?:\.git)?$') {
    $githubRepo = $Matches[1]
} else {
    $ghUser = (gh api user -q ".login").Trim()
    $githubRepo = "$ghUser/$RepoName"
}

Write-Host "Configuring version $Version for $githubRepo..." -ForegroundColor Cyan
$parts = $Version.Split('.')
$maj = [int]$parts[0]
$min = [int]$parts[1]
$pat = [int]$parts[2]
$versionHeader = @"
#pragma once

#define UB_VER_MAJOR $maj
#define UB_VER_MINOR $min
#define UB_VER_PATCH $pat
#define UB_VER_STR   "$Version"

#ifdef __cplusplus
namespace ub {

inline constexpr const char* kAppVersion = UB_VER_STR;
inline constexpr const char* kGithubRepo = "$githubRepo";

} // namespace ub
#endif
"@
$utf8NoBom = New-Object System.Text.UTF8Encoding $false
[System.IO.File]::WriteAllText((Join-Path $PWD "src\version.hpp"), $versionHeader, $utf8NoBom)

Write-Host "Building UninstallBai v$Version (x64 Release)..." -ForegroundColor Cyan
cmake -S . -B build -A x64
if ($LASTEXITCODE -ne 0) { exit 1 }

cmake --build build --config Release
if ($LASTEXITCODE -ne 0) { exit 1 }

Write-Host "Running C++20 unit tests..." -ForegroundColor Cyan
ctest --test-dir build -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { exit 1 }

$exePath = "build\Release\UninstallBai.exe"
if (-not (Test-Path $exePath)) {
    Write-Error "Build succeeded but $exePath was not found."
    exit 1
}

$hash = (Get-FileHash -Path $exePath -Algorithm SHA256).Hash.ToLower()
$shaPath = "build\Release\UninstallBai.exe.sha256"
[System.IO.File]::WriteAllText((Join-Path $PWD $shaPath), "$hash  UninstallBai.exe`n", $utf8NoBom)

git add .
$status = git status --porcelain
if ($status) {
    git commit -m "Release v$Version"
}
git push origin HEAD

$tag = "v$Version"
$existingTag = git tag -l $tag
if (-not $existingTag) {
    git tag $tag
}
git push origin $tag

gh release view $tag *> $null
if ($LASTEXITCODE -eq 0) {
    Write-Host "Release $tag already exists. Updating release assets..." -ForegroundColor Yellow
    gh release upload $tag $exePath $shaPath --clobber
    if ($LASTEXITCODE -ne 0) { exit 1 }
} else {
    Write-Host "Publishing GitHub Release $tag..." -ForegroundColor Cyan
    gh release create $tag $exePath $shaPath --title "UninstallBai $tag" --notes $Notes
    if ($LASTEXITCODE -ne 0) { exit 1 }
}

Write-Host "Done! UninstallBai $tag is live on https://github.com/$githubRepo/releases/tag/$tag" -ForegroundColor Green
