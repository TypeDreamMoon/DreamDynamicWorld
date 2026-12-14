#Requires -Version 7.0
<#
.SYNOPSIS
    Run the July storm in a separate showcase game at 30 fps. Save eight stills, or 1650 frames with -Capture.
.DESCRIPTION
    The camera, clock, and forced weather belong to this disposable game. Use a fresh output location or
    preserve any previous SHOW_Front_* shots before repeating a take. The game's log is the last output line.
    -LinesOnly returns the steps for another DreamWorld.Script runner. A custom -RecorderCommand must start
    recording immediately and let the script continue ticking. It replaces the stock parallel frame script.
.EXAMPLE
    pwsh -NoProfile -File Tools\Showcase\Invoke-ShowcaseFront.ps1 -Project I:\Host\DreamDynamicWorldTestHost.uproject
.EXAMPLE
    pwsh -NoProfile -File Tools\Showcase\Invoke-ShowcaseFront.ps1 -Capture -ResX 1280 -ResY 720
#>
[CmdletBinding()]
param(
    [string]$Project,
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [switch]$Capture,
    [string]$RecorderCommand,
    [switch]$LinesOnly
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Tour = Join-Path $PSScriptRoot 'tour_front.dws'
$Movie = $Capture -or $RecorderCommand
$StockRecorder = $Movie -and !$RecorderCommand
if ($StockRecorder) {
    $Recorder = Join-Path $PSScriptRoot 'front_capture.dws'
    $RecorderCommand = 'DreamWorld.Script "' + $Recorder + '"'
}
# A shot consumes one frame, a console command none. Let the next wait take that frame in the movie.
$ReplaceShot = $false
$Shots = 0
$Lines = foreach ($Line in Get-Content -LiteralPath $Tour -Encoding UTF8) {
    if ($Movie -and $Line -match '^shot SHOW_Front_') {
        if ($Shots -eq 0) { $RecorderCommand }
        ++$Shots
        $ReplaceShot = $true
    } elseif ($ReplaceShot) {
        if ($Line -notmatch '^wait (\d+)$') { throw "Expected a wait after shot $Shots." }
        'wait ' + ([int]$Matches[1] + 1)
        $ReplaceShot = $false
    } else {
        $Line
    }
}
if ($Movie -and ($ReplaceShot -or $Shots -ne 8)) { throw 'Expected eight timed stills.' }
if ($LinesOnly) { return $Lines }

$Runner = Join-Path $PSScriptRoot '..\TestHost\Invoke-DreamSkyScript.ps1'
$Params = @{
    Name = 'showcase_front'
    Map = '/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase'
    Lines = $Lines
    FixedFps = 30
    ResX = $ResX
    ResY = $ResY
    OffScreen = $true
    ExtraArgs = '-RenderOffScreen -NoLiveCoding -NoDreamShaderEditorBridge -NoP4 -ini:Game:[/Script/DreamWeatherFX.DreamWeatherFXSettings]:bWindCameraShake=False'
}
if ($Project) { $Params.Project = $Project }
$Run = @(& $Runner @Params)
if ($LASTEXITCODE -ne 0 -or !$Run.Count) { throw "Showcase front failed (exit $LASTEXITCODE). $($Run -join ' ')" }
$Log = $Run[-1]
& (Join-Path $PSScriptRoot 'Test-ShowcaseFront.ps1') -Log $Log -Capture:$StockRecorder
$Log
