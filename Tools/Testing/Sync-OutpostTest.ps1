# Brings the Outpost test copy up to date with Projects/Outpost: assets, settings, levels, scripts and the Greybox scene.
# The copy keeps its own project file (name OutpostPlayerTest: its own settings, a window) and its own test scripts
# (PlayerTest.cs beside the game's), and its Greybox gets the test's entities: the training dummies (Phase 5.4: only in
# the tests, from Outpost_Dummies.mscene-part beside this script), the low slab the crouch test walks under
# (TestSlab), the test driver (PlayerTest), which drives the player through a timed list of commands and logs PASS/FAIL
# (Run-Engine.ps1 counts them), and a walker on the navmesh (Test Walker, Phase 4.1: a character with a Nav Agent).
#
#   .\Tools\Testing\Sync-OutpostTest.ps1 [-Copy D:\Workspace\Temp\OutpostPlayerTest]
#
# Then build its scripts and run it in the editor with Play:
#
#   dotnet build <copy>\Scripts\Outpost.csproj -p:MoravaScriptCoreDir=D:\Workspace\MoravaEngine\build\Debug\
#   .\Tools\Testing\Run-Engine.ps1 -Editor -Play -Project <copy>\Outpost.mproject -Seconds 300 -DebugOverlay
#
# The firefight in the base (Phase 9, -Fight): then Build Game of the copy, its exe with --scene Scenes/Base.mscene (the README)
#
# One section only (the README): $env:OUTPOST_TEST_START = "Sidearms", "Sniper", "Sights", "Health", "Hud", "Map", "Navigation", "Lift", "Guards", "Fight", "Bodies", "Tactics", "Budget" or "Menus" before the run
param(
    [string]$Copy = "D:\Workspace\Temp\OutpostPlayerTest",
    # Phase 9: the copy's Base with FightTest (the copy's Scripts\FightTest.cs), the firefight the budget is measured in
    # (Phase 10.1: BaseNight too)
    [switch]$Fight,
    # Phase 10.2: any test script of the copy's (Scripts\<Class>.cs) put in the copy's Base and BaseNight as -Fight puts
    # FightTest (e.g. -BaseTest RocksTest: the west rocks' climb); -Fight is -BaseTest FightTest
    [string]$BaseTest
)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Join-Path $repo "Projects\Outpost"
if (-not (Test-Path (Join-Path $Copy "Outpost.mproject")) -or -not (Test-Path (Join-Path $Copy "Scripts\PlayerTest.cs")))
{
    throw "No test copy at '$Copy' (Outpost.mproject with Scripts\PlayerTest.cs)"
}
if ((Get-Content (Join-Path $Copy "Outpost.mproject") -Raw) -notmatch "Name: OutpostPlayerTest")
{
    throw "The copy's project must be named OutpostPlayerTest (else it shares the game's settings)"
}

foreach ($folder in "Assets", "Settings", "Levels")
{
    if (Test-Path (Join-Path $source $folder))
    {
        # /MIR: the copy's folder as the project's (files removed there go here too); robocopy's exit codes below 8 are success
        robocopy (Join-Path $source $folder) (Join-Path $Copy $folder) /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
    }
}
# The game's scripts, not their build output nor the copy's test scripts (no /MIR: PlayerTest.cs stays)
robocopy (Join-Path $source "Scripts") (Join-Path $Copy "Scripts") *.cs /S /XD bin obj /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy Scripts failed ($LASTEXITCODE)" }

# The scene: the game's, with the test's entities added at the end of its list
$test = @"
  - ID: 1901
    Name: TestSlab
    Parent: 0
    Transform:
      Translation: [3.25, 1.5, 11.5]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Collider:
      Shape: Box
      Offset: [0, 0, 0]
      HalfExtents: [1.25, 0.1, 3]
      Radius: 1
      HalfHeight: 0
      Friction: 0.5
      Restitution: 0
      IsTrigger: false
  - ID: 1902
    Name: PlayerTest
    Parent: 0
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Script:
      Class: Outpost.PlayerTest
  - ID: 1903
    Name: Test Walker
    Parent: 0
    Transform:
      Translation: [-30, 0.05, 30]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    CharacterController:
      Height: 1.8
      Radius: 0.3
      Offset: [0, 0.9, 0]
      MaxSlopeDegrees: 45
      StepHeight: 0.35
      Mass: 70
      PushStrength: 100
    NavAgent:
      Speed: 2.5
      Acceleration: 8
      StoppingDistance: 0.2
      Avoidance: Medium
