<#
.SYNOPSIS
    Runs the player's app on a phone (or the emulator) unattended for a while: its log in a file, screenshots, and a summary of what
    went wrong, as Run-Engine.ps1 does on the computer.

.DESCRIPTION
    The phone is on a USB cable with USB debugging on (Developer options; on Xiaomi also "Install via USB"). Installs the app made by
    Tools\Android\Build-App.ps1 when -Apk is given, starts it with the player's options, and waits until it ends by itself (--exit-after),
    or -Seconds after that.

.EXAMPLE
    .\Run-Android.ps1 -Apk ..\..\build\Android\arm64-v8a-Debug\app\MoravaPlayer.apk -Seconds 20 -Capture sample.png
.EXAMPLE
    .\Run-Android.ps1 -Scene Scenes/Level1.mscene -Seconds 30 -Extra "--quality Low --debug-overlay" -HomeEvery 10
#>
param(
    [string]$Apk,                  # installed first (none: the app that is there)
    [string]$Package = "com.dtrajko.moravaplayer",
    [string]$Scene,                # --scene: as it is called in the pack (Scenes/Level1.mscene)
    [int]$Seconds = 20,            # --exit-after: the time in the main loop, after the startup
    [string]$Capture,              # a screenshot of the phone, saved as this PNG three seconds before the end
    [int]$CaptureAfter = 0,        # seconds after the start instead
    [string]$CaptureLoading,       # a screenshot two seconds after the launch: the loading picture
    [int]$HomeEvery = 0,           # leaves the app for the phone's home screen after each such time, and comes back two seconds later
    [switch]$HomeWhileLoading,     # the same once, a second after the launch
    [switch]$FirstStart,           # without the compiled pipelines of the runs before, as right after the installation
    [switch]$Rotate,               # turns the picture a quarter every four seconds (an app built with -Orientation Both; the phone's own setting is put back at the end)
    [switch]$Flip,                 # from one side to the other every four seconds (landscape both times: another turn, the same size); as -Rotate
    [int]$StartTimeout = 120,      # seconds the start may take
    [string]$Log,                  # default: Output\Android.log
    [string]$Extra = ""            # further options of the player, as one text
)

$ErrorActionPreference = "Stop"
$output = Join-Path $PSScriptRoot "Output"
New-Item -ItemType Directory -Force $output | Out-Null
function Get-OutputPath([string]$path) { if ([System.IO.Path]::IsPathRooted($path)) { $path } else { Join-Path $output $path } }
$Log = Get-OutputPath $(if ($Log) { $Log } else { "Android.log" })

$sdk = @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, "$env:LOCALAPPDATA\Android\Sdk", "$HOME/Android/Sdk") | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
$adb = (Get-ChildItem (Join-Path $sdk "platform-tools") -Filter "adb*" | Where-Object { $_.BaseName -eq "adb" } | Select-Object -First 1).FullName
function Invoke-Adb([string[]]$arguments) { $ErrorActionPreference = "Continue"; (& $adb @arguments 2>&1 | ForEach-Object { "$_" }) }
function Get-AppProcess { "$(Invoke-Adb @("shell", "pidof", $Package))".Trim() }

if ("$(Invoke-Adb @("get-state"))" -notmatch "device") { throw "No phone: connect it, turn USB debugging on and allow this computer on its screen" }
if ($Apk)
{
    $result = "$(Invoke-Adb @("install", "-r", $Apk))"
    if ($result -notmatch "Success") { throw "Not installed: $result" }
}

$options = "--exit-after $Seconds"
if ($Scene) { $options = "--scene $Scene $options" }
if ($Extra) { $options += " $Extra" }
Invoke-Adb @("shell", "am", "force-stop", $Package) | Out-Null
if ($FirstStart) { Invoke-Adb @("shell", "run-as $Package rm -rf files/Resources/Cache") | Out-Null }
Invoke-Adb @("logcat", "-G", "8M") | Out-Null # (the phone's own buffer is short of room for a debug build's lines)
Invoke-Adb @("logcat", "-b", "all", "-c") | Out-Null
"Running on $(Invoke-Adb @("shell", "getprop", "ro.product.model")): $options"
$started = Get-Date
# (the quotes are for the phone's shell)
$component = "$Package/com.moravaengine.player.MoravaActivity"
$start = "$(Invoke-Adb @("shell", "am start -W -n $component --es args '$options'"))"
if ($start -match "Error") { throw $start }
$process = Get-AppProcess
# (the app turns the screen on for a test; a phone may still refuse, and without the screen there is no surface to draw into)
if ("$(Invoke-Adb @("shell", "dumpsys power | grep mWakefulness="))" -notmatch "Awake") { Write-Warning "The phone's screen is off: wake it, or the app waits" }

