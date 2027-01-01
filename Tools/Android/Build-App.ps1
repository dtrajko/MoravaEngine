<#
.SYNOPSIS
    Builds the Android app of the player with a game's pack in it: compiles libMoravaPlayer.so, then makes and signs the APK, all with
    the Android SDK's and NDK's command-line tools (no Gradle, no Android Studio).

.DESCRIPTION
    Needs the Android SDK (ANDROID_HOME, else Android Studio's default folder) with an NDK, build tools, a platform and CMake's
    Ninja, and a JDK (JAVA_HOME, else Android Studio's own).

    The pack is made by the editor: MoravaEngine --build-pack <file.mproject> --pack-output <folder>.

    The app is signed with the debug key Android Studio uses (%USERPROFILE%\.android\debug.keystore, made when it is missing): good for
    a phone on a cable, not for a store.

.EXAMPLE
    .\Build-App.ps1 -Pack C:\Workspace\Temp\SamplePack\Game.mpak -Validation C:\Workspace\Temp\VulkanLayer\arm64-v8a
    .\Build-App.ps1 -Config Release -Pack C:\Workspace\Temp\SamplePack\Game.mpak
#>
param(
    [string]$Pack,                            # the game's Game.mpak (none: an app that finds no game, or takes one with --pack)
    [string]$Config = "Debug",                # Debug, Release or RelWithDebInfo: of the native code
    [ValidateSet("arm64-v8a", "x86_64")]
    [string]$Abi = "arm64-v8a",               # x86_64: the emulator
    [string]$Package = "com.dtrajko.moravaplayer",
    [string]$Name = "Morava Player",          # under the app's icon
    [ValidateSet("Landscape", "Portrait", "Both")]
    [string]$Orientation = "Landscape",       # each follows the phone's sensor; Both: as the phone's rotation setting allows
    [string]$Version = "1.0.0",
    [int]$VersionCode = 1,
    [string]$Validation,                      # the folder with libVkLayer_khronos_validation.so of this ABI: into the app
    [switch]$Shipping,                        # not for debugging: no options from Run-Android.ps1, as a store wants it
    [string]$BuildFolder,                     # default: build\Android\<abi>-<config>
    [string]$Output                           # default: <BuildFolder>\app\MoravaPlayer.apk
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$onWindows = $env:OS -eq "Windows_NT"
$exe = if ($onWindows) { ".exe" } else { "" }

function Find-Newest([string]$folder, [string]$what)
{
    $found = Get-ChildItem $folder -Directory -ErrorAction SilentlyContinue |
        Sort-Object { [version](($_.Name -replace "[^0-9.]", "").Trim(".") + $(if ($_.Name -notmatch "\.") { ".0" })) } | Select-Object -Last 1
    if (-not $found) { throw "No $what in '$folder': install it with Android Studio's SDK Manager" }
    return $found.FullName
}
function Invoke-Tool([string]$tool, [string[]]$arguments)
{
    $ErrorActionPreference = "Continue" # (Windows PowerShell takes a tool's notes on its error output for errors: its exit code counts)
    & $tool @arguments | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$([System.IO.Path]::GetFileName($tool)) failed ($LASTEXITCODE)" }
}

# ---- The tools
$sdk = @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, "$env:LOCALAPPDATA\Android\Sdk", "$HOME/Android/Sdk") | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $sdk) { throw "No Android SDK found: set ANDROID_HOME" }
$ndk = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } else { Join-Path $sdk "ndk/28.2.13676358" } # (the version the engine is tested with)
if (-not (Test-Path $ndk)) { $ndk = Find-Newest (Join-Path $sdk "ndk") "NDK" }
$buildTools = Find-Newest (Join-Path $sdk "build-tools") "build tools"
$platform = Join-Path (Find-Newest (Join-Path $sdk "platforms") "platform") "android.jar"
$ninja = (Get-Command ninja -ErrorAction SilentlyContinue).Source
if (-not $ninja) { $ninja = Join-Path (Find-Newest (Join-Path $sdk "cmake") "CMake (for its Ninja)") "bin/ninja$exe" }
$java = @($env:JAVA_HOME, "$env:ProgramFiles\Android\Android Studio\jbr") | Where-Object { $_ -and (Test-Path (Join-Path $_ "bin/javac$exe")) } | Select-Object -First 1
if (-not $java) { throw "No JDK found: set JAVA_HOME" }
$env:JAVA_HOME = $java
$javaExe = Join-Path $java "bin/java$exe"

# ---- The native library
if (-not $BuildFolder) { $BuildFolder = Join-Path $repo "build/Android/$Abi-$Config" }
Invoke-Tool "cmake" @("-G", "Ninja", "-S", $repo, "-B", $BuildFolder, "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_BUILD_TYPE=$Config",
    "-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake", "-DANDROID_ABI=$Abi", "-DANDROID_PLATFORM=android-29", "-DANDROID_STL=c++_shared",
    "--log-level=WARNING")
