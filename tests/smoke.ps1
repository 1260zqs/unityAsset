param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    [switch]$NoBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$solution = Join-Path $repoRoot 'UnityAssetBundle.sln'
$outDir = Join-Path $repoRoot "build\x64\$Configuration"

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
    if (-not (Test-Path -LiteralPath $msbuild)) {
        throw "MSBuild not found at $msbuild"
    }

    & $msbuild $solution /m /nologo /v:minimal "/p:Configuration=$Configuration" /p:Platform=x64
    if ($LASTEXITCODE -ne 0) {
        throw "MSBuild failed with exit code $LASTEXITCODE"
    }
}

$cli = Join-Path $outDir 'unityasset-cli.exe'
$dll = Join-Path $outDir 'UnityAssetBundle.dll'

foreach ($file in @($cli, $dll)) {
    if (-not (Test-Path -LiteralPath $file)) {
        throw "Expected build output not found: $file"
    }
}

$version = & $cli version
if ($LASTEXITCODE -ne 0) {
    throw "version command failed with exit code $LASTEXITCODE"
}
if ($version -ne 'UnityAssetBundle 0.2.0-dev') {
    throw "Unexpected version output: $version"
}

$help = & $cli help
if ($LASTEXITCODE -ne 0) {
    throw "help command failed with exit code $LASTEXITCODE"
}
if (-not ($help -match 'unityasset-cli inspect')) {
    throw 'help output does not describe the inspect command'
}

$missingBundle = Join-Path $outDir 'definitely-missing-bundle.unity3d'
$previousErrorPreference = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    $inspectOutput = & $cli inspect $missingBundle 2>&1
    $inspectCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previousErrorPreference
}
if ($inspectCode -ne 3) {
    throw "inspect on a missing file should exit 3, got $inspectCode ($inspectOutput)"
}

$tempBundle = Join-Path ([System.IO.Path]::GetTempPath()) ("ua-smoke-" + [Guid]::NewGuid().ToString('N') + '.unity3d')
try {
    [System.IO.File]::WriteAllBytes($tempBundle, [byte[]]@(0x55, 0x6E, 0x69, 0x74, 0x79, 0x46, 0x53, 0x00))
    $ErrorActionPreference = 'Continue'
    try {
        $inspectOutput = & $cli inspect $tempBundle 2>&1
        $inspectCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousErrorPreference
    }
    if ($inspectCode -ne 5) {
        throw "inspect on a malformed existing file should exit 5 (format error), got $inspectCode ($inspectOutput)"
    }
} finally {
    Remove-Item -LiteralPath $tempBundle -Force -ErrorAction SilentlyContinue
}

Write-Host "Smoke test passed ($Configuration, x64): $version"
