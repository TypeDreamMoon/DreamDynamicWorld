<#
.SYNOPSIS
    Builds the DreamDynamicWorld test host and runs the plugin's automation tests headlessly.

.DESCRIPTION
    Runs at below-normal priority with no window (-nullrhi), so it can run while the machine is in use.
    The report lands in <host>/Saved/DreamDynamicWorldTests/<stamp>/ (index.json + the run's log); a summary
    of passed / failed tests is printed at the end.

    The editor starts from a window layout of the run's own (DreamDynamicWorldTests-<stamp>.ini in the run's folder,
    passed with -EditorLayoutINI), a file that does not exist yet, so it opens with the engine's default layout: the
    Dream World Panel is not open, and the panel's tests (DreamWorld.Tuning.*) can begin. -SharedLayout starts it with
    the layout every editor shares instead; with the panel open there, those tests do not begin. The summary says how
    many tests the open panel held back, and which. What the editor leaves of the run's own layout in the user's
    settings (UnrealEngine/Editor/DreamDynamicWorldTests-<stamp>.json, not there before the run) is deleted.

    Exit codes: 0 every test passed; 1 the build failed or the editor never reported; 2 a test failed.

.EXAMPLE
    pwsh -NoProfile -File Tools\TestHost\Invoke-DreamDynamicWorldTests.ps1 -Project <host>\DreamDynamicWorldTestHost.uproject
    pwsh -NoProfile -File Tools\TestHost\Invoke-DreamDynamicWorldTests.ps1 -Project <host>\DreamDynamicWorldTestHost.uproject -NoBuild -Filter DreamWorld.Clock
