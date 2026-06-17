@echo off
setlocal

set VERSION=%1

if "%VERSION%"=="" (
    echo Error: No version specified.
    echo Usage: do_release.bat v1.0.1
    exit /b 1
)

echo =========================================
echo Releasing version: %VERSION%
echo =========================================

echo 1. Adding changes to git...
git add .

echo 2. Committing changes...
git commit -m "Release %VERSION%"

echo 3. Creating tag %VERSION%...
git tag %VERSION%

echo 4. Pushing commits and tag to GitHub...
git push
git push origin %VERSION%

echo =========================================
echo Done! 
echo GitHub Actions is now building and releasing %VERSION%.
echo You can check the progress on the "Actions" tab in your GitHub repository.
echo =========================================
