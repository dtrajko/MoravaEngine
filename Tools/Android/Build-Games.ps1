<#
.SYNOPSIS
    Makes an Android app of each of the repository's games: Outpost, Racing and the Coin Collector (the Sample project), each with its own
    name, icon and saved data, so they are on a phone side by side.

.DESCRIPTION
    For each game the editor makes the pack (its textures in the format phones read), then Build-App.ps1 the app. The editor has to be
    built (-EditorConfig); what the apps need is in Build-App.ps1. Put one on a phone on a cable with
    Tools\Testing\Run-Android.ps1 -Apk <file> -Package <its package>, or copy the .apk to the phone and tap it there.

.EXAMPLE
    .\Build-Games.ps1
    .\Build-Games.ps1 -Games Racing -Output C:\Workspace\Temp\Racing_Phone
#>
param(
    [ValidateSet("Outpost", "Racing", "Sample")]
    [string[]]$Games = @("Outpost", "Racing", "Sample"),
    [string]$Output,                          # the folder for the .apk files (default: build\Android\games)
    [string]$Config = "Release",              # of the apps' native code
    [string]$EditorConfig = "RelWithDebInfo", # the editor that makes the packs: build\<configuration>
    [string]$Validation,                      # the folder with Vulkan's validation layer for the phone: into the apps (Build-App.ps1)
    [switch]$Shipping                         # not for debugging (Build-App.ps1)
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$editor = Join-Path $repo "build\$EditorConfig\MoravaEngine.exe"
if (-not (Test-Path $editor)) { throw "Not built: $editor" }
if (-not $Output) { $Output = Join-Path $repo "build\Android\games" }
New-Item -ItemType Directory -Force $Output | Out-Null
$Output = (Resolve-Path $Output).Path

$apps = @{
    Outpost = @{ Name = "Outpost"; Package = "com.dtrajko.outpost" }
    Racing = @{ Name = "Morava Racing"; Package = "com.dtrajko.racing" }
    Sample = @{ Name = "Coin Collector"; Package = "com.dtrajko.coincollector" }
}
foreach ($game in $Games)
{
    $app = $apps[$game]
    $pack = Join-Path $Output "$game-pack"
    $log = Join-Path $Output "$game-pack.log"
    $started = Get-Date
    # (the engine finds its resources from the repository's root)
    $run = Start-Process $editor -ArgumentList "--build-pack", "Projects\$game\$game.mproject", "--pack-output", "`"$pack`"", "--pack-platform", "android", "--background" `
        -WorkingDirectory $repo -RedirectStandardOutput $log -PassThru -Wait
    $packed = Get-Item (Join-Path $pack "Game.mpak") -ErrorAction SilentlyContinue
    if ($run.ExitCode -ne 0 -or -not $packed -or $packed.LastWriteTime -lt $started) { throw "No pack of $game ($($run.ExitCode)): see $log" }

    $options = @{ Pack = $packed.FullName; ScriptCore = Join-Path $repo "build\$EditorConfig"; Config = $Config; Package = $app.Package; Name = $app.Name
        Icon = Join-Path $repo "Projects\$game\Assets\Icon.png"; Output = Join-Path $Output "$($app.Name -replace ' ', '').apk"; Shipping = $Shipping }
    if ($Validation) { $options.Validation = $Validation }
    & (Join-Path $PSScriptRoot "Build-App.ps1") @options
}
