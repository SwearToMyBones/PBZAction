param(
    [string]$Engine = 'D:\ue5\UE_5.8',
    [ValidateSet('All','Pole','Side','Gap','Down','Slope','Rope')][string]$Route = 'All',
    [ValidateRange(1,240)][int]$Fps = 30,
    [switch]$LogicOnly,
    [switch]$ObserveTransfer,
    [switch]$EveryFrame
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$editor = Join-Path $Engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $root 'PhantomZeroAction.uproject'
$id = 'WeaponTerrain-' + (Get-Date -Format yyyyMMdd-HHmmss-fff)
$log = Join-Path $root "Saved/Logs/$id.log"
$routes = if ($Route -eq 'All') { 'Down','Gap','Pole','Rope','Side','Slope' } else { $Route }
$prefix = 'PhantomZeroAction.WeaponTerrain.'
$filter = if ($Route -eq 'All') { $prefix } else { "$prefix$Route." }
$render = @('-RenderOffscreen','-Windowed','-ResX=800','-ResY=450','-TerrainFrames')
if ($LogicOnly) { $render = @('-NullRHI') }
elseif ($EveryFrame) { $render += '-TerrainFull' }

if ($ObserveTransfer) { $render += '-ObserveTransfer' }
Write-Host "Log $log"
if (!$LogicOnly) { Write-Host "Frames $root/Saved/TerrainQA/$id" }
& $editor $project /Game/Traversal/Maps/L_TraversalTest -game -NoSound -Unattended -NoSplash -stdout `
    -UseFixedTimeStep "-FPS=$Fps" @render "-TerrainRun=$id" "-AbsLog=$log" `
    "-ExecCmds=Automation RunTests $filter;Quit" '-TestExit=Automation Test Queue Empty' | Out-Null
$code = $LASTEXITCODE
$output = Get-Content -LiteralPath $log -Raw
$missing = foreach ($r in $routes) {
    foreach ($slot in 1..6) {
        $case = "$prefix$r.Slot$slot"
        if (!$output.Contains("Result={Success} Name={Slot$slot} Path={$case}")) { $case }
        if (!$LogicOnly -and !(Test-Path "$root/Saved/TerrainQA/$id/$r$slot/*_4_10.png")) { "$case (no traversal frame)" }
    }
}
if ($missing -or $code -ne 0 -or $output.Contains('Result={Fail}')) {
    throw "Exit $code. Failed or missing $($missing -join ', '). See $log"
}
Write-Host "PASS $filter $(@($routes).Count * 6)"