# Until the main loop runs, which --exit-after counts from
$loopStarted = $null
$userRotation = $null
if ($Rotate -or $Flip) { $userRotation = "$(Invoke-Adb @("shell", "cmd window user-rotation"))".Trim() } # ("free" or "lock 1")
$captured = $false
function Switch-Home
{
    Invoke-Adb @("shell", "am start -a android.intent.action.MAIN -c android.intent.category.HOME") | Out-Null
    Start-Sleep -Seconds 2
    Invoke-Adb @("shell", "am start -n $component") | Out-Null
}
function Save-Screen([string]$name)
{
    $file = Get-OutputPath $name
    Invoke-Adb @("shell", "screencap", "-p", "/data/local/tmp/morava.png") | Out-Null
    Invoke-Adb @("pull", "/data/local/tmp/morava.png", $file) | Out-Null
    Invoke-Adb @("shell", "rm", "/data/local/tmp/morava.png") | Out-Null
    "Captured: $file"
}
if ($CaptureLoading) { Start-Sleep -Seconds 1; Save-Screen $CaptureLoading }
if ($HomeWhileLoading) { Start-Sleep -Seconds 1; Switch-Home }
$lastHome = 0; $lastTurn = 0; $turn = 0
while ($process -and (Get-AppProcess) -eq $process)
{
    Start-Sleep -Milliseconds 700
    if (-not $loopStarted)
    {
        if ("$(Invoke-Adb @("shell", "logcat -d -s Morava | grep -m1 -E 'Playing scene|No scene to play|Closing after'"))".Trim()) { $loopStarted = Get-Date }
        elseif (((Get-Date) - $started).TotalSeconds -gt $StartTimeout) { Write-Warning "No first frame after $StartTimeout s"; break }
        else { continue }
    }
    $running = ((Get-Date) - $loopStarted).TotalSeconds
    $captureAt = if ($CaptureAfter -gt 0) { $CaptureAfter } else { [Math]::Max($Seconds - 3, 1) }
    if ($Capture -and -not $captured -and $running -ge $captureAt)
    {
        $captured = $true
        Save-Screen $Capture
    }
    if ($HomeEvery -gt 0 -and $running - $lastHome -ge $HomeEvery)
    {
        Switch-Home
        $lastHome = ((Get-Date) - $loopStarted).TotalSeconds
    }
    if (($Rotate -or $Flip) -and $running - $lastTurn -ge 4)
    {
        $turn = if ($Flip) { if ($turn -eq 1) { 3 } else { 1 } } else { ($turn + 1) % 4 }
        Invoke-Adb @("shell", "cmd window user-rotation lock $turn") | Out-Null
        $lastTurn = $running
    }
    if ($running -gt $Seconds + 30) { Write-Warning "It didn't end by itself"; break }
}
if ($userRotation) { Invoke-Adb @("shell", "cmd window user-rotation $userRotation") | Out-Null }
$elapsed = ((Get-Date) - $started).TotalSeconds

# The player's lines, and the system's about a crash
$lines = @(Invoke-Adb @("logcat", "-d", "-v", "time", "-s", "Morava"))
$silent = @(Invoke-Adb @("shell", "logcat -d -b events | grep am_anr | grep $Package"))
$crash = @(Invoke-Adb @("logcat", "-d", "-b", "crash") | Where-Object { $_ -notmatch "^-+ beginning" })
Set-Content -LiteralPath $Log -Value ($lines + $crash) -Encoding UTF8
if ($process -and (Get-AppProcess) -eq $process) { Invoke-Adb @("shell", "am", "force-stop", $Package) | Out-Null }

$ended = @($lines | Select-String "The player ended with (-?\d+)")
$validation = @($lines | Select-String "VulkanDebugCallback")
$problems = @($lines | Select-String -Pattern "Script error|self-test failed|could not be opened|could not be loaded|Could not load texture|Failed to load|doesn't exist|exception|contents may be lost|declared differently in its stages|not on the RHI|no RHI |VkResult|GPU lost| E/Morava")
"The app ran {0:N0} s, log: {1} ({2} lines)" -f $elapsed, $Log, $lines.Count
if ($crash.Count -gt 0) { "IT CRASHED:"; $crash | Select-Object -First 30 | ForEach-Object { "  $_" } }
elseif ($ended.Count -eq 0) { "IT DIDN'T END by itself" }
else { "Exit code: $($ended[-1].Matches[0].Groups[1].Value)" }
if ($silent.Count -gt 0) { "IT DIDN'T ANSWER THE SYSTEM for 5 seconds ('isn't responding'):"; $silent | ForEach-Object { "  $_" } }
"Vulkan validation messages: $($validation.Count)"
# (a message's text is in the lines after it)
$validation | Select-Object -First 5 | ForEach-Object { ($lines[($_.LineNumber - 1)..([Math]::Min($_.LineNumber + 2, $lines.Count - 1))] | ForEach-Object { "  $($_.Substring(0, [Math]::Min(600, $_.Length)))" }) }
"Problems: $($problems.Count)"
$problems | Select-Object -First 10 | ForEach-Object { "  $($_.Line)" }
$lines | Select-String -Pattern "First frames: frame 1 |Playing scene|RHI Vulkan: swapchain|Closing after|Frame stats|The last " | Select-Object -Last 12 | ForEach-Object { $_.Line }
$bad = $crash.Count -gt 0 -or $silent.Count -gt 0 -or $ended.Count -eq 0 -or $validation.Count -gt 0 -or $problems.Count -gt 0
exit $(if ($bad) { 1 } else { 0 })
