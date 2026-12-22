param(
    [string]$Engine = 'D:\ue5\UE_5.8',
    [ValidateRange(1,240)][int]$Fps = 60,
    [string[]]$Cases = @(
        'Migration',
        'LadderInterrupt',
        'AbilityCancel',
        'ActionOwnership',
        'FlowLadder',
        'FlowWall',
        'PlayCourse',
        'PlayLadder',
        'ExtendedLadder',
        'LadderEntryVariants',
        'PlayWalls',
        'PlaySideWallRun',
        'PlayGap',
        'PlayDownSlide',
        'PlayDownSlideOpposite',
        'PlaySlopeSlideRunOut',
        'PlaySlopeSlideCliffLaunch',
        'PlayRopeSwing'
    )
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$editor = Join-Path $Engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $root 'PhantomZeroAction.uproject'
$dir = Join-Path $root ("Saved/Logs/Traversal-{0}-{1}fps" -f (Get-Date -Format yyyyMMdd-HHmmss-fff),$Fps)
New-Item -ItemType Directory -Path $dir -Force | Out-Null
$failed = @()
foreach ($case in $Cases) {
    if ($case -notmatch '^[a-zA-Z0-9_]+$') { throw "Invalid test name $case" }
    $log = Join-Path $dir "$case.log"
    $path = "PhantomZeroAction.Traversal.$case"
    # Each route expects the original map, pawn and input state.
    & $editor $project /Game/Traversal/Maps/L_TraversalTest -game -unattended -nosound -nullrhi -stdout -UseFixedTimeStep "-FPS=$Fps" "-ExecCmds=Automation RunTests $path" '-TestExit=Automation Test Queue Empty' "-abslog=$log" | Out-Null
    $exitCode = $LASTEXITCODE
    $ok = $exitCode -eq 0 -and (Test-Path $log) -and
        (Select-String -Path $log -SimpleMatch "Result={Success} Name={$case} Path={$path}" -Quiet) -and
        !(Select-String -Path $log -SimpleMatch 'Result={Fail}' -Quiet)
    if ($ok) { Write-Host "PASS $case" }
    else { $failed += $case; Write-Warning "FAIL $case ($exitCode) $log" }
}
Write-Host "Logs $dir"
if ($failed.Count) { throw "Failed or missing results $($failed -join ', ')" }
