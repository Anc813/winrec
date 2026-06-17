$ErrorActionPreference = "Stop"

$headerFile = "winrec.h"
$rcFile = "winrec.rc"

# Read winrec.h to find current version
$content = Get-Content $headerFile
$versionMatch = $content | Select-String -Pattern '#define WREC_VERSION L"(\d+)\.(\d+)\.(\d+)"'
if (-not $versionMatch) {
    Write-Host "Could not find WREC_VERSION in winrec.h" -ForegroundColor Red
    exit 1
}

$major = [int]$versionMatch.Matches[0].Groups[1].Value
$minor = [int]$versionMatch.Matches[0].Groups[2].Value
$patch = [int]$versionMatch.Matches[0].Groups[3].Value

# Bump patch version
$newPatch = $patch + 1
$newVersionStr = "$major.$minor.$newPatch"
$newVersionRcComma = "$major,$minor,$newPatch,0"
$newVersionRcDot = "$major.$minor.$newPatch.0"

Write-Host "=========================================" -ForegroundColor Cyan
Write-Host "Bumping version: $major.$minor.$patch -> $newVersionStr" -ForegroundColor Cyan
Write-Host "=========================================" -ForegroundColor Cyan

# Update winrec.h
$content = $content -replace '#define WREC_VERSION L"\d+\.\d+\.\d+"', "#define WREC_VERSION L`"$newVersionStr`""
Set-Content -Path $headerFile -Value $content

# Update winrec.rc
$rcContent = Get-Content $rcFile
$rcContent = $rcContent -replace 'FILEVERSION \d+,\d+,\d+,\d+', "FILEVERSION $newVersionRcComma"
$rcContent = $rcContent -replace 'PRODUCTVERSION \d+,\d+,\d+,\d+', "PRODUCTVERSION $newVersionRcComma"
$rcContent = $rcContent -replace 'VALUE "FileVersion", "\d+\.\d+\.\d+\.\d+"', "VALUE `"FileVersion`", `"$newVersionRcDot`""
$rcContent = $rcContent -replace 'VALUE "ProductVersion", "\d+\.\d+\.\d+\.\d+"', "VALUE `"ProductVersion`", `"$newVersionRcDot`""
Set-Content -Path $rcFile -Value $rcContent

Write-Host "Files updated successfully."

# Fix the 'nul' file error from git by adding it to .gitignore
$gitignore = ".gitignore"
if (Test-Path $gitignore) {
    $giContent = Get-Content $gitignore
    if ($giContent -notcontains "nul") {
        Add-Content -Path $gitignore -Value "nul"
    }
} else {
    Set-Content -Path $gitignore -Value "nul"
}

Write-Host "1. Adding changes to git..."
git add .

Write-Host "2. Committing changes..."
git commit -m "Release v$newVersionStr"

Write-Host "3. Creating tag v$newVersionStr..."
git tag "v$newVersionStr"

Write-Host "4. Pushing commits and tag to GitHub..."
git push
git push origin "v$newVersionStr"

Write-Host "=========================================" -ForegroundColor Green
Write-Host "Done!" -ForegroundColor Green
Write-Host "GitHub Actions is now building and releasing v$newVersionStr." -ForegroundColor Green
Write-Host "=========================================" -ForegroundColor Green
