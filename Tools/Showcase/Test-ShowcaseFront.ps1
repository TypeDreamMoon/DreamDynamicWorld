#Requires -Version 7.0
<#
.SYNOPSIS
    Check one tour_front run from its game log. -Capture also checks the stock frame recorder.
.DESCRIPTION
    Read the actual channels at the view, the surface simulation and the local bank. The preset
    in the header of DreamWeather.Dump describes the underlying schedule during a forced fade.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Log,
    [switch]$Capture
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Seconds = [ordered]@{ Clear = 0; Wind = 9; Drizzle = 12; Rain = 19; Peak = 28; Tail = 40; Stopped = 44; Clearing = 54 }
$Samples = @{}
$Current = $null
$Frames = 0
foreach ($Line in Get-Content -LiteralPath $Log -Encoding UTF8) {
    if ($Line -match 'Script: \[(\d+)\] mark Front_(\w+)\s*$') {
        $Stage = $Matches[2]
        if ($Samples.ContainsKey($Stage)) { throw "Duplicate front cue $Stage." }
        $Current = @{ Frame = [int]$Matches[1] }
        $Samples[$Stage] = $Current
    } elseif ($Capture -and $Line -match 'Script: frame SHOW_Front (\d+) dt ([\d.]+) at ') {
        if ([int]$Matches[1] -ne $Frames -or [Math]::Abs([double]$Matches[2] - 1/30) -gt 0.0001) {
            throw "Wrong index or time step at frame $Frames."
        }
        ++$Frames
    } elseif ($null -ne $Current) {
        if ($Line -match 'Dream\.Weather\.Channel\.(\w+)\s+(-?[\d.]+)\s*$') {
            $Current[$Matches[1]] = [double]$Matches[2]
        } elseif ($Line -match 'Surface: active 1, view wet ([\d.]+) water ([\d.]+)') {
            $Current.Wet = [double]$Matches[1]
            $Current.Water = [double]$Matches[2]
        } elseif ($Line -match 'Fog bank .* density ([\d.]+) now') {
            $Current.Bank = [double]$Matches[1]
        } elseif ($Line -match 'Weather on .* C, (\d+) modifiers') {
            $Current.Modifiers = [int]$Matches[1]
        }
    }
}

if ($Capture -and $Frames -ne 1650) { throw "Expected 1650 frame requests, found $Frames." }
foreach ($Stage in $Seconds.Keys) {
    if (!$Samples.ContainsKey($Stage)) { throw "Missing front cue $Stage." }
    $S = $Samples[$Stage]
    $Frame = $S.Frame - $Samples.Clear.Frame
    if ($Frame -ne 30 * $Seconds[$Stage]) { throw "$Stage arrived at frame $Frame." }
    if ($S.SnowRatio -gt 0.01) { throw "Unexpected snow during $Stage." }
}
$Clear = $Samples.Clear
$Wind = $Samples.Wind
$Drizzle = $Samples.Drizzle
$Rain = $Samples.Rain
$Peak = $Samples.Peak
$Tail = $Samples.Tail
$Stopped = $Samples.Stopped
$Clearing = $Samples.Clearing
if ($Clear.CloudCoverage -gt 0.25 -or $Clear.Precipitation -gt 0.01 -or $Clear.Wet -gt 0.05) {
    throw 'The take must open on dry ground under a clear sky.'
}
if ($Wind.Wind -lt $Clear.Wind + 0.1 -or $Wind.CloudCoverage -lt 0.7 -or $Wind.Precipitation -gt 0.01) {
    throw 'Wind and cloud must build before it rains.'
}
if ($Drizzle.Precipitation -lt 0.04 -or $Drizzle.Precipitation -gt 0.22 -or $Rain.Precipitation -lt 0.45 -or $Rain.Precipitation -gt 0.65) {
    throw 'Expected separate drizzle and steady rain.'
}
if ($Peak.Precipitation -lt 0.85 -or $Peak.CloudDarkness -lt 0.7 -or $Peak.Lightning -lt 0.7 -or $Peak.Wet -lt 0.8) {
    throw 'Expected a dark thunderstorm over soaked ground.'
}
if ($Tail.Precipitation -lt 0.05 -or $Tail.Precipitation -gt 0.25 -or $Tail.Lightning -gt 0.01) {
    throw 'Expected light rain after the thunder.'
}
if ($Stopped.Precipitation -gt 0.01 -or $Stopped.CloudCoverage -lt 0.75 -or $Clearing.Precipitation -gt 0.01 -or
    $Clearing.CloudCoverage -gt 0.5 -or $Clearing.CloudDarkness -gt 0.18) {
    throw 'Rain must stop before the sky clears.'
}
if ($Clearing.Wet -lt 0.25 -or $Clearing.Water -lt 0.01 -or $Clearing.Bank -le 0.01 -or $Clearing.Bank -ge $Peak.Bank) {
    throw 'Expected lingering water and a thinner low fog bank after the rain.'
}
if ($Samples.Released.Modifiers -ne 0) { throw 'The weather override was left active.' }
'Front passed with {0} cues, peak rain {1:F2}, final wetness {2:F2}, water {3:F2}, fog bank {4:F3}.' -f
    $Seconds.Count, $Peak.Precipitation, $Clearing.Wet, $Clearing.Water, $Clearing.Bank
