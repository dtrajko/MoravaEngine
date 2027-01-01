<#
.SYNOPSIS
    Runs the editor or the player unattended for a while: its log in a file, a screenshot of its window, and a summary of
    what went wrong (Vulkan's, WebGPU's and DirectX 12's validation messages, script errors, files that couldn't be loaded).

.DESCRIPTION
    Starts build\<Config>\MoravaPlayer.exe or MoravaEngine.exe from the repository's root (the engine's working
    directory) with --exit-after, waits until it closes and prints the summary. The log goes to a file through cmd's
    redirection: PowerShell's own (Start-Process -RedirectStandardOutput) slows the engine down to a crawl.

    Output (logs, screenshots) goes to Tools\Testing\Output unless -Log or -Capture give a path; that folder is ignored
    by Git. Relative -Project and -Scene paths are resolved from the current folder.

    A project with Fullscreen: true takes over the screen: test with a windowed copy (see the README).

.EXAMPLE
    .\Run-Engine.ps1 -Project ..\..\Projects\Sample\Sample.mproject -Scene ..\..\Projects\Sample\Scenes\Erika.mscene -DebugOverlay -Capture erika.png
    -Exe runs a built game instead (File > Build Game, --build-game): from its own folder, without validation as a shipped
    game runs; it logs to %LOCALAPPDATA%\Morava Games\<exe's name>\Player.log, copied to -Log when it closes.

.EXAMPLE
    .\Run-Engine.ps1 -Exe C:\Workspace\Temp\OutpostPlayerTest\Build\win-x64\OutpostPlayerTestPlayerTest.exe -Scene Base -Maximize -Seconds 25 -Extra "--frame-stats 8"
.EXAMPLE
    .\Run-Engine.ps1 -Editor -Project D:\Workspace\Temp\Sample\Sample.mproject -Play -Maximize -Seconds 40 -Capture editor.png
