<#
.SYNOPSIS
    Clicks on four objects of the scene Chrome_and_Checkers (the editor's --pick) and checks that each one gets selected:
    at the center of the view, and to the left, to the right and above it.

.DESCRIPTION
    Finds a mouse ray that doesn't belong to the picture: a wrong projection, or one of another moment of the frame (it
    happened on 2026-12-25: only the object at the center could be selected). The editors run in the background, two at a
    time (four at once were too many for Direct3D 12's driver), about 25 seconds. Exit code 1 if one of them selected
    something else.

.EXAMPLE
    .\Tools\Testing\Test-Picking.ps1
.EXAMPLE
    .\Tools\Testing\Test-Picking.ps1 -Config Debug -Extra "--rhi webgpu --webgpu-api d3d12"
#>
param([string]$Config = "RelWithDebInfo", [string]$Extra = "")

$root = Resolve-Path "$PSScriptRoot\..\.."
$output = "$PSScriptRoot\Output"
New-Item -ItemType Directory -Force $output | Out-Null

# The places are for the background window's view, 366 x 271, and the camera below; -1 to 1, y up. They are well inside
# the objects, so another width of the panel still hits them
$places = [ordered]@{ Chrome_Large = "0,0.13"; Chrome_Small = "0.625,-0.24"; Red = "-0.6,-0.19"; Wall_Back = "0.47,0.67" }
$names = @($places.Keys)
$failed = 0
for ($first = 0; $first -lt $names.Count; $first += 2)
{
    $runs = foreach ($name in $names[$first..($first + 1)])
    {
        $log = "$output\picking-$name.log"
        $arguments = "/c build\$Config\MoravaEngine.exe --background --no-validation --scene Scenes\Chrome_and_Checkers.mscene " +
            "--camera 0,1.75,6.2,9,0 --pick $($places[$name]) --exit-after 5 $Extra > `"$log`" 2>&1"
        $process = Start-Process cmd -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
        [pscustomobject]@{ Name = $name; Log = $log; Process = $process }
        Start-Sleep -Milliseconds 500
    }
    foreach ($run in $runs)
    {
        if (-not $run.Process.WaitForExit(90000))
        {
            "FAIL $($run.Name): the editor is still running after 90 s (process $($run.Process.Id))"
            $failed++
            continue
        }
        $line = Select-String -Path $run.Log -Pattern "--pick: (.*)" | Select-Object -Last 1
        $hit = if ($line) { $line.Matches[0].Groups[1].Value } else { "no --pick line, see $($run.Log)" }
        if ($hit.StartsWith("'$($run.Name)'")) { "ok   $($run.Name)" } else { "FAIL $($run.Name): $hit"; $failed++ }
    }
}
if ($failed) { exit 1 }