#>
[CmdletBinding()]
param(
    # The host's .uproject. Defaults to the project two folders above this plugin.
    [string]$Project,

    # Automation filter (prefix). The plugin's tests live under DDW.Interface., DreamWind., DreamWorld., DreamSky., DreamWeather. and the others below
    [string[]]$Filter = @('DDW.Interface.', 'DreamWind.', 'DreamWorld.', 'DreamSky.', 'DreamWeather.', 'DreamCloud.', 'DreamSurface.', 'DreamAtmosphere.', 'DreamWater.'),

    # The engine root. Defaults to the one recorded in the host's .dreamdynamicworld-testhost.json.
    [string]$EngineRoot,

    # Skip the build.
    [switch]$NoBuild,

    # Start the editor with the window layout every editor shares, not one of the run's own.
    [switch]$SharedLayout
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

try { [System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal' } catch { }

if ([string]::IsNullOrWhiteSpace($Project))
{
    $HostRoot = Split-Path (Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent) -Parent
    $Project = Get-ChildItem -Path $HostRoot -Filter '*.uproject' | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $Project -or -not (Test-Path $Project)) { Write-Host 'FAILED: no host .uproject; pass -Project.' -ForegroundColor Red; exit 1 }
$Project = [System.IO.Path]::GetFullPath($Project)
$HostRoot = Split-Path $Project -Parent
$ProjectName = [System.IO.Path]::GetFileNameWithoutExtension($Project)

if ([string]::IsNullOrWhiteSpace($EngineRoot))
{
    $Record = Join-Path $HostRoot '.dreamdynamicworld-testhost.json'
    if (Test-Path $Record) { $EngineRoot = (Get-Content $Record -Raw | ConvertFrom-Json).engine }
}
if ([string]::IsNullOrWhiteSpace($EngineRoot)) { Write-Host 'FAILED: no engine; pass -EngineRoot.' -ForegroundColor Red; exit 1 }

# The derived data caches live off the system drive (user environment); a process started from a shell that
# predates that setting would otherwise rebuild them under the default location.
foreach ($Name in 'UE-ZenDataPath', 'UE-LocalDataCachePath')
{
    $Value = [Environment]::GetEnvironmentVariable($Name, 'User')
    if ($Value) { [Environment]::SetEnvironmentVariable($Name, $Value, 'Process') }
}

$Stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$RunDir = Join-Path $HostRoot "Saved\DreamDynamicWorldTests\$Stamp"
New-Item -ItemType Directory -Force -Path $RunDir | Out-Null

# The window layout. The panel's tests do not begin while the Dream World Panel is open in the editor, and the layout
# every editor shares may have it open: by default the run has a layout of its own, a file that does not exist yet.
# The editor reads a layout from <user settings>/UnrealEngine/Editor/<name>.json before the .ini, so a .json already
# there under the run's name would be used in its place: then nothing starts.
$LayoutArgument = ''
$LayoutIni = $null
$LayoutJson = $null
if ($SharedLayout)
{
    Write-Host '== Layout: the one every editor shares (-SharedLayout); with the Dream World Panel open in it, the panel''s tests do not begin' -ForegroundColor Yellow
}
else
{
    $LayoutName = "DreamDynamicWorldTests-$Stamp"
    $LayoutIni = Join-Path $RunDir "$LayoutName.ini"
    $LayoutJson = Join-Path $env:LOCALAPPDATA "UnrealEngine\Editor\$LayoutName.json"
    if (Get-Item -LiteralPath $LayoutJson -Force -ErrorAction SilentlyContinue)
    {
        Write-Host "FAILED: $LayoutJson is there already, and the editor would read it in place of the run's own layout." -ForegroundColor Red
        exit 1
    }
    $LayoutArgument = " -EditorLayoutINI=`"$LayoutIni`""
    Write-Host "== Layout: the run's own, $LayoutName (the engine's default)" -ForegroundColor Cyan
}

if (-not $NoBuild)
{
    Write-Host "== Build (${ProjectName}Editor)" -ForegroundColor Cyan
    $BuildLog = Join-Path $RunDir 'build.log'
    # UBT keeps its list of source files while no source folder is newer than its makefile, and takes a folder's time
    # from its parent's listing. On NTFS that entry can lag behind the folder itself: after a git switch adds a file to
    # a folder that already held some, the listing still has the folder's old time until the folder is opened, and UBT
    # builds without the new file. Reading each source folder's own time first brings the listings up to date.
    # (Some 600 folders in a test host, a fifth of a second.)
    $SourceTops = @(Get-ChildItem -LiteralPath $HostRoot -Directory | Where-Object Name -in 'Source', 'Plugins')
    @($SourceTops) + @($SourceTops | Get-ChildItem -Directory -Recurse -ErrorAction SilentlyContinue) | ForEach-Object { [void][IO.File]::GetLastWriteTimeUtc($_.FullName) }
    & (Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat') "${ProjectName}Editor" Win64 Development "-Project=$Project" -WaitMutex -NoHotReloadFromIDE -NoEngineChanges *> $BuildLog
    if ($LASTEXITCODE -ne 0)
    {
        Select-String -Path $BuildLog -Pattern 'error ' | Select-Object -First 30 | ForEach-Object { Write-Host $_.Line }
        Write-Host "FAILED: build (log $BuildLog)" -ForegroundColor Red
        exit 1
    }
}

Write-Host '== Tests' -ForegroundColor Cyan
$Editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$Log = Join-Path $RunDir 'editor.log'
# (pwsh -File hands -Filter a,b over as one string: split it.)
$Tests = (@($Filter | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ }) -join '+')
$Arguments = "`"$Project`" -ExecCmds=`"Automation RunTests $Tests`" -TestExit=`"Automation Test Queue Empty`" -ReportExportPath=`"$RunDir`" -abslog=`"$Log`" -nullrhi -unattended -nopause -nosplash -nosound -NoDreamShaderEditorBridge$LayoutArgument"
$Process = Start-Process -FilePath $Editor -ArgumentList $Arguments -PassThru -WindowStyle Hidden
try { $Process.PriorityClass = 'BelowNormal' } catch { }
$Process.WaitForExit()

$Index = Join-Path $RunDir 'index.json'
if (-not (Test-Path $Index)) { Write-Host "FAILED: no report (log $Log)" -ForegroundColor Red; exit 1 }

$Report = Get-Content $Index -Raw -Encoding UTF8 | ConvertFrom-Json
$Passed = @($Report.tests | Where-Object { $_.state -eq 'Success' })
$Failed = @($Report.tests | Where-Object { $_.state -ne 'Success' })
foreach ($Test in $Failed)
{
    Write-Host "  FAIL $($Test.fullTestPath)" -ForegroundColor Red
    foreach ($Entry in @($Test.entries) | Where-Object { $_.event.type -ne 'Info' } | Select-Object -First 6)
    {
        Write-Host "       $($Entry.event.message)"
    }
}

# What a panel test reports when the panel is open (FTestLevel in Source/DreamWorldEditor/Private/Tests/
# DreamTuningPanelTests.cpp): the two must stay alike.
$PanelOpen = 'the Dream World Panel is open in this editor'
$HeldBack = @($Report.tests | Where-Object { @(@($_.entries) | Where-Object { ([string]$_.event.message).Contains($PanelOpen) }).Count -gt 0 })
Write-Host "  held back by the open Dream World Panel: $($HeldBack.Count)"
foreach ($Test in $HeldBack) { Write-Host "       $($Test.fullTestPath)" }
if ($HeldBack.Count -gt 0) { Write-Host '  close the panel, or run without -SharedLayout' -ForegroundColor Yellow }
if ($LayoutIni)
{
    # The editor may leave the run's layout in <user settings>/UnrealEngine/Editor/<name>.json as it quits: one more file
    # each run. It was not there before the run (checked above), so it is the run's own: deleted, by its full name, and
    # only when it is a plain file (not a link).
    $Left = Get-Item -LiteralPath $LayoutJson -Force -ErrorAction SilentlyContinue
    if (-not $Left) { Write-Host "  layout: $LayoutIni; the editor left no $LayoutJson" }
    elseif ($Left.PSIsContainer -or ($Left.Attributes -band [System.IO.FileAttributes]::ReparsePoint))
    {
        Write-Host "  layout: $LayoutIni; $LayoutJson is not a plain file, left as it is" -ForegroundColor Yellow
    }
    else
    {
        Remove-Item -LiteralPath $LayoutJson -Force
        Write-Host "  layout: $LayoutIni; deleted what the editor left of it, $LayoutJson ($(if (Test-Path -LiteralPath $LayoutJson) { 'STILL THERE' } else { 'gone' }))"
    }
}
Write-Host "  $($Passed.Count) passed, $($Failed.Count) failed  (report $RunDir)"
if ($Failed.Count -gt 0) { exit 2 }
if ($Passed.Count -eq 0) { Write-Host 'FAILED: no test ran.' -ForegroundColor Red; exit 1 }
exit 0