#>
param(
    [switch]$Editor,               # the editor (MoravaEngine.exe); else the player
    [string]$Project,              # --project: a file, or a project's name (Racing)
    [string]$Scene,                # --scene: a file, or a scene's name (TestTrack)
    [int]$Seconds = 20,            # --exit-after: the time in the main loop, after the startup
    [switch]$Play,                 # the editor: --play
    [switch]$Simulate,             # the editor: --simulate
    [switch]$DebugOverlay,         # --debug-overlay (F3)
    [switch]$NoValidation,         # --no-validation: without Vulkan's validation layer (frame rates as a built game's)
    [switch]$Background,           # --background: behind all windows, never focused, silent: nothing disturbs the user
    [switch]$Maximize,             # maximizes the window once it is shown
    [string]$Capture,              # a screenshot of the window, saved as this PNG
    [int]$CaptureAfter = 0,        # seconds after the window appeared (0: three seconds before it closes)
    [int[]]$Crop,                  # x, y, width, height of the screenshot to keep (see Capture-Window.ps1)
    [int]$Zoom = 1,
    [string]$Config = "Debug",
    [string]$Exe,                  # a built game's exe (its log copied from %LOCALAPPDATA%\Morava Games\<name>\Player.log)
    [string]$Log,                  # the log file (default: Output\<exe>.log)
    [string[]]$Extra = @()         # further options, as they are passed (e.g. --no-ray-tracing, --debug-view, 8)
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$outputFolder = Join-Path $PSScriptRoot "Output"
New-Item -ItemType Directory -Force $outputFolder | Out-Null

function Get-FullPath([string]$path, [string]$base)
{
    if ([System.IO.Path]::IsPathRooted($path)) { return $path }
    return [System.IO.Path]::GetFullPath((Join-Path $base $path))
}

$exeName = if ($Editor) { "MoravaEngine" } else { "MoravaPlayer" }
$exePath = Join-Path $repo "build\$Config\$exeName.exe"
$workingFolder = $repo
if ($Exe)
{
    $exePath = Get-FullPath $Exe (Get-Location)
    $exeName = [System.IO.Path]::GetFileNameWithoutExtension($exePath)
    $workingFolder = Split-Path $exePath
}
if (-not (Test-Path $exePath)) { throw "Not built: $exePath" }
$Log = if ($Log) { Get-FullPath $Log (Get-Location) } else { Join-Path $outputFolder "$exeName.log" }

$arguments = @()
# A file here is passed with its full path; anything else as it is, for the engine to find by name (--project Racing
# --scene TestTrack: Projects/Racing/Scenes/TestTrack.mscene, see ResolveProjectName in src/Core/Application.cpp)
function Get-EnginePath([string]$path)
{
    $full = Get-FullPath $path (Get-Location)
    if (Test-Path -LiteralPath $full -PathType Leaf) { return $full }
    return $path
}
if ($Project) { $arguments += "--project", "`"$(Get-EnginePath $Project)`"" }
if ($Scene) { $arguments += "--scene", "`"$(Get-EnginePath $Scene)`"" }
if ($Play) { $arguments += "--play" }
if ($Simulate) { $arguments += "--simulate" }
if ($DebugOverlay) { $arguments += "--debug-overlay" }
if ($NoValidation) { $arguments += "--no-validation" }
if ($Background) { $arguments += "--background" }
$arguments += "--exit-after", $Seconds
$arguments += $Extra

# The engine as cmd's child, its output redirected by cmd
$started = Get-Date
$command = "`"`"$exePath`" $($arguments -join ' ') > `"$Log`" 2>&1`""
"Running $exeName $($arguments -join ' ')"
$shell = Start-Process cmd.exe -ArgumentList "/c", $command -WorkingDirectory $workingFolder -WindowStyle Hidden -PassThru

# The engine's own process: this cmd's child, not the newest of its name, which can be another run's (several at once)
$engine = $null
for ($i = 0; $i -lt 100 -and -not $engine; $i++)
{
    Start-Sleep -Milliseconds 200
    $child = Get-CimInstance Win32_Process -Filter "ParentProcessId = $($shell.Id)" | Where-Object { $_.Name -eq "$exeName.exe" } |
        Select-Object -First 1
    if ($child) { $engine = Get-Process -Id $child.ProcessId -ErrorAction SilentlyContinue }
}
if (-not $engine) { throw "$exeName didn't start (see $Log)" }

# Its window, then maximized and captured while it runs
if ($Maximize -or $Capture)
{
    for ($i = 0; $i -lt 300 -and $engine.MainWindowHandle -eq 0 -and -not $engine.HasExited; $i++)
    {
        Start-Sleep -Milliseconds 200
        $engine.Refresh()
    }
}
$windowShown = Get-Date
if ($Maximize -and -not $engine.HasExited)
{
    if (-not ("MoravaWindow" -as [type]))
    {
        Add-Type @"
using System; using System.Runtime.InteropServices;
public class MoravaWindow {
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags); }
"@
    }
    if ($Background)
    {
        # A maximized window's place and size (the work area and its frame of 8 pixels around), without activating it
        Add-Type -AssemblyName System.Windows.Forms
        $area = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
        [MoravaWindow]::SetWindowPos($engine.MainWindowHandle, [IntPtr]1, $area.X - 8, $area.Y - 8, $area.Width + 16, $area.Height + 16, 0x10) | Out-Null # HWND_BOTTOM, SWP_NOACTIVATE
    }
    else { [MoravaWindow]::ShowWindow($engine.MainWindowHandle, 3) | Out-Null } # SW_MAXIMIZE
}
if ($Capture)
{
    # --exit-after counts the main loop's time, which starts about when the window appears
    $after = if ($CaptureAfter -gt 0) { $CaptureAfter } else { [Math]::Max($Seconds - 3, 1) }
    $wait = $after - ((Get-Date) - $windowShown).TotalSeconds
    if ($wait -gt 0) { Start-Sleep -Seconds $wait }
    if ($engine.HasExited) { Write-Warning "$exeName closed before the screenshot" }
    else
    {
        $capturePath = if ([System.IO.Path]::IsPathRooted($Capture) -or $Capture.Contains("\") -or $Capture.Contains("/")) {
            Get-FullPath $Capture (Get-Location) } else { Join-Path $outputFolder $Capture }
        $captureArguments = @{ Id = $engine.Id; Out = $capturePath; Zoom = $Zoom }
        if ($Crop) { $captureArguments.Crop = $Crop }
        & (Join-Path $PSScriptRoot "Capture-Window.ps1") @captureArguments
    }
}

$shell.WaitForExit()
$elapsed = ((Get-Date) - $started).TotalSeconds
if ($Exe)
{
    # A built game logs to its own file, not to the console
    $gameLog = Join-Path $env:LOCALAPPDATA "Morava Games\$exeName\Player.log"
    if (Test-Path $gameLog) { Copy-Item $gameLog $Log -Force } else { Write-Warning "No game log: $gameLog" }
}

# The summary
$lines = Get-Content $Log
$validation = @($lines | Select-String "VulkanDebugCallback")
# WebGPU's own messages (Dawn's validation), and the RHI's about it: every line but the one that names the adapter
$webgpu = @($lines | Select-String -CaseSensitive "MORAVA: (RHI )?WebGPU: " | Where-Object { $_.Line -notmatch "sampled textures a stage|validation off" })
# DirectX 12's own (its debug layer, with --validation; not 1016, which only says that the checks on the GPU are on), and
# the RHI's errors about it
$d3d12 = @($lines | Select-String -CaseSensitive "MORAVA: DirectX 12 \((?!1016\))\d+\): |RHI DirectX 12: .*(failed|lost|not made|not yet|no more|without|outside|isn't|before it)")
$problems = @($lines | Select-String -Pattern "Script error|self-test failed|could not be opened|could not be loaded|Could not load texture|Failed to load|doesn't exist|exception|contents may be lost|declared differently in its stages|not on the RHI|no RHI |isn't available on (WebGPU|DirectX 12)" |
    Where-Object { $_.Line -notmatch "Could not find uniform" })
"{0} ran {1:N0} s, log: {2} ({3} lines)" -f $exeName, $elapsed, $Log, $lines.Count
if ($shell.ExitCode -ne 0) { "IT CRASHED or ended with an error: exit code $($shell.ExitCode)" }
& (Join-Path $PSScriptRoot "Measured-Fps.ps1") -Lines $lines -Seconds $Seconds
"Vulkan validation messages: $($validation.Count)"
$validation | Select-Object -First 5 | ForEach-Object { "  $($_.Line)" }
if ($webgpu.Count -gt 0 -or ($Extra -contains "webgpu"))
{
    "WebGPU messages: $($webgpu.Count)"
    # The same few come every frame: each once, without its time
    $webgpu | ForEach-Object { $_.Line -replace "^\[[^\]]*\] ", "" } | Select-Object -Unique -First 8 | ForEach-Object { "  $($_.Substring(0, [Math]::Min(400, $_.Length)))" }
}
if ($d3d12.Count -gt 0 -or ($Extra -join " ") -match "--rhi d3d12")
{
    "DirectX 12 messages: $($d3d12.Count)"
    $d3d12 | ForEach-Object { $_.Line -replace "^\[[^\]]*\] ", "" } | Select-Object -Unique -First 8 | ForEach-Object { "  $($_.Substring(0, [Math]::Min(400, $_.Length)))" }
}
"Problems: $($problems.Count)"
$problems | Select-Object -First 10 | ForEach-Object { "  $($_.Line)" }
$lines | Select-String -Pattern "^\[.*\] MORAVA: (Stop:|Game loop:|Closing after)" | ForEach-Object { $_.Line }
if ($validation.Count -gt 0 -or $webgpu.Count -gt 0 -or $d3d12.Count -gt 0 -or $problems.Count -gt 0 -or $shell.ExitCode -ne 0) { exit 1 }
exit 0