"@
$scene = [System.IO.File]::ReadAllText((Join-Path $source "Scenes\Greybox.mscene"))
if ($scene.Contains("Name: PlayerTest")) { throw "The game's Greybox already has a PlayerTest" }
# The training dummies (Phase 5.4: only in the tests): Outpost_Dummies.mscene-part's entities, its comment lines left out
$dummies = (Get-Content (Join-Path $PSScriptRoot "Outpost_Dummies.mscene-part") | Where-Object { $_ -notmatch "^#" }) -join "`r`n"
if ($scene.Contains("Name: Dummy_1")) { throw "The game's Greybox has the dummies again (they are the test's: Outpost_Dummies.mscene-part)" }
$scene = $scene.TrimEnd() + "`r`n" + $dummies.TrimEnd() + "`r`n" + ($test -replace "`r?`n", "`r`n") + "`r`n"
New-Item -ItemType Directory -Force -Path (Join-Path $Copy "Scenes") | Out-Null
[System.IO.File]::WriteAllText((Join-Path $Copy "Scenes\Greybox.mscene"), $scene)
# The main menu (Phase 3.3) as it is: the pause menu's Main Menu loads it; the greybox's navmesh (Phase 4.1: the test's
# walker and paths; baked without the TestSlab, which the navmesh then calls out of date)
foreach ($file in "MainMenu.mscene", "MainMenu.mscene.meta", "Greybox.mnav")
{
    if (Test-Path (Join-Path $source "Scenes\$file")) { Copy-Item (Join-Path $source "Scenes\$file") (Join-Path $Copy "Scenes\$file") -Force }
}
# The main menu gets the test's MenuTest (the copy's Scripts\MenuTest.cs): after the menus the test goes to the main menu,
# and MenuTest chooses Play there, so the greybox loads a second time in the run (its doors and lift checked again)
$menuPath = Join-Path $Copy "Scenes\MainMenu.mscene"
if ((Test-Path $menuPath) -and (Test-Path (Join-Path $Copy "Scripts\MenuTest.cs")))
{
    $menuTest = @"
  - ID: 2599
    Name: MenuTest
    Parent: 0
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Script:
      Class: Outpost.MenuTest
      Fields:
        Menu: {Entity: 2500}
"@
    $menu = [System.IO.File]::ReadAllText($menuPath)
    # (Phase 7.2: the game's Play loads the base; the test's plays the greybox, where its sections are)
    $menu = $menu.Replace("PlayScene: {String: Scenes/Base.mscene}", "PlayScene: {String: Scenes/Greybox.mscene}")
    $menu = $menu.TrimEnd() + "`r`n" + ($menuTest -replace "`r?`n", "`r`n") + "`r`n"
    [System.IO.File]::WriteAllText($menuPath, $menu)
}
# The base (Phase 9): the game's, with FightTest (or -BaseTest's class) at the end, and its navmesh; the copy's project
# lists it by the base's ID
if ($Fight -and -not $BaseTest) { $BaseTest = "FightTest" }
if ($BaseTest)
{
    if (-not (Test-Path (Join-Path $Copy "Scripts\$BaseTest.cs"))) { throw "No $BaseTest.cs in the copy's Scripts" }
    $fightTest = @"
  - ID: 1902
    Name: $BaseTest
    Parent: 0
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Script:
      Class: Outpost.$BaseTest
"@
    $base = [System.IO.File]::ReadAllText((Join-Path $source "Scenes\Base.mscene"))
    if ($base -match "(?m)^  - ID: 1902\r?$") { throw "The game's Base has an entity 1902 already: give $BaseTest another ID" }
    $base = $base.TrimEnd() + "`r`n" + ($fightTest -replace "`r?`n", "`r`n") + "`r`n"
    [System.IO.File]::WriteAllText((Join-Path $Copy "Scenes\Base.mscene"), $base)
    foreach ($file in "Base.mscene.meta", "Base.mnav") { Copy-Item (Join-Path $source "Scenes\$file") (Join-Path $Copy "Scenes\$file") -Force }
    $id = ((Get-Content (Join-Path $source "Scenes\Base.mscene.meta")) | Select-String "ID: (\d+)").Matches[0].Groups[1].Value
    $projectFile = Join-Path $Copy "Outpost.mproject"
    $project = [System.IO.File]::ReadAllText($projectFile)
    $project = [regex]::Replace($project, "\{File: Scenes/Base.mscene, FileID: \d+\}", "{File: Scenes/Base.mscene, FileID: $id}")
    [System.IO.File]::WriteAllText($projectFile, $project)
    Write-Host "Base with $BaseTest"
}
# The base by night (Phase 10.1): as the game has it (made from the base by make_variant.py), its .meta and its navmesh;
# the copy's project lists it by its ID (Build Game)
if (Test-Path (Join-Path $source "Scenes\BaseNight.mscene"))
{
    foreach ($file in "BaseNight.mscene", "BaseNight.mscene.meta", "BaseNight.mnav") { Copy-Item (Join-Path $source "Scenes\$file") (Join-Path $Copy "Scenes\$file") -Force }
    if ($BaseTest)
    {
        # (the firefight by night too)
        $night = [System.IO.File]::ReadAllText((Join-Path $source "Scenes\BaseNight.mscene"))
        $night = $night.TrimEnd() + "`r`n" + ($fightTest -replace "`r?`n", "`r`n") + "`r`n"
        [System.IO.File]::WriteAllText((Join-Path $Copy "Scenes\BaseNight.mscene"), $night)
        Write-Host "BaseNight with $BaseTest"
    }
    $id = ((Get-Content (Join-Path $source "Scenes\BaseNight.mscene.meta")) | Select-String "ID: (\d+)").Matches[0].Groups[1].Value
    $projectFile = Join-Path $Copy "Outpost.mproject"
    $project = [System.IO.File]::ReadAllText($projectFile)
    if ($project -match "\{File: Scenes/BaseNight.mscene, FileID: \d+\}")
    {
        $project = [regex]::Replace($project, "\{File: Scenes/BaseNight.mscene, FileID: \d+\}", "{File: Scenes/BaseNight.mscene, FileID: $id}")
    }
    else
    {
        $project = [regex]::Replace($project, "(?m)^(\s*)(- \{File: Scenes/Base.mscene, FileID: \d+\})(\r?\n)", "`$1`$2`$3`$1- {File: Scenes/BaseNight.mscene, FileID: $id}`$3")
    }
    [System.IO.File]::WriteAllText($projectFile, $project)
}
Write-Host "OutpostPlayerTest synced from $source (Greybox with TestSlab and PlayerTest)"
exit 0
