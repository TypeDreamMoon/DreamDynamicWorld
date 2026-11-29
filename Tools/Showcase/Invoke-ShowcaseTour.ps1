<#
.SYNOPSIS
    Shot tour of the showcase levels (Setup -WorldShowcase): every weather of the schedule, snow and dust by day, frost,
    black ice and rime on a winter morning, a storm by night, the far land with the aerial perspective and the height fog each on and off,
    the sky's optics, and the dusk sequence, off screen at 1920x1080; on request (-Parts lens) the sun walking out of the view
    with the lens leak and the dirt on.

.DESCRIPTION
    Runs tour_schedule.dws, tour_forced.dws, tour_cold.dws, tour_far.dws and tour_optics.dws (and tour_lens.dws with -Parts
    lens) on Lvl_DreamWorldShowcase and tour_dusk.dws on Lvl_DreamWorldShowcaseDusk through
    Tools/TestHost/Invoke-DreamSkyScript.ps1. The shots land in
    <host>/Saved/Screenshots/<platform>/DreamWorld as SHOW_<weather>_<view>.png, SHOW_Far_<weather>_<Ap..>_<Fog..>.png,
    SHOW_Optics_<name>[_Off].png, LENS_<weather>_<view>.png and SHOW_Dusk_<nn>.png; Make-ShowcaseSheet.py tiles them into overviews.

.EXAMPLE
    pwsh -NoProfile -File Tools\Showcase\Invoke-ShowcaseTour.ps1 -Project <host>\DreamDynamicWorldTestHost.uproject
#>
[CmdletBinding()]
param(
    [string]$Project,
    [string[]]$Parts = @('schedule', 'forced', 'cold', 'far', 'optics', 'dusk')
)
$Runner = Join-Path $PSScriptRoot '..\TestHost\Invoke-DreamSkyScript.ps1'
foreach ($Part in $Parts)
{
    $Map = if ($Part -eq 'dusk') { '/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcaseDusk' } else { '/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase' }
    $Splat = @{ Script = (Join-Path $PSScriptRoot "tour_$Part.dws"); Name = "showcase_$Part"; Map = $Map; FixedFps = 30; ResX = 1920; ResY = 1080; OffScreen = $true; Force = $true }
    if ($Project) { $Splat.Project = $Project }
    & $Runner @Splat
}
