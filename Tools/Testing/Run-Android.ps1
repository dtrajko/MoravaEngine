<#
.SYNOPSIS
    Runs the player's app on a phone (or the emulator) unattended for a while: its log in a file, screenshots, and a summary of what
    went wrong, as Run-Engine.ps1 does on the computer.

.DESCRIPTION
    The phone is on a USB cable with USB debugging on (Developer options; on Xiaomi also "Install via USB"). Installs the app made by
    Tools\Android\Build-App.ps1 when -Apk is given, starts it with the player's options, and waits until it ends by itself (--exit-after),
    or -Seconds after that.

    The emulator (an app built with -Abi x86_64) is no replacement so far: it starts the scripts, but its Vulkan driver crashes while the
    renderer loads (tried with the Android 16 image, January 2027).

.EXAMPLE
    .\Run-Android.ps1 -Apk ..\..\build\Android\arm64-v8a-Debug\app\MoravaPlayer.apk -Seconds 20 -Capture sample.png
.EXAMPLE
    .\Run-Android.ps1 -Scene Scenes/Level1.mscene -Seconds 30 -Extra "--quality Low --debug-overlay" -HomeEvery 10
.EXAMPLE
    .\Run-Android.ps1 -Scene Scenes/Level1.mscene -Seconds 20 -Gamepad "3:LeftY=-1 6:LeftY=0 8:Start"
.EXAMPLE
    .\Run-Android.ps1 -Scene Scenes/Touch.mscene -Seconds 20 -Touch "2:0.25,0.89 4:0.45,0.89>0.6,0.89 6:0.3,0.4>0.7,0.4+0.3,0.6>0.7,0.6 9:Back"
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
    [string]$Gamepad,              # plays on a controller that isn't there, which the phone takes for an Xbox one: "<seconds after the start>:<control>" for a
                                   # button (A, B, X, Y, LeftBumper, RightBumper, Back, Start, LeftThumb, RightThumb; pressed for 0.1 s), or "...:<axis>=<value>" (LeftX,
                                   # LeftY, RightX, RightY, DPadX, DPadY: -1 to 1, up and left are negative; LeftTrigger, RightTrigger: 0 to 1), with spaces between them
    [string]$Touch,                # fingers that aren't there, on a screen of their own: "<seconds after the start>:<x>,<y>" for a tap (0.1 s), "...:<x>,<y>><x>,<y>" for a
                                   # finger that moves for a second, two of them at once with a + between; x and y from 0 to 1, from the picture's top-left corner.
                                   # "...:Back" for the Back button. In the order of their times, and one after the other.
                                   # Or fingers that stay: "<seconds>:<a to e>=<x>,<y>" puts the finger of that letter down or moves it there (in <s> seconds
                                   # with ~<s> after it), "...:<letter>=up" lifts it: "3:a=0.9,0.8 5:b=0.2,0.7 5.5:b=0.3,0.7~0.5 9:b=up 12:a=up"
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

