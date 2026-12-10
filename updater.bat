@echo off
setlocal EnableExtensions EnableDelayedExpansion
title Smash Soda Updater

set "PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
set "INSTALL_DIR=%~dp0"
if "%INSTALL_DIR:~-1%"=="\" set "INSTALL_DIR=%INSTALL_DIR:~0,-1%"
set "SELF=%~f0"
set "DOWNLOAD_URL=https://github.com/trybuchet/smash-soda/releases/latest/download/Smash_Soda-amd64.zip"
set "WORK_DIR=%TEMP%\SmashSodaUpdater-%RANDOM%-%RANDOM%"
set "ZIP_PATH=%WORK_DIR%\Smash_Soda-amd64.zip"
set "EXTRACT_DIR=%WORK_DIR%\extracted"

:: The install directory may be protected (for example, under Program Files).
net session >nul 2>&1
if errorlevel 1 (
  if not defined SS_ELEVATED (
    set "SS_ELEVATED=1"
    set "SS_SELF=%SELF%"
    "%PS%" -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath $env:SS_SELF -Verb RunAs"
    exit /b 0
  )
  echo ERROR: Smash Soda updater could not obtain administrator permissions.
  exit /b 1
)

echo.
echo ==========================================================
echo Smash Soda Updater
echo ==========================================================
echo Downloading the latest compiled Smash Soda release...
echo.

if exist "%WORK_DIR%" rmdir /s /q "%WORK_DIR%"
mkdir "%EXTRACT_DIR%" 2>nul
if not exist "%EXTRACT_DIR%" (
  echo ERROR: Could not create the temporary update directory.
  exit /b 1
)

set "SS_SELF=%SELF%"
set "SS_DOWNLOAD_URL=%DOWNLOAD_URL%"
set "SS_DOWNLOAD_DEST=%ZIP_PATH%"

:: Download with a byte-level progress bar rather than waiting silently.
"%PS%" -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop'; " ^
  "Add-Type -AssemblyName System.Net.Http; " ^
  "$client=New-Object System.Net.Http.HttpClient; " ^
  "$response=$client.GetAsync($env:SS_DOWNLOAD_URL,[System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult(); " ^
  "$response.EnsureSuccessStatusCode(); " ^
  "$total=$response.Content.Headers.ContentLength; " ^
  "$stream=$response.Content.ReadAsStreamAsync().GetAwaiter().GetResult(); " ^
  "$file=[System.IO.File]::Open($env:SS_DOWNLOAD_DEST,[System.IO.FileMode]::Create); " ^
  "$buffer=New-Object byte[] 1048576; $received=0L; " ^
  "try { while(($read=$stream.Read($buffer,0,$buffer.Length)) -gt 0) { " ^
  "  $file.Write($buffer,0,$read); $received += $read; " ^
  "  if($total) { $percent=[int](($received*100)/$total); $status=('{0:N1} MB / {1:N1} MB' -f ($received/1MB),($total/1MB)); Write-Progress -Activity 'Downloading Smash Soda' -Status $status -PercentComplete $percent } " ^
  "  else { Write-Progress -Activity 'Downloading Smash Soda' -Status ('{0:N1} MB' -f ($received/1MB)) } " ^
  "} } finally { $file.Dispose(); $stream.Dispose(); $response.Dispose(); $client.Dispose() } " ^
  "Write-Progress -Activity 'Downloading Smash Soda' -Completed"
if errorlevel 1 (
  echo.
  echo ERROR: Failed to download the latest Smash Soda release.
  rmdir /s /q "%WORK_DIR%" 2>nul
  exit /b 1
)

echo Extracting the update...
set "SS_EXTRACT_DIR=%EXTRACT_DIR%"
"%PS%" -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop'; Expand-Archive -LiteralPath $env:SS_DOWNLOAD_DEST -DestinationPath $env:SS_EXTRACT_DIR -Force"
if errorlevel 1 (
  echo ERROR: Failed to extract the Smash Soda release.
  rmdir /s /q "%WORK_DIR%" 2>nul
  exit /b 1
)

:: Validate the archive before touching the current installation.
"%PS%" -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop'; $exe=Get-ChildItem -LiteralPath $env:SS_EXTRACT_DIR -Filter 'SmashSoda.exe' -File -Recurse | Select-Object -First 1; if(-not $exe) { throw 'SmashSoda.exe was not found in the downloaded release.' }"
if errorlevel 1 (
  echo ERROR: The downloaded release does not contain SmashSoda.exe.
  rmdir /s /q "%WORK_DIR%" 2>nul
  exit /b 1
)

set "SS_INSTALL_DIR=%INSTALL_DIR%"
set "SS_WORK_DIR=%WORK_DIR%"

echo Update staged. Replacing the existing installation...
echo The updater will close, then Smash Soda will launch automatically.

:: Hand off replacement to PowerShell so the running updater.bat can be replaced
:: by the copy in the ZIP as well. The helper waits for this batch to exit.
start "" /b "%PS%" -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop'; $install=$env:SS_INSTALL_DIR; $stage=$env:SS_EXTRACT_DIR; $work=$env:SS_WORK_DIR; $self=$env:SS_SELF; " ^
  "$deadline=(Get-Date).AddSeconds(60); " ^
  "while(Test-Path -LiteralPath $self) { try { Remove-Item -LiteralPath $self -Force -ErrorAction Stop } catch { if((Get-Date) -ge $deadline) { throw }; Start-Sleep -Milliseconds 250 } }; " ^
  "$exe=Get-ChildItem -LiteralPath $stage -Filter 'SmashSoda.exe' -File -Recurse | Select-Object -First 1; if(-not $exe) { throw 'SmashSoda.exe was not found in the staged release.' }; $payload=$exe.DirectoryName; " ^
  "Get-ChildItem -LiteralPath $install -Force | Remove-Item -Recurse -Force; " ^
  "Copy-Item -Path (Join-Path $payload '*') -Destination $install -Recurse -Force; " ^
  "$game=Join-Path $install 'SmashSoda.exe'; if(-not (Test-Path -LiteralPath $game)) { throw 'SmashSoda.exe was not installed.' }; " ^
  "Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue; " ^
  "Start-Process -FilePath $game -WorkingDirectory $install"

exit /b 0
