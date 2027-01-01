<#
.SYNOPSIS
    The frame rate a test run reached, from its log, as one line: for the summaries of Run-Engine.ps1 and Run-Android.ps1.

.DESCRIPTION
    With --frame-stats: its average, its slowest hundredth and the GPU's time for a frame. Without: the frames of the whole run over its
    seconds, which the first slow frames are a part of.
#>
param(
    [string[]]$Lines, # the log
    [int]$Seconds     # the run's time in the main loop (--exit-after)
)

$stats = @($Lines | Select-String "Frame stats .*average ([0-9.]+) fps \(([0-9.]+) ms\).*1% low ([0-9.]+) fps")
if ($stats.Count -gt 0)
{
    $values = $stats[-1].Matches[0].Groups
    $gpu = @($Lines | Select-String "Profiler: \d+ frames: GPU ([0-9.]+) ms")
    $gpuText = if ($gpu.Count -gt 0) { ", GPU $($gpu[-1].Matches[0].Groups[1].Value) ms" } else { "" }
    return "FPS: $($values[1].Value) on average ($($values[2].Value) ms a frame$gpuText), 1% low $($values[3].Value)"
}
$loop = @($Lines | Select-String "Game loop: (\d+) frames")
if ($loop.Count -gt 0 -and $Seconds -gt 0)
{
    return "FPS: about {0:N0} ({1} frames in {2} s; --frame-stats measures it exactly)" -f ([int]$loop[-1].Matches[0].Groups[1].Value / $Seconds), $loop[-1].Matches[0].Groups[1].Value, $Seconds
}
"FPS: not measured (no game loop in the log)"
