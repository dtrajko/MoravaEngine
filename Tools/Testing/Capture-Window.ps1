<#
.SYNOPSIS
    Saves a window of a running process as a PNG, optionally a cropped and enlarged part of it.

.DESCRIPTION
    Uses PrintWindow (flag 2: the window's own rendering), so the window may be covered by others. The image is the whole
    window, title bar included, at its size on screen in pixels.

.EXAMPLE
    .\Capture-Window.ps1 -Name MoravaPlayer -Out player.png
.EXAMPLE
    .\Capture-Window.ps1 -Id 1234 -Out graph.png -Crop 972,86,302,46 -Zoom 4
#>
param(
    [int]$Id = 0,                   # the process (else -Name)
    [string]$Name = "MoravaPlayer", # the newest process of this name with a window
    [Parameter(Mandatory)][string]$Out,
    [int[]]$Crop,                   # x, y, width, height in the window's pixels
    [int]$Zoom = 1                  # the cropped part enlarged this many times, pixels kept sharp
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
if (-not ("MoravaCapture" -as [type]))
{
    Add-Type @"
using System; using System.Runtime.InteropServices;
public class MoravaCapture
{
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out Rect rect);
    public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr window);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr window, IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleBitmap(IntPtr dc, int width, int height);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr item);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll")] public static extern bool DeleteObject(IntPtr item);

    // Into a bitmap of Windows itself. Not through Graphics.GetHdc: it marks the pixels nobody drew with a dark color of its
    // own, so a window's pixels of just that color were left out (black patches in dark rooms)
    public static IntPtr Print(IntPtr window, int width, int height)
    {
        IntPtr screen = GetDC(IntPtr.Zero), dc = CreateCompatibleDC(screen);
        IntPtr bitmap = CreateCompatibleBitmap(screen, width, height), before = SelectObject(dc, bitmap);
        PrintWindow(window, dc, 2);
        SelectObject(dc, before);
        DeleteDC(dc);
        ReleaseDC(IntPtr.Zero, screen);
        return bitmap;
    }
}
"@
}

$process = if ($Id) { Get-Process -Id $Id } else
{
    Get-Process $Name | Where-Object { $_.MainWindowHandle -ne 0 } | Sort-Object StartTime | Select-Object -Last 1
}
if (-not $process -or $process.MainWindowHandle -eq 0) { throw "No window to capture (process $Id$Name)" }

$rect = New-Object MoravaCapture+Rect
[MoravaCapture]::GetWindowRect($process.MainWindowHandle, [ref]$rect) | Out-Null
$bitmap = [MoravaCapture]::Print($process.MainWindowHandle, $rect.Right - $rect.Left, $rect.Bottom - $rect.Top)
$window = [System.Drawing.Image]::FromHbitmap($bitmap)
[MoravaCapture]::DeleteObject($bitmap) | Out-Null

$image = $window
if ($Crop)
{
    $part = New-Object System.Drawing.Rectangle $Crop[0], $Crop[1], $Crop[2], $Crop[3]
    $image = New-Object System.Drawing.Bitmap ($part.Width * $Zoom), ($part.Height * $Zoom)
    $graphics = [System.Drawing.Graphics]::FromImage($image)
    $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
    $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
    $graphics.DrawImage($window, (New-Object System.Drawing.Rectangle 0, 0, $image.Width, $image.Height), $part,
        [System.Drawing.GraphicsUnit]::Pixel)
    $graphics.Dispose()
    $window.Dispose()
}
if (-not [System.IO.Path]::IsPathRooted($Out)) { $Out = Join-Path (Get-Location) $Out }
$image.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
"Saved $Out ($($image.Width)x$($image.Height))"
$image.Dispose()
