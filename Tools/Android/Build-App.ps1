<#
.SYNOPSIS
    Builds the Android app of the player with a game's pack in it: compiles libMoravaPlayer.so, then makes and signs the APK, all with
    the Android SDK's and NDK's command-line tools (no Gradle, no Android Studio). The first time it downloads the app's Java libraries
    (Google's GameActivity and what it needs, 10 MB, Libraries.txt) into build\Android\libraries.

.DESCRIPTION
    Needs the Android SDK (ANDROID_HOME, else Android Studio's default folder) with an NDK, build tools, a platform and CMake's
    Ninja, and a JDK (JAVA_HOME, else Android Studio's own). For a game with C# scripts also the .NET SDK, 10 or newer.

    The pack is made by the editor: MoravaEngine --build-pack <file.mproject> --pack-output <folder>
    --pack-platform android (textures in ASTC, the format phones read). It puts the game's scripts (a .dll) beside the pack: they are compiled ahead into libMoravaGame.so with ScriptCore/Aot/MoravaGameAot.csproj, since nothing may be
    compiled on a phone. The first time that downloads .NET's compiler for it (NuGet, about 100 MB).

    The app is signed with the debug key Android Studio uses (%USERPROFILE%\.android\debug.keystore, made when it is missing): good for
    a phone on a cable, not for a store.

    -Template makes a player template beside it, what Build Game will make a game's app of without compiling anything (CI uploads the
    Release one: player-template-android-arm64, docs/android/Android_Export_Plan.html, phase 6): the native libraries without their
    debug information, classes.dex, the manifest, the app's resources (res), the Java libraries' compiled ones (libraries), the numbers
    the classes know the resources by (ids.txt: for aapt2's --stable-ids), and the license notices.

.EXAMPLE
    .\Build-App.ps1 -Pack C:\Workspace\Temp\SamplePack\Game.mpak -Validation C:\Workspace\Temp\VulkanLayer\arm64-v8a
    .\Build-App.ps1 -Config Release -Pack C:\Workspace\Temp\SamplePack\Game.mpak
#>
param(
    [string]$Pack,                            # the game's Game.mpak (none: an app that finds no game, or takes one with --pack)
    [string]$Scripts,                         # the game's scripts, a .dll (default: the one beside the pack; "none": an app without)
    [string]$ScriptCore,                      # the folder of the engine's Morava.ScriptCore.dll (default: the newest in build\<configuration>, Debug last)
    [string]$Config = "Debug",                # Debug, Release or RelWithDebInfo: of the native code
    [ValidateSet("arm64-v8a", "x86_64")]
    [string]$Abi = "arm64-v8a",               # x86_64: the emulator
    [string]$Package = "com.dtrajko.moravaplayer",
    [string]$Name = "Morava Player",          # under the app's icon
    [string]$Icon,                            # the app's icon, a square PNG (default: the engine's own). The phone cuts it to its shape, mostly a circle
    [ValidateSet("Landscape", "Portrait", "Both")]
    [string]$Orientation = "Landscape",       # each follows the phone's sensor; Both: as the phone's rotation setting allows
    [string]$Version = "1.0.0",
    [int]$VersionCode = 1,
    [string]$Validation,                      # the folder with libVkLayer_khronos_validation.so of this ABI: into the app
    [switch]$Shipping,                        # not for debugging: no options from Run-Android.ps1, as a store wants it
    [string]$BuildFolder,                     # default: build\Android\<abi>-<config>
    [string]$Output,                          # default: <BuildFolder>\app\MoravaPlayer.apk
    [string]$Template,                        # a folder (made anew) for the player template
    [string[]]$CMakeOptions = @()             # more options for the native code's CMake
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$onWindows = $env:OS -eq "Windows_NT"
$exe = if ($onWindows) { ".exe" } else { "" }

# The newest of the versions in a folder (finished ones: no previews and extensions, as android-37.2-beta3)
function Find-Newest([string]$folder, [string]$what)
{
    $found = Get-ChildItem $folder -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match "^(android-)?[0-9.]+$" } |
        Sort-Object { [version](($_.Name -replace "[^0-9.]", "").Trim(".") + $(if ($_.Name -notmatch "\.") { ".0" })) } | Select-Object -Last 1
    if (-not $found) { throw "No $what in '$folder': install it with Android Studio's SDK Manager" }
    return $found.FullName
}
# The version the app is tested with, else the newest
function Find-Tool([string]$folder, [string]$tested, [string]$what)
{
    $path = Join-Path $folder $tested
    if (Test-Path $path) { $path } else { Find-Newest $folder $what }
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
$ndk = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } else { Find-Tool (Join-Path $sdk "ndk") "28.2.13676358" "NDK" }
$buildTools = Find-Tool (Join-Path $sdk "build-tools") "36.1.0" "build tools"
$platform = Join-Path (Find-Tool (Join-Path $sdk "platforms") "android-36" "platform") "android.jar"
$ninja = (Get-Command ninja -ErrorAction SilentlyContinue).Source
if (-not $ninja) { $ninja = Join-Path (Find-Newest (Join-Path $sdk "cmake") "CMake (for its Ninja)") "bin/ninja$exe" }
$java = @($env:JAVA_HOME, "$env:ProgramFiles\Android\Android Studio\jbr") | Where-Object { $_ -and (Test-Path (Join-Path $_ "bin/javac$exe")) } | Select-Object -First 1
if (-not $java) { throw "No JDK found: set JAVA_HOME" }
$env:JAVA_HOME = $java
$javaExe = Join-Path $java "bin/java$exe"

# ---- The Java libraries
$libraryFolders = @(& (Join-Path $PSScriptRoot "Get-Libraries.ps1"))
$gameActivity = ($libraryFolders | Where-Object { (Split-Path $_ -Leaf) -like "games-activity-*" }).Replace("\", "/")

# ---- The native library
if (-not $BuildFolder) { $BuildFolder = Join-Path $repo "build/Android/$Abi-$Config" }
Invoke-Tool "cmake" (@("-G", "Ninja", "-S", $repo, "-B", $BuildFolder, "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_BUILD_TYPE=$Config",
    "-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake", "-DANDROID_ABI=$Abi", "-DANDROID_PLATFORM=android-29", "-DANDROID_STL=c++_shared",
    "-DMORAVA_GAME_ACTIVITY=$gameActivity", "--log-level=WARNING") + $CMakeOptions)
Invoke-Tool "cmake" @("--build", $BuildFolder, "--target", "MoravaPlayer")

# ---- The APK's parts
$app = Join-Path $BuildFolder "app"
if (Test-Path $app) { Remove-Item -Recurse -Force $app }
$libraries = Join-Path $app "lib/$Abi"
foreach ($folder in $libraries, "$app/assets", "$app/classes", "$app/R", "$app/libraries", "$app/dex", "$app/res/values") { New-Item -ItemType Directory -Force $folder | Out-Null }
$target = if ($Abi -eq "x86_64") { "x86_64-linux-android" } else { "aarch64-linux-android" }
$toolchain = Get-ChildItem (Join-Path $ndk "toolchains/llvm/prebuilt") -Directory | Select-Object -First 1 -ExpandProperty FullName
# (without its debug information, which stays in the build folder's: for ndk-stack)
Invoke-Tool "$toolchain/bin/llvm-strip$exe" @("--strip-unneeded", "-o", "$libraries/libMoravaPlayer.so", "$BuildFolder/libMoravaPlayer.so")
Copy-Item "$toolchain/sysroot/usr/lib/$target/libc++_shared.so" $libraries
if ($Validation) { Copy-Item (Join-Path $Validation "libVkLayer_khronos_validation.so") $libraries }
if ($Pack) { Copy-Item $Pack "$app/assets/Game.mpak" }

# ---- The game's scripts, compiled ahead. (The NDK's linker is found by its name, on the PATH)
if (-not $Scripts -and $Pack)
{
    $found = @(Get-ChildItem (Split-Path (Resolve-Path $Pack).Path) -Filter *.deps.json | ForEach-Object { $_.FullName -replace "\.deps\.json$", ".dll" } | Where-Object { Test-Path $_ })
    if ($found.Count -gt 1) { throw "More than one game's scripts beside the pack: name one with -Scripts ($($found -join ', '))" }
    if ($found.Count -eq 1) { $Scripts = $found[0] }
}
if ($Scripts -and $Scripts -ne "none")
{
    if (-not $ScriptCore)
    {
        $newest = Get-ChildItem (Join-Path $repo "build/*/Morava.ScriptCore.dll") |
            Sort-Object { $_.Directory.Name -ne "Debug" }, LastWriteTime | Select-Object -Last 1
        if (-not $newest) { throw "No Morava.ScriptCore.dll in build: build the engine first, or name its folder with -ScriptCore" }
        $ScriptCore = $newest.DirectoryName
    }
    $runtime = if ($Abi -eq "x86_64") { "linux-bionic-x64" } else { "linux-bionic-arm64" }
    $path = $env:PATH
    $env:PATH = "$toolchain/bin" + [System.IO.Path]::PathSeparator + $path
    try
    {
        Invoke-Tool "dotnet" @("publish", "$repo/ScriptCore/Aot/MoravaGameAot.csproj", "-c", "Release", "-r", $runtime, "--nologo", "-v", "q",
            "--artifacts-path", "$BuildFolder/scripts/$([System.IO.Path]::GetFileNameWithoutExtension($Scripts))", "-o", "$app/scripts", "-p:GameAssembly=$((Resolve-Path $Scripts).Path)", "-p:MoravaScriptCoreDir=$((Resolve-Path $ScriptCore).Path)/")
    }
    finally { $env:PATH = $path }
    Invoke-Tool "$toolchain/bin/llvm-strip$exe" @("--strip-unneeded", "-o", "$libraries/libMoravaGame.so", "$app/scripts/libMoravaGame.so")
    "Scripts: {0} -> libMoravaGame.so ({1:N1} MB)" -f $Scripts, ((Get-Item "$libraries/libMoravaGame.so").Length / 1MB)
}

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
if ($Icon)
{
    # (the phone shows the middle two thirds of an icon's front at most: the picture fills just those)
    New-Item -ItemType Directory -Force "$app/res/drawable-nodpi" | Out-Null
    Copy-Item $Icon "$app/res/drawable-nodpi/icon_picture.png"
    [System.IO.File]::WriteAllText("$app/res/drawable/icon_front.xml", "<?xml version=`"1.0`" encoding=`"utf-8`"?>`n<inset xmlns:android=`"http://schemas.android.com/apk/res/android`" android:drawable=`"@drawable/icon_picture`" android:inset=`"16.6%`" />`n", $utf8)
}

# ---- The APK: its resources and the pack, the Java classes, the native libraries. The pack and the libraries are stored as they are: the
#      player reads the pack in place, and the system maps the libraries from the APK
$raw = Join-Path $app "raw.apk"
Invoke-Tool "$buildTools/aapt2$exe" @("compile", "--dir", "$app/res", "-o", "$app/res.zip")
# The libraries' resources, which the app's own may replace, and a class R with the numbers of them all for each library: it asks its
# own for them. (What the libraries' manifests add isn't taken over: receivers and providers a game has no use for)
$resources = @()
$packages = @()
foreach ($folder in $libraryFolders)
{
    if (Test-Path "$folder/res")
    {
        $zip = "$app/libraries/$(Split-Path $folder -Leaf).zip"
        Invoke-Tool "$buildTools/aapt2$exe" @("compile", "--dir", "$folder/res", "-o", $zip)
        $resources += "-R", $zip
    }
    if ((Test-Path "$folder/R.txt") -and (Get-Item "$folder/R.txt").Length -gt 0)
    {
        $packages += ([xml][System.IO.File]::ReadAllText("$folder/AndroidManifest.xml")).manifest.package
    }
}
Invoke-Tool "$buildTools/aapt2$exe" (@("link", "-I", $platform, "--manifest", "$app/AndroidManifest.xml", "-A", "$app/assets", "-0", "mpak",
    "--rename-manifest-package", $Package, "--version-name", $Version, "--version-code", "$VersionCode", "--java", "$app/R",
    "--extra-packages", ($packages -join ":"), "--proguard", "$app/layouts.txt", "--emit-ids", "$app/ids.txt", "--auto-add-overlay", "-o", $raw) + $resources + @("-R", "$app/res.zip"))
$jars = @($libraryFolders | ForEach-Object { "$_/classes.jar" })
$sources = @("$source/java/com/moravaengine/player/MoravaActivity.java") + @(Get-ChildItem "$app/R" -Recurse -Filter *.java | ForEach-Object FullName)
Invoke-Tool (Join-Path $java "bin/javac$exe") (@("-nowarn", "-Xlint:-options", "-source", "11", "-target", "11", "-encoding", "UTF-8",
    "-classpath", ((@($platform) + $jars) -join [System.IO.Path]::PathSeparator), "-d", "$app/classes") + $sources)
Invoke-Tool (Join-Path $java "bin/jar$exe") @("--create", "--file", "$app/classes.jar", "-C", "$app/classes", ".")
# R8 leaves out what the app doesn't use, which is most of the libraries. layouts.txt: the classes only the resources name
$rules = @("--pg-conf", "$source/keep.txt", "--pg-conf", "$app/layouts.txt") + @($libraryFolders | Where-Object { Test-Path "$_/proguard.txt" } | ForEach-Object { "--pg-conf", "$_/proguard.txt" })
Invoke-Tool $javaExe (@("-cp", "$buildTools/lib/d8.jar", "com.android.tools.r8.R8", "--release", "--min-api", "29", "--lib", $platform, "--output", "$app/dex",
    "--map-diagnostics", "info", "none") +
    $rules + @("$app/classes.jar") + $jars)

# ---- The player template
if ($Template)
{
    if (Test-Path $Template) { Remove-Item -Recurse -Force $Template }
    New-Item -ItemType Directory -Force $Template | Out-Null
    Copy-Item -Recurse "$app/lib", "$app/libraries", "$app/ids.txt", "$app/dex/classes.dex", "$source/AndroidManifest.xml", "$source/res" $Template
    Remove-Item "$Template/lib/$Abi/libMoravaGame.so" -ErrorAction SilentlyContinue # (a game's, which the template hasn't got)
    Invoke-Tool "cmake" @("-DSOURCE_DIR=$($repo.Replace('\', '/'))", "-DANDROID_LIBRARIES=$((Split-Path $gameActivity).Replace('\', '/'))",
        "-DANDROID_NDK=$($ndk.Replace('\', '/'))", "-DOUTPUT=$((Resolve-Path $Template).Path.Replace('\', '/'))/THIRD_PARTY_NOTICES.txt",
        "-P", "$repo/cmake/ThirdPartyNotices.cmake")
}

# (jar: aapt compresses what it adds, and a phone refuses the app then)
Invoke-Tool (Join-Path $java "bin/jar$exe") @("--update", "--file", $raw, "--no-compress", "--no-manifest", "-C", "$app/dex", "classes.dex", "-C", $app, "lib")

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
