<#
.SYNOPSIS
    Compares scenes and debug views on WebGPU or DirectX 12 with Vulkan, by screenshots of the editor's viewport: without ray tracing, or both with it (-RayTracing).

.DESCRIPTION
    Each case (a scene with a debug view) runs in two or three maximized editors at once: WebGPU (or -Rhi d3d12), Vulkan, and with -Baseline
    Vulkan again. Animated things (water, characters) differ between any two runs: the baseline shows by how much. Prints
    one line a case: the mean difference (of 255), the share of pixels more than 8 and more than 32 apart. The pictures
    (that API, Vulkan and the difference 8 times brighter, side by side) and the logs go to -Out. With -MaxSeconds no new case
    starts after that time; the cases left are listed.

.EXAMPLE
    .\Compare-APIs.ps1 -Cases "GI_Cube","Racing:Circuit","GI_Cube@8" -MaxSeconds 100
.EXAMPLE
    .\Compare-APIs.ps1 -Rhi d3d12 -Cases "Old_Stove_Corner","Outpost:BaseNight" -Config Debug -Seconds 25
.EXAMPLE
    .\Compare-APIs.ps1 -Rhi vulkan -Without read-write-textures,float32-filter -Cases "GI_Cube"   (one API, without and with these features)
.EXAMPLE
    .\Compare-APIs.ps1 -Rhi vulkan -Basic -Cases "Old_Stove_Corner","Outpost:BaseNight"   (one API, the renderer's Basic level and its normal one)
.EXAMPLE
    .\Compare-APIs.ps1 -Vulkan11 -Baseline -Cases "Old_Stove_Corner","Outpost:BaseNight"   (Vulkan 1.1 as on a phone, and 1.2)
.EXAMPLE
    .\Compare-APIs.ps1 -Rhi d3d12 -RayTracing -Baseline -Cases "GI_Cube@13","Chrome_and_Checkers@16" -Seconds 14
#>
param(
    [Parameter(Mandatory)][string[]]$Cases,  # Scene, Project:Scene, either with @n: debug view n
    [ValidateSet("webgpu", "d3d12", "vulkan")][string]$Rhi = "webgpu",  # the API compared with Vulkan (--rhi)
    [string]$Api = "d3d12",                  # what WebGPU runs on: d3d12 or vulkan
    [switch]$RayTracing,                     # both with ray tracing (DirectX 12 and Vulkan; WebGPU has none)
    [switch]$Baseline,
    [switch]$Play,                           # the editor in Play (particles, the games): compare with -Baseline
    [switch]$Foreground,                     # the windows on top (default: Run-Engine.ps1 -Background)
    [int]$Seconds = 9,                       # each run's --exit-after
    [int]$MaxSeconds = 0,
    [string]$Without = "",                   # not two APIs, but -Rhi (vulkan too) without these GPU features (--without) and with all of them
    [switch]$Basic,                          # not two APIs, but -Rhi (vulkan too) at the renderer's Basic level (--basic) and at the normal one without ray tracing
    [switch]$Vulkan11,                       # not two APIs, but Vulkan 1.1 as on a phone (--vulkan 1.1) and Vulkan 1.2, both without ray tracing
    [string]$Config = "RelWithDebInfo",
    [string]$Out = (Join-Path $env:TEMP "MoravaCompareAPIs"),
    [string[]]$Extra = @()
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force $Out | Out-Null
Add-Type -AssemblyName System.Drawing
if (-not ("MoravaCompare" -as [type]))
{
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class MoravaCompare
{
    static byte[] Load(string path, Rectangle part)
    {
        using (var full = new Bitmap(path)) using (var image = full.Clone(part, PixelFormat.Format24bppRgb))
        {
            var bits = image.LockBits(new Rectangle(0, 0, part.Width, part.Height), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
            var bytes = new byte[part.Width * part.Height * 3];
            for (int y = 0; y < part.Height; y++) Marshal.Copy(bits.Scan0 + y * bits.Stride, bytes, y * part.Width * 3, part.Width * 3);
            image.UnlockBits(bits);
            return bytes;
        }
    }
    // The viewport of the maximized editor (its default layout), below the frame rate in its corner
    static Rectangle Viewport(string path)
    {
        using (var image = new Bitmap(path)) return new Rectangle(image.Width * 440 / 2576, image.Height * 112 / 1408, image.Width * 1640 / 2576, image.Height * 880 / 1408);
    }
    public static string Run(string first, string second, string sheet)
    {
        Rectangle part = Viewport(first);
        if (part != Viewport(second)) return "windows of different sizes";
        byte[] a = Load(first, part), b = Load(second, part), c = new byte[a.Length];
        double sum = 0; long over8 = 0, over32 = 0, pixels = a.Length / 3; bool flat = true;
        for (int i = 0; i < a.Length; i += 3)
        {
            int d = 0;
            for (int k = 0; k < 3; k++) { d = Math.Max(d, Math.Abs(a[i + k] - b[i + k])); if (b[i + k] != b[k]) flat = false; }
            sum += d; if (d > 8) over8++; if (d > 32) over32++;
            c[i] = c[i + 1] = c[i + 2] = (byte)Math.Min(255, d * 8);
        }
        if (sheet != "")
            using (var image = new Bitmap(part.Width * 3, part.Height, PixelFormat.Format24bppRgb))
            {
                var bits = image.LockBits(new Rectangle(0, 0, image.Width, image.Height), ImageLockMode.WriteOnly, PixelFormat.Format24bppRgb);
                byte[][] all = { a, b, c };
                for (int n = 0; n < 3; n++) for (int y = 0; y < part.Height; y++)
                    Marshal.Copy(all[n], y * part.Width * 3, bits.Scan0 + y * bits.Stride + n * part.Width * 3, part.Width * 3);
                image.UnlockBits(bits); image.Save(sheet, ImageFormat.Png);
            }
        return String.Format(System.Globalization.CultureInfo.InvariantCulture, "mean {0,6:F2}  over 8: {1,5:F1} %  over 32: {2,5:F1} %{3}",
            sum / pixels, 100.0 * over8 / pixels, 100.0 * over32 / pixels, flat ? "  (Vulkan's picture is one color: still loading?)" : "");
    }
}
"@
}
$run = {
    param($script, $arguments, $delay)
    Start-Sleep $delay
    & $script @arguments | Where-Object { $_ -match "messages: [1-9]|Problems: [1-9]|^  " }
}
$started = Get-Date
$left = @()
foreach ($case in $Cases)
{
    if ($MaxSeconds -gt 0 -and ((Get-Date) - $started).TotalSeconds -gt $MaxSeconds - $Seconds - 8) { $left += $case; continue }
    $place, $view = $case -split "@"
    $project, $scene = if ($place -match ":") { $place -split ":" } else { "", $place }
    $name = $case -replace "[:@]", "_"
    $common = @("--clean-view") + $Extra
    if ($view) { $common += "--debug-view", $view }
    # (@() around the if: a list of one comes out of it as plain text, and + would make one word of two options)
    $rays = @(if ($RayTracing -and $Rhi -ne "webgpu") { } else { "--no-ray-tracing" })
    $second = "vulkan"
    if ($Vulkan11)
    {
        $apis = [ordered]@{ vulkan11 = @("--vulkan", "1.1"); vulkan = @("--no-ray-tracing") }
    }
    elseif ($Basic)
    {
        $first = @(if ($Rhi -eq "webgpu") { "--rhi", "webgpu", "--webgpu-api", $Api } else { "--rhi", $Rhi })
        $apis = [ordered]@{ basic = $first + @("--basic"); normal = $first + @("--no-ray-tracing") }
        $second = "normal"
    }
    elseif ($Without)
    {
        $first = @(if ($Rhi -eq "webgpu") { "--rhi", "webgpu", "--webgpu-api", $Api } else { "--rhi", $Rhi })
        $apis = [ordered]@{ without = $first + @("--without", $Without); all = $first }
        $second = "all"
    }
    else
    {
        if ($Rhi -eq "vulkan") { throw "-Rhi vulkan compares Vulkan with itself: with -Without <features> or -Basic" }
        $apis = [ordered]@{ $Rhi = if ($Rhi -eq "webgpu") { @("--rhi", "webgpu", "--webgpu-api", $Api) } else { @("--rhi", $Rhi) + $rays }; vulkan = $rays }
    }
    if ($Baseline) { $apis["${second}2"] = $apis[$second] }
    $jobs = @(); $delay = 0
    foreach ($key in $apis.Keys)
    {
        Remove-Item "$Out\${name}_$key.png" -ErrorAction SilentlyContinue
        $arguments = @{ Editor = $true; Maximize = $true; Background = -not $Foreground; NoValidation = $true; Config = $Config; Seconds = $Seconds; CaptureAfter = $Seconds - 1
            Capture = "$Out\${name}_$key.png"; Log = "$Out\${name}_$key.log"; Extra = $apis[$key] + $common
            Scene = if ($project) { $scene } else { "$repo\Scenes\$scene.mscene" } }
        if ($project) { $arguments.Project = $project }
        if ($Play) { $arguments.Play = $true }
        $jobs += Start-Job $run -ArgumentList (Join-Path $PSScriptRoot "Run-Engine.ps1"), $arguments, $delay
        $delay += 2 # (apart: the prefab self-test's file)
    }
    $notes = Receive-Job $jobs -Wait -AutoRemoveJob -ErrorAction Continue
    $tested = if ($Vulkan11) { "vulkan11" } elseif ($Basic) { "basic" } elseif ($Without) { "without" } else { $Rhi }
    $line = if ((Test-Path "$Out\${name}_$tested.png") -and (Test-Path "$Out\${name}_$second.png")) {
        [MoravaCompare]::Run("$Out\${name}_$tested.png", "$Out\${name}_$second.png", "$Out\$name.png") } else { "no pictures (see the logs)" }
    "{0,-34} {1}" -f $case, $line
    if ($Baseline -and (Test-Path "$Out\${name}_${second}2.png")) { "{0,-34} {1}" -f "  the second one twice", [MoravaCompare]::Run("$Out\${name}_${second}2.png", "$Out\${name}_$second.png", "") }
    $notes | ForEach-Object { "    $_" }
}
"Pictures and logs: $Out ({0:N0} s)" -f ((Get-Date) - $started).TotalSeconds
if ($left) { "Not run (-MaxSeconds): $($left -join ', ')" }
