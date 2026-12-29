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
$artifactsRoot = Join-Path $repoRoot 'artifacts\roundtrip-test'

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

function Get-Sha256 {
    param([Parameter(Mandatory = $true)][string]$Path)
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Compare-DirectoryTrees {
    param(
        [Parameter(Mandatory = $true)][string]$Left,
        [Parameter(Mandatory = $true)][string]$Right
    )

    $leftFiles = @(Get-ChildItem -LiteralPath $Left -Recurse -File)
    $rightFiles = @(Get-ChildItem -LiteralPath $Right -Recurse -File)
    if ($leftFiles.Count -ne $rightFiles.Count) {
        throw "File count mismatch between '$Left' ($($leftFiles.Count)) and '$Right' ($($rightFiles.Count))"
    }

    foreach ($leftFile in $leftFiles) {
        $relative = $leftFile.FullName.Substring($Left.Length).TrimStart('\')
        $rightFile = Join-Path $Right $relative
        if (-not (Test-Path -LiteralPath $rightFile -PathType Leaf)) {
            throw "Missing extracted file in '$Right': $relative"
        }
        if ((Get-Sha256 $leftFile.FullName) -ne (Get-Sha256 $rightFile)) {
            throw "Extracted node differs: $relative"
        }
    }
}

if (-not $NoBuild) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw "vswhere.exe not found at $vswhere"
    }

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

$cli = Join-Path $outDir 'unityasset-cli.exe'
if (-not (Test-Path -LiteralPath $cli -PathType Leaf)) {
    throw "CLI not found: $cli"
}

if (-not $SourceRoot) {
    # Locate <...>_Data without embedding non-ASCII path text in this script.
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
    throw "Read-only asset root not found. Pass -SourceRoot explicitly. Current value: '$SourceRoot'"
}

# Small LZ4HC bundle, large streamed-LZMA bundle, and a 9-block chunked bundle
# mixing LZ4HC blocks with uncompressed blocks.
$fixtureNames = @('battle_shoujinv.unity3d', 'm_29_attack.unity3d', 'audio_sence_dongtaicheng.unity3d')
$fixtures = @()
foreach ($fixtureName in $fixtureNames) {
    $file = Get-ChildItem -LiteralPath $SourceRoot -Recurse -File -Filter $fixtureName -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -eq $file) {
        throw "Fixture '$fixtureName' not found below '$SourceRoot'"
    }
    $fixtures += $file
}

if (Test-Path -LiteralPath $artifactsRoot) {
    Remove-Item -LiteralPath $artifactsRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $artifactsRoot | Out-Null

foreach ($fixture in $fixtures) {
    $name = [System.IO.Path]::GetFileNameWithoutExtension($fixture.Name)
    $caseDir = Join-Path $artifactsRoot $name
    New-Item -ItemType Directory -Force -Path $caseDir | Out-Null

    Write-Host "[$name] source=$($fixture.FullName) size=$($fixture.Length)"

    $sourceHash = Get-Sha256 $fixture.FullName

    $inspectOutput = Invoke-Checked -Exe $cli -Arguments @('inspect', $fixture.FullName) -What "[$name] inspect"
    Write-Host ($inspectOutput | Select-Object -First 6 | Out-String).TrimEnd()

    $originalDir = Join-Path $caseDir 'original'
    Invoke-Checked -Exe $cli -Arguments @('extract', $fixture.FullName, $originalDir) -What "[$name] extract original" | Out-Null

    $preserved = Join-Path $caseDir "$name.preserved.unity3d"
    Invoke-Checked -Exe $cli -Arguments @('rewrite', $fixture.FullName, $preserved) -What "[$name] rewrite" | Out-Null
    if ((Get-Sha256 $preserved) -ne $sourceHash) {
        throw "[$name] preserved rewrite is not byte-identical to the source"
    }

    $repacked = Join-Path $caseDir "$name.repacked.unity3d"
    Invoke-Checked -Exe $cli -Arguments @('repack', $fixture.FullName, $repacked) -What "[$name] repack" | Out-Null
    Invoke-Checked -Exe $cli -Arguments @('inspect', $repacked) -What "[$name] inspect repacked" | Out-Null
    $repackedDir = Join-Path $caseDir 'repacked-extract'
    Invoke-Checked -Exe $cli -Arguments @('extract', $repacked, $repackedDir) -What "[$name] extract repacked" | Out-Null
    Compare-DirectoryTrees -Left $originalDir -Right $repackedDir

    $inPlace = Join-Path $caseDir "$name.inplace.unity3d"
    Copy-Item -LiteralPath $fixture.FullName -Destination $inPlace -Force
    Invoke-Checked -Exe $cli -Arguments @('rewrite', $inPlace, $inPlace) -What "[$name] in-place rewrite" | Out-Null
    if ((Get-Sha256 $inPlace) -ne $sourceHash) {
        throw "[$name] in-place preserved rewrite is not byte-identical to the source"
    }
    Invoke-Checked -Exe $cli -Arguments @('repack', $inPlace, $inPlace) -What "[$name] in-place repack" | Out-Null
    $inPlaceDir = Join-Path $caseDir 'inplace-extract'
    Invoke-Checked -Exe $cli -Arguments @('extract', $inPlace, $inPlaceDir) -What "[$name] extract in-place repack" | Out-Null
    Compare-DirectoryTrees -Left $originalDir -Right $inPlaceDir

    $leftoverTemps = @(Get-ChildItem -LiteralPath $caseDir -Filter '*.tmp' -File)
    if ($leftoverTemps.Count -ne 0) {
        throw "[$name] temporary files were left behind"
    }

    if ((Get-Sha256 $fixture.FullName) -ne $sourceHash) {
        throw "[$name] read-only source changed during the test"
    }

    Write-Host "[$name] PASS: preserved=byte-identical, repacked/in-place nodes=identical"
}

Write-Host "Round-trip test passed ($Configuration, x64): $($fixtures.Count) real bundle(s), outputs under $artifactsRoot"