if ("$(Invoke-Adb @("get-state"))".Trim() -ne "device") { throw "No phone: connect it, turn USB debugging on and allow this computer on its screen" }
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
# The controller: a file for the system's own tool uinput, which makes the device and lets it go at the end
$gamepadFile = $null
if ($Gamepad)
{
    $buttons = @{ A = 304; B = 305; X = 307; Y = 308; LeftBumper = 310; RightBumper = 311; Back = 314; Start = 315; LeftThumb = 317; RightThumb = 318 } # (Linux's numbers)
    $axes = @{ LeftX = 0, 32767; LeftY = 1, 32767; LeftTrigger = 2, 1023; RightX = 3, 32767; RightY = 4, 32767; RightTrigger = 5, 1023; DPadX = 16, 1; DPadY = 17, 1 }
    $info = $axes.Keys | ForEach-Object {
        $low = if ($_ -like "*Trigger") { 0 } else { -$axes[$_][1] }
        '{{"code":{0},"info":{{"value":0,"minimum":{1},"maximum":{2},"fuzz":0,"flat":0,"resolution":0}}}}' -f $axes[$_][0], $low, $axes[$_][1]
    }
    $steps = @('{{"id":1,"command":"register","name":"Morava test gamepad","vid":1118,"pid":654,"bus":"usb","configuration":[{{"type":100,"data":[1,3]}},{{"type":101,"data":[{0}]}},{{"type":103,"data":[{1}]}}],"abs_info":[{2}]}}' -f
        ($buttons.Values -join ","), (($axes.Values | ForEach-Object { $_[0] }) -join ","), ($info -join ","))
    $now = 0
    foreach ($step in $Gamepad -split "\s+" | Where-Object { $_ })
    {
        if ($step -notmatch "^([0-9.]+):([A-Za-z]+)(=(-?[0-9.]+))?$") { throw "-Gamepad: '$step' isn't <seconds>:<button> or <seconds>:<axis>=<value>" }
        $at = [int]([double]::Parse($Matches[1], [cultureinfo]::InvariantCulture) * 1000)
        if ($at -gt $now) { $steps += '{{"id":1,"command":"delay","duration":{0}}}' -f ($at - $now); $now = $at }
        if ($Matches[4])
        {
            $axis = $axes[$Matches[2]]
            if (-not $axis) { throw "-Gamepad: no axis '$($Matches[2])'" }
            $steps += '{{"id":1,"command":"inject","events":[3,{0},{1},0,0,0]}}' -f $axis[0], [int]([double]::Parse($Matches[4], [cultureinfo]::InvariantCulture) * $axis[1])
        }
        else
        {
            $button = $buttons[$Matches[2]]
            if (-not $button) { throw "-Gamepad: no button '$($Matches[2])'" }
            $steps += '{{"id":1,"command":"inject","events":[1,{0},1,0,0,0]}}' -f $button
            $steps += '{"id":1,"command":"delay","duration":100}'
            $steps += '{{"id":1,"command":"inject","events":[1,{0},0,0,0,0]}}' -f $button
            $now += 100
        }
    }
    $steps += '{"id":1,"command":"delay","duration":1000}'
    $gamepadFile = Join-Path $output "gamepad.json"
    [System.IO.File]::WriteAllText($gamepadFile, ($steps -join "`n") + "`n")
    Invoke-Adb @("push", $gamepadFile, "/data/local/tmp/morava-gamepad.json") | Out-Null
}
# The fingers: another file for uinput, with a touchscreen and a button. The screen's own axes are those of the phone held upright
$touchFile = $null
if ($Touch)
{
    $info = @(47, 0, 4), @(53, 0, 1079), @(54, 0, 2399), @(57, 0, 65535) | ForEach-Object { # (Linux's slot, x, y, and the touch's number)
        '{{"code":{0},"info":{{"value":0,"minimum":{1},"maximum":{2},"fuzz":0,"flat":0,"resolution":0}}}}' -f $_[0], $_[1], $_[2]
    }
    $steps = @('{{"id":2,"command":"register","name":"Morava test fingers","vid":1118,"pid":1,"bus":"usb","configuration":[{{"type":100,"data":[1,3]}},{{"type":101,"data":[330,158]}},{{"type":103,"data":[47,53,54,57]}},{{"type":110,"data":[1]}}],"abs_info":[{0}]}}' -f
        ($info -join ","))
    $rotation = if ("$(Invoke-Adb @("shell", "dumpsys window displays | grep -m1 -o 'mCurrentRotation=ROTATION_[0-9]*'"))" -match "ROTATION_(\d+)") { [int]$Matches[1] } else { 90 }
    # Where a place of the picture is on the phone held upright
    function Get-Raw([double]$x, [double]$y)
    {
        $raw = switch ($rotation) { 90 { (1 - $y), $x } 180 { (1 - $x), (1 - $y) } 270 { $y, (1 - $x) } default { $x, $y } }
        [int]($raw[0] * 1079), [int]($raw[1] * 2399)
    }
    function Add-Events([int[]]$events) { '{{"id":2,"command":"inject","events":[{0}]}}' -f (($events + 0, 0, 0) -join ",") }
    $now = 0; $number = 1
    $held = $Touch -match "="
    if ($held)
    {
        # Each finger's places by their times, a move in steps of 20 ms
        $events = @(); $last = @{}
        foreach ($step in $Touch -split "\s+" | Where-Object { $_ })
        {
            if ($step -notmatch "^([0-9.]+):([a-e])=(?:(up)|([0-9.]+),([0-9.]+)(?:~([0-9.]+))?)$") { throw "-Touch: '$step' isn't <seconds>:<a to e>=<x>,<y>, ...~<seconds> or ...=up" }
            $numbers = 1, 4, 5, 6 | ForEach-Object { if ($Matches[$_]) { [double]::Parse($Matches[$_], [cultureinfo]::InvariantCulture) } else { 0.0 } }
            $finger = [int][char]$Matches[2] - 97
            $at = [int]($numbers[0] * 1000)
            if ($Matches[3]) { $events += [pscustomobject]@{ At = $at; Finger = $finger; Place = $null }; $last.Remove($finger); continue }
            $parts = if ($last[$finger]) { [Math]::Max([int]($numbers[3] * 50), 1) } else { 1 }
            $from = if ($last[$finger]) { $last[$finger] } else { $numbers[1], $numbers[2] }
            for ($part = 1; $part -le $parts; $part++)
            {
                $t = $part / $parts
                $events += [pscustomobject]@{ At = $at + 20 * ($part - 1); Finger = $finger; Place = ($from[0] + ($numbers[1] - $from[0]) * $t), ($from[1] + ($numbers[2] - $from[1]) * $t) }
            }
            $last[$finger] = $numbers[1], $numbers[2]
        }
        $down = @{}
        foreach ($group in $events | Group-Object At | Sort-Object { [int]$_.Name })
        {
            $at = [int]$group.Name
            if ($at -gt $now) { $steps += '{{"id":2,"command":"delay","duration":{0}}}' -f ($at - $now); $now = $at }
            $codes = @(); $before = $down.Count
            foreach ($event in $group.Group)
            {
                $codes += 3, 47, $event.Finger
                if (-not $event.Place) { $codes += 3, 57, -1; $down.Remove($event.Finger); continue }
                if (-not $down[$event.Finger]) { $codes += 3, 57, $number; $number++; $down[$event.Finger] = $true }
                $raw = Get-Raw $event.Place[0] $event.Place[1]
                $codes += 3, 53, $raw[0], 3, 54, $raw[1]
            }
            if (($before -eq 0) -ne ($down.Count -eq 0)) { $codes += 1, 330, [int]($down.Count -gt 0) }
            $steps += Add-Events $codes
        }
    }
    foreach ($step in $Touch -split "\s+" | Where-Object { $_ -and -not $held })
    {
        $place = "-?[0-9.]+,-?[0-9.]+"
        if ($step -notmatch "^([0-9.]+):(Back|$place(>$place)?(\+$place(>$place)?)?)$") { throw "-Touch: '$step' isn't <seconds>:<x>,<y>, ...><x>,<y> or <seconds>:Back" }
        $what = $Matches[2]
        $at = [int]([double]::Parse($Matches[1], [cultureinfo]::InvariantCulture) * 1000)
        if ($at -gt $now) { $steps += '{{"id":2,"command":"delay","duration":{0}}}' -f ($at - $now); $now = $at }
        if ($what -eq "Back")
        {
            $steps += (Add-Events 1, 158, 1), '{"id":2,"command":"delay","duration":100}', (Add-Events 1, 158, 0)
            $now += 100
            continue
        }
        $ways = @($what -split "\+" | ForEach-Object { , @($_ -split "[>,]" | ForEach-Object { [double]::Parse($_, [cultureinfo]::InvariantCulture) }) })
        $moves = @($ways | Where-Object { $_.Count -gt 2 }).Count -gt 0
        $parts = if ($moves) { 20 } else { 1 }
        for ($part = 0; $part -le $parts; $part++)
        {
            $events = @()
            for ($finger = 0; $finger -lt $ways.Count; $finger++)
            {
                $way = $ways[$finger]; $t = $part / $parts
                $x = $way[0]; $y = $way[1]
                if ($way.Count -gt 2) { $x += ($way[2] - $x) * $t; $y += ($way[3] - $y) * $t }
                $raw = Get-Raw $x $y
                $events += 3, 47, $finger
                if ($part -eq 0) { $events += 3, 57, $number; $number++ }
                $events += 3, 53, $raw[0], 3, 54, $raw[1]
            }
            if ($part -eq 0) { $events += 1, 330, 1 }
            $steps += (Add-Events $events), '{"id":2,"command":"delay","duration":50}'
            $now += 50
        }
        $events = @()
        for ($finger = 0; $finger -lt $ways.Count; $finger++) { $events += 3, 47, $finger, 3, 57, -1 }
        $steps += Add-Events ($events + 1, 330, 0)
    }
    $steps += '{"id":2,"command":"delay","duration":1000}'
    $touchFile = Join-Path $output "touch.json"
    [System.IO.File]::WriteAllText($touchFile, ($steps -join "`n") + "`n")
    Invoke-Adb @("push", $touchFile, "/data/local/tmp/morava-touch.json") | Out-Null
}
$gamepadTool = $null; $touchTool = $null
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
        if ($gamepadFile)
        {
            $gamepadTool = Start-Process $adb -ArgumentList "shell", "uinput", "/data/local/tmp/morava-gamepad.json" -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $output "gamepad.err")
        }
        if ($touchFile)
        {
            $touchTool = Start-Process $adb -ArgumentList "shell", "uinput", "/data/local/tmp/morava-touch.json" -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $output "touch.err")
        }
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
if ($gamepadFile)
{
    if ($gamepadTool -and -not $gamepadTool.HasExited) { $gamepadTool.Kill() }
    Invoke-Adb @("shell", "pkill -f morava-gamepad.json; rm -f /data/local/tmp/morava-gamepad.json") | Out-Null
    $refused = Get-Content (Join-Path $output "gamepad.err") -ErrorAction SilentlyContinue
    if ($refused) { Write-Warning "The gamepad: $($refused | Select-Object -First 3)" }
}
if ($touchFile)
{
    if ($touchTool -and -not $touchTool.HasExited) { $touchTool.Kill() }
    Invoke-Adb @("shell", "pkill -f morava-touch.json; rm -f /data/local/tmp/morava-touch.json") | Out-Null
    $refused = Get-Content (Join-Path $output "touch.err") -ErrorAction SilentlyContinue
    if ($refused) { Write-Warning "The fingers: $($refused | Select-Object -First 3)" }
}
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
& (Join-Path $PSScriptRoot "Measured-Fps.ps1") -Lines $lines -Seconds $Seconds
"Vulkan validation messages: $($validation.Count)"
# (a message's text is in the lines after it)
$validation | Select-Object -First 5 | ForEach-Object { ($lines[($_.LineNumber - 1)..([Math]::Min($_.LineNumber + 2, $lines.Count - 1))] | ForEach-Object { "  $($_.Substring(0, [Math]::Min(600, $_.Length)))" }) }
"Problems: $($problems.Count)"
$problems | Select-Object -First 10 | ForEach-Object { "  $($_.Line)" }
$lines | Select-String -Pattern "First frames: frame 1 |Playing scene|RHI Vulkan: swapchain|C# scripting|Input: gamepad|Closing after|Frame stats|The last " | Select-Object -Last 12 | ForEach-Object { $_.Line }
$bad = $crash.Count -gt 0 -or $silent.Count -gt 0 -or $ended.Count -eq 0 -or $validation.Count -gt 0 -or $problems.Count -gt 0
exit $(if ($bad) { 1 } else { 0 })
