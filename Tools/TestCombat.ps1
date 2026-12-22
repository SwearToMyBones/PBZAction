param([string]$Engine = 'D:\ue5\UE_5.8')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$editor = Join-Path $Engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $root 'PhantomZeroAction.uproject'
$logs = Join-Path $root ("Saved/Logs/Combat-{0}" -f (Get-Date -Format yyyyMMdd-HHmmss-fff))
New-Item -ItemType Directory -Path $logs | Out-Null
Write-Host "Logs $logs"

function Invoke-CombatSuite {
    param([string]$Name, [string]$Filter, [string[]]$Expected, [switch]$Game)
    $log = Join-Path $logs "$Name.log"
    $mode = @()
    if ($Game) { $mode = @('/Game/Traversal/Maps/L_TraversalTest','-game','-Benchmark','-FPS=60') }
    & $editor $project @mode -unattended -nosound -nullrhi -nosplash -stdout "-ExecCmds=Automation RunTests $Filter;Quit" '-TestExit=Automation Test Queue Empty' "-abslog=$log" | Out-Null
    $exitCode = $LASTEXITCODE
    $results = Select-String -Path $log -SimpleMatch 'Test Completed. Result='
    if ($exitCode -ne 0 -or ($results.Line -match 'Result=\{Fail\}')) { throw "Failure in $log ($exitCode)" }
    foreach ($test in $Expected) {
        if (!($results.Line -match [regex]::Escape("Result={Success} Name={$test} "))) {
            throw "Missing success for $test in $log"
        }
    }
    Write-Host "PASS $Name ($($results.Count))"
}

Invoke-CombatSuite -Name Arena -Filter 'PhantomZeroAction.Combat.' -Game -Expected @(
    'PlayHeiMoShangArena','PlayChiRenArena','PlayBaiYingArena','PlayBaiShanArena',
    'PlayJueYingArena','PlayZhanMaArena','PlayMultiWeaponSwitchArena')
# Do not invoke UI capture commands in headless regression runs.
Invoke-CombatSuite -Name Plugin -Filter 'PBZCombat.+PBZCombatEditor.Phase4.SkillTimelineEditorWorkflow+PBZCombatEditor.Phase5.ComboTreeAndMonitorWorkflow' -Expected @(
    'AttributeSetHealthAndPosture','InputResolverArbitration','ComboStateMachineAndBuffer',
    'MultiWeaponHotSwap','TimelineTasksAndParrySettlement','SkillTimelineEditorWorkflow','ComboTreeAndMonitorWorkflow')
