<#
.SYNOPSIS
    Downloads the Java libraries of the Android app (Libraries.txt) into a folder, unpacks them there, and gives back their folders.
    Files already there aren't downloaded again. Build-App.ps1 calls it.

.EXAMPLE
    .\Get-Libraries.ps1
#>
param(
    [string]$Folder # default: build\Android\libraries
)

$ErrorActionPreference = "Stop"
if (-not $Folder) { $Folder = Join-Path (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path "build/Android/libraries" }
New-Item -ItemType Directory -Force $Folder | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.Net.ServicePointManager]::SecurityProtocol = [System.Net.ServicePointManager]::SecurityProtocol -bor [System.Net.SecurityProtocolType]::Tls12

foreach ($line in Get-Content (Join-Path $PSScriptRoot "Libraries.txt"))
{
    if (-not $line.Trim() -or $line.StartsWith("#")) { continue }
    $library, $checksum = $line.Trim() -split "\s+"
    $group, $name, $version, $type = $library -split ":"
    $unpacked = Join-Path $Folder "$name-$version"
    $done = Join-Path $unpacked "checksum.txt" # (written last: a download broken off is done again)
    if (-not (Test-Path $done) -or (Get-Content $done) -ne $checksum)
    {
        $server = if ($group.StartsWith("androidx.")) { "https://dl.google.com/android/maven2" } else { "https://repo1.maven.org/maven2" }
        $file = Join-Path $Folder "$name-$version.$type"
        Write-Host "Downloading $name $version"
        (New-Object System.Net.WebClient).DownloadFile("$server/$($group.Replace('.', '/'))/$name/$version/$name-$version.$type", $file)
        $actual = (Get-FileHash $file -Algorithm SHA256).Hash
        if ($actual -ne $checksum)
        {
            Remove-Item $file
            throw "$name ${version}: the downloaded file isn't the one in Libraries.txt (SHA-256 $actual)"
        }
        if (Test-Path $unpacked) { Remove-Item -Recurse -Force $unpacked }
        New-Item -ItemType Directory $unpacked | Out-Null
        # An .aar has its classes in classes.jar, beside its resources and native code; a .jar is the classes
        if ($type -eq "aar") { [System.IO.Compression.ZipFile]::ExtractToDirectory($file, $unpacked); Remove-Item $file }
        else { Move-Item $file (Join-Path $unpacked "classes.jar") }
        Set-Content $done $checksum -Encoding Ascii
    }
    $unpacked
}