Invoke-Tool "cmake" @("--build", $BuildFolder, "--target", "MoravaPlayer")

# ---- The APK's parts
$app = Join-Path $BuildFolder "app"
if (Test-Path $app) { Remove-Item -Recurse -Force $app }
$libraries = Join-Path $app "lib/$Abi"
foreach ($folder in $libraries, "$app/assets", "$app/classes", "$app/res/values") { New-Item -ItemType Directory -Force $folder | Out-Null }
$target = if ($Abi -eq "x86_64") { "x86_64-linux-android" } else { "aarch64-linux-android" }
$toolchain = Get-ChildItem (Join-Path $ndk "toolchains/llvm/prebuilt") -Directory | Select-Object -First 1 -ExpandProperty FullName
# (without its debug information, which stays in the build folder's: for ndk-stack)
Invoke-Tool "$toolchain/bin/llvm-strip$exe" @("--strip-unneeded", "-o", "$libraries/libMoravaPlayer.so", "$BuildFolder/libMoravaPlayer.so")
Copy-Item "$toolchain/sysroot/usr/lib/$target/libc++_shared.so" $libraries
if ($Validation) { Copy-Item (Join-Path $Validation "libVkLayer_khronos_validation.so") $libraries }
if ($Pack) { Copy-Item $Pack "$app/assets/Game.mpak" }

$source = Join-Path $repo "Platforms/Android"
$utf8 = New-Object System.Text.UTF8Encoding $false
$manifest = [System.IO.File]::ReadAllText("$source/AndroidManifest.xml")
$manifest = $manifest.Replace('"sensorLandscape"', $(switch ($Orientation) { "Portrait" { '"sensorPortrait"' } "Both" { '"fullUser"' } default { '"sensorLandscape"' } }))
if (-not $Shipping) { $manifest = $manifest.Replace("<application", "<application android:debuggable=`"true`"") }
[System.IO.File]::WriteAllText("$app/AndroidManifest.xml", $manifest, $utf8)
Copy-Item -Recurse -Force "$source/res" $app
$values = [System.IO.File]::ReadAllText("$source/res/values/values.xml")
$label = [System.Security.SecurityElement]::Escape($Name).Replace("&apos;", "\'")
[System.IO.File]::WriteAllText("$app/res/values/values.xml", $values.Replace(">Morava Player<", ">$label<"), $utf8)

# ---- The APK: its resources and the pack, the Java class, the libraries. The pack and the libraries are stored as they are: the
#      player reads the pack in place, and the system maps the libraries from the APK
$raw = Join-Path $app "raw.apk"
Invoke-Tool "$buildTools/aapt2$exe" @("compile", "--dir", "$app/res", "-o", "$app/res.zip")
Invoke-Tool "$buildTools/aapt2$exe" @("link", "-I", $platform, "--manifest", "$app/AndroidManifest.xml", "-A", "$app/assets", "-0", "mpak",
    "--rename-manifest-package", $Package, "--version-name", $Version, "--version-code", "$VersionCode", "-o", $raw, "$app/res.zip")
Invoke-Tool (Join-Path $java "bin/javac$exe") @("-nowarn", "-Xlint:-options", "-source", "11", "-target", "11", "-classpath", $platform, "-d", "$app/classes",
    "$source/java/com/moravaengine/player/MoravaActivity.java")
$classes = Get-ChildItem "$app/classes" -Recurse -Filter *.class | ForEach-Object FullName
Invoke-Tool $javaExe (@("-cp", "$buildTools/lib/d8.jar", "com.android.tools.r8.D8", "--release", "--min-api", "29", "--lib", $platform, "--output", $app) + $classes)
# (jar: aapt compresses what it adds, and a phone refuses the app then)
Invoke-Tool (Join-Path $java "bin/jar$exe") @("--update", "--file", $raw, "--no-compress", "--no-manifest", "-C", $app, "classes.dex", "-C", $app, "lib")

# ---- Aligned to 16 KB pages, and signed
$aligned = Join-Path $app "aligned.apk"
Invoke-Tool "$buildTools/zipalign$exe" @("-f", "-P", "16", "4", $raw, $aligned)
$key = Join-Path $HOME ".android/debug.keystore"
if (-not (Test-Path $key))
{
    New-Item -ItemType Directory -Force (Split-Path $key) | Out-Null
    Invoke-Tool (Join-Path $java "bin/keytool$exe") @("-genkeypair", "-keystore", $key, "-storepass", "android", "-keypass", "android", "-alias", "androiddebugkey",
        "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000", "-dname", "CN=Android Debug,O=Android,C=US")
}
if (-not $Output) { $Output = Join-Path $app "MoravaPlayer.apk" }
Invoke-Tool $javaExe @("-jar", "$buildTools/lib/apksigner.jar", "sign", "--ks", $key, "--ks-pass", "pass:android", "--key-pass", "pass:android", "--out", $Output, $aligned)
Remove-Item $raw, $aligned
"{0} ({1:N1} MB)" -f $Output, ((Get-Item $Output).Length / 1MB)
