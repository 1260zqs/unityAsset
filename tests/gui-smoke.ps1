param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    [string]$SourceRoot = '',

    [switch]$NoBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$solution = Join-Path $repoRoot 'UnityAssetBundle.sln'
$outDir = Join-Path $repoRoot "build\x64\$Configuration"

function Invoke-Checked {
    param(
        [Parameter(Mandatory = $true)][string]$Exe,
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [Parameter(Mandatory = $true)][string]$What
    )
    $output = & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) {
        $text = ($output | Out-String).Trim()
        throw "$What failed with exit code $LASTEXITCODE`n$text"
    }
    return $output
}

function Wait-GuiTitle {
    param(
        [Parameter(Mandatory = $true)]$Process,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [int]$TimeoutMs = 30000
    )
    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ([DateTime]::UtcNow -lt $deadline) {
        $Process.Refresh()
        if ($Process.HasExited) {
            throw "GUI exited early with code $($Process.ExitCode)"
        }
        if ($Process.MainWindowHandle -ne 0 -and $Process.MainWindowTitle -match $Pattern) {
            return $Process.MainWindowTitle
        }
        Start-Sleep -Milliseconds 100
    }
    $Process.Refresh()
    throw "Timed out waiting for GUI window title /$Pattern/. Last title: '$($Process.MainWindowTitle)'"
}

function Stop-Gui {
    param([Parameter(Mandatory = $true)]$Process)
    $Process.Refresh()
    if ($Process.HasExited) {
        return $Process.ExitCode
    }
    [void]$Process.CloseMainWindow()
    if ($Process.WaitForExit(8000)) {
        return $Process.ExitCode
    }
    $Process.Kill()
    [void]$Process.WaitForExit(3000)
    throw 'GUI did not exit after CloseMainWindow'
}

if (-not $NoBuild) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $installation = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $installation) {
        throw 'No Visual Studio installation with the C++ x64 toolset was found.'
    }
    $msbuild = Join-Path $installation 'MSBuild\Current\Bin\MSBuild.exe'
    & $msbuild $solution /m /nologo /v:minimal "/p:Configuration=$Configuration" /p:Platform=x64
    if ($LASTEXITCODE -ne 0) {
        throw "MSBuild failed with exit code $LASTEXITCODE"
    }
}

$gui = Join-Path $outDir 'unityasset-gui.exe'
$cli = Join-Path $outDir 'unityasset-cli.exe'
$dll = Join-Path $outDir 'UnityAssetBundle.dll'
foreach ($file in @($gui, $cli, $dll)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Build output not found: $file"
    }
}

if (-not $SourceRoot) {
    $workDir = 'D:\work\DDSJ_IL2CPP_NeiWang2'
    if (Test-Path -LiteralPath $workDir -PathType Container) {
        $dataDir = Get-ChildItem -LiteralPath $workDir -Directory -Filter '*_Data' -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($null -ne $dataDir) {
            $SourceRoot = Join-Path $dataDir.FullName 'StreamingAssets\res'
        }
    }
}
if (-not $SourceRoot -or -not (Test-Path -LiteralPath $SourceRoot -PathType Container)) {
    throw 'Read-only asset root not found. Pass -SourceRoot explicitly.'
}

# Relative paths avoid duplicate leaf names such as teamwindow.unity3d.
$dependencies = @(
    'ui\atlas\common.unity3d',
    'ui\atlas\guild.unity3d',
    'ui\atlas\iconhead.unity3d',
    'ui\atlas\skill_pc.unity3d',
    'ui\atlas\social.unity3d',
    'ui\atlas\teamwindow.unity3d',
    'ui\fonts\sourcehansanscn.unity3d'
)
$ownerRelative = 'ui\window\guildmembernode.unity3d'
$paths = @((Join-Path $SourceRoot $ownerRelative))
foreach ($relative in $dependencies) {
    $paths += (Join-Path $SourceRoot $relative)
}
foreach ($path in $paths) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Required test bundle not found: $path"
    }
}

# CLI sanity check for externals (7 entries in guildmembernode).
$externalsText = (Invoke-Checked -Exe $cli -Arguments @('externals', $paths[0]) -What 'cli externals' | Out-String)
$externalLines = @($externalsText -split "`r?`n" | Where-Object { $_ -match '^\s+\[FileID \d+\]' })
if ($externalLines.Count -ne 7) {
    throw "Expected 7 externals in guildmembernode.unity3d, got $($externalLines.Count)"
}

# Launch with all 8 bundles: guildmembernode's 7 externals resolve; sourcehansanscn has 1 unresolved.
$argumentLine = ($paths | ForEach-Object { '"' + $_ + '"' }) -join ' '
$process = Start-Process -FilePath $gui -ArgumentList $argumentLine -PassThru
try {
    $title = Wait-GuiTitle -Process $process -Pattern '8 bundle\(s\).*8 SerializedFile\(s\).*object\(s\).*1 unresolved external\(s\)'
    Write-Host "[gui 8 bundles] title: $title"
    $exitCode = Stop-Gui -Process $process
    if ($exitCode -ne 0) {
        throw "GUI exited with code $exitCode (8-bundle run)"
    }
} finally {
    $process.Refresh()
    if (-not $process.HasExited) {
        $process.Kill()
    }
}

# Launch with 3 bundles: 7 + 0 + 0 externals, 2 dependencies loaded -> 5 unresolved.
$partialPaths = @($paths[0], $paths[1], $paths[2])
$partialArgs = ($partialPaths | ForEach-Object { '"' + $_ + '"' }) -join ' '
$process = Start-Process -FilePath $gui -ArgumentList $partialArgs -PassThru
try {
    $title = Wait-GuiTitle -Process $process -Pattern '3 bundle\(s\).*3 SerializedFile\(s\).*5 unresolved external\(s\)'
    Write-Host "[gui 3 bundles] title: $title"
    $exitCode = Stop-Gui -Process $process
    if ($exitCode -ne 0) {
        throw "GUI exited with code $exitCode (3-bundle run)"
    }
} finally {
    $process.Refresh()
    if (-not $process.HasExited) {
        $process.Kill()
    }
}

Write-Host "GUI smoke test passed ($Configuration, x64): multi-bundle load, external counting and clean shutdown"
