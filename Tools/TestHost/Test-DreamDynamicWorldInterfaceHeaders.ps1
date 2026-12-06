<#
.SYNOPSIS
    Checks, without building, that DreamDynamicWorldInterface's public headers stand on their own.

.DESCRIPTION
    What another plugin or a project sees of DreamDynamicWorld is the interface module's Public folder. Those headers
    may include only the engine's Core, CoreUObject and Engine headers and one another, and may name none of the
    plugin's own types (FDream*, UDream*, ADream*, EDream*, IDream*): a user of the interface depends on the
    interface module alone. The probe plugin in the test host (Template/Plugins/DDWInterfaceProbe) proves the same
    by building; this finds it in a second, before a build.

    Exit code 0 when clean, 1 when not.

.EXAMPLE
    pwsh -NoProfile -File Tools\TestHost\Test-DreamDynamicWorldInterfaceHeaders.ps1
#>
[CmdletBinding()]
param(
    # The plugin's root (defaults to the one this script is in).
    [string]$PluginRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
)

$ErrorActionPreference = 'Stop'
$Public = Join-Path $PluginRoot 'Source\DreamDynamicWorldInterface\Public'
if (-not (Test-Path $Public)) { Write-Host "No $Public." -ForegroundColor Red; exit 1 }

$Headers = @(Get-ChildItem -Path $Public -Filter '*.h' -File)
$Own = @($Headers | ForEach-Object { $_.Name })
# Engine headers the public headers may use (Core, CoreUObject, Engine only).
$Allowed = @(
    'CoreMinimal.h',
    'Kismet/BlueprintFunctionLibrary.h',
    'Subsystems/WorldSubsystem.h',
    'UObject/Object.h',
    'Containers/ArrayView.h',
    'Templates/SharedPointer.h',
    'Delegates/Delegate.h'
)

$Problems = New-Object System.Collections.Generic.List[string]
foreach ($Header in $Headers)
{
    $Lines = Get-Content $Header.FullName
    for ($i = 0; $i -lt $Lines.Count; $i++)
    {
        $Line = $Lines[$i]
        $Where = "$($Header.Name):$($i + 1)"
        if ($Line -match '^\s*#\s*include\s+"([^"]+)"')
        {
            $Include = $Matches[1]
            if ($Include -like '*.generated.h') { continue }
            if ($Own -contains $Include) { continue }
            if ($Allowed -contains $Include) { continue }
            $Problems.Add("${Where}: includes $Include (not the interface's own, nor an allowed engine header)")
        }
        # Comments may mention anything; code may not name the plugin's own types.
        $Code = ($Line -replace '//.*$', '') -replace '/\*.*?\*/', ''
        if ($Code -match '^\s*\*') { continue }
        foreach ($Match in [regex]::Matches($Code, '\b[FUAEI]Dream[A-Z]\w*'))
        {
            $Problems.Add("${Where}: names $($Match.Value) (one of the plugin's own types)")
        }
    }
}

if ($Problems.Count -gt 0)
{
    $Problems | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    Write-Host "DreamDynamicWorldInterface headers: $($Problems.Count) problem(s) in $($Headers.Count) header(s)." -ForegroundColor Red
    exit 1
}
Write-Host "DreamDynamicWorldInterface headers: $($Headers.Count) header(s), clean." -ForegroundColor Green
exit 0
