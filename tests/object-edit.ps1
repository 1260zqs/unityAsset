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
$artifactsRoot = Join-Path $repoRoot 'artifacts\object-edit-test'

function Invoke-Checked {
    param(
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [Parameter(Mandatory = $true)][string]$What
    )

    $output = & $script:cli @Arguments
    if ($LASTEXITCODE -ne 0) {
        $text = ($output | Out-String).Trim()
        throw "$What failed with exit code $LASTEXITCODE`n$text"
    }
    return $output
}

function Invoke-ExpectedExit {
    param(
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [Parameter(Mandatory = $true)][int]$Expected,
        [Parameter(Mandatory = $true)][string]$What
    )

    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $output = & $script:cli @Arguments 2>&1
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previous
    }
    if ($code -ne $Expected) {
        $text = ($output | Out-String).Trim()
        throw "$What expected exit $Expected, got $code`n$text"
    }
    return ($output | Out-String).Trim()
}

function Get-Field {
    param(
        [Parameter(Mandatory = $true)][string]$Bundle,
        [Parameter(Mandatory = $true)][uint32]$FileIndex,
        [Parameter(Mandatory = $true)][int64]$PathId,
        [Parameter(Mandatory = $true)][string]$Field
    )
    $output = Invoke-Checked -Arguments @('get', $Bundle, "$FileIndex", "$PathId", $Field) -What "get $Field"
    return (($output | Out-String).TrimEnd("`r", "`n"))
}

function Set-Field {
    param(
        [Parameter(Mandatory = $true)][string]$Bundle,
        [Parameter(Mandatory = $true)][uint32]$FileIndex,
        [Parameter(Mandatory = $true)][int64]$PathId,
        [Parameter(Mandatory = $true)][string]$Field,
        [Parameter(Mandatory = $true)][string]$Value,
        [Parameter(Mandatory = $true)][string]$Output
    )
    Invoke-Checked -Arguments @('set', $Bundle, "$FileIndex", "$PathId", $Field, $Value, $Output) -What "set $Field" | Out-Null
}

function Get-Sha256 {
    param([Parameter(Mandatory = $true)][string]$Path)
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Find-SerializedNode {
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [Parameter(Mandatory = $true)][string]$NodeName
    )
    return (Join-Path $Directory $NodeName)
}

function Assert-Equal {
    param($Actual, $Expected, [string]$What)
    if ("$Actual" -ne "$Expected") {
        throw "$What`: expected '$Expected', got '$Actual'"
    }
}

function Assert-Matches {
    param([string]$Text, [string]$Pattern, [string]$What)
    if ($Text -notmatch $Pattern) {
        throw "${What}: text does not match /$Pattern/`n$Text"
    }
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

$script:cli = Join-Path $outDir 'unityasset-cli.exe'
if (-not (Test-Path -LiteralPath $script:cli -PathType Leaf)) {
    throw "CLI not found: $script:cli"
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
    throw "Read-only asset root not found. Pass -SourceRoot explicitly."
}

function Find-Bundle([string]$Name) {
    $file = Get-ChildItem -LiteralPath $SourceRoot -Recurse -File -Filter $Name -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -eq $file) {
        throw "Bundle '$Name' not found below '$SourceRoot'"
    }
    return $file
}

if (Test-Path -LiteralPath $artifactsRoot) {
    Remove-Item -LiteralPath $artifactsRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $artifactsRoot | Out-Null

# ---------------------------------------------------------------------------
# Case 1: battle_shoujinv - AssetBundle string/number edits, chained writeback
# ---------------------------------------------------------------------------
$battle = Find-Bundle 'battle_shoujinv.unity3d'
$battleDir = Join-Path $artifactsRoot 'battle'
New-Item -ItemType Directory -Force -Path $battleDir | Out-Null
$audioClipPathId = [int64](-4781173986806725309)
$bundleObjectPathId = [int64]1

$filesText = (Invoke-Checked -Arguments @('files', $battle.FullName) -What 'files battle' | Out-String)
Assert-Matches $filesText 'version=22' 'battle files version'
Assert-Matches $filesText 'types=2 objects=2' 'battle files counts'
$objectsText = (Invoke-Checked -Arguments @('objects', $battle.FullName) -What 'objects battle' | Out-String)
Assert-Matches $objectsText 'classID=142 class=AssetBundle' 'battle objects AssetBundle'
Assert-Matches $objectsText 'classID=83 class=AudioClip' 'battle objects AudioClip'
Assert-Matches $objectsText 'decoded=yes' 'battle objects decoded'

Assert-Equal (Get-Field $battle.FullName 0 $bundleObjectPathId 'm_Name') 'ui/audio/sfx/scene/battle_shoujinv.unity3d' 'battle m_Name'
Assert-Equal (Get-Field $battle.FullName 0 $bundleObjectPathId 'm_Container[0].first') 'assets/application/builds/ui/audio/sfx/scene/battle_shoujinv.wav' 'battle container key'
Assert-Equal (Get-Field $battle.FullName 0 $bundleObjectPathId 'm_Container[0].second.preloadSize') '1' 'battle preloadSize'
Assert-Equal (Get-Field $battle.FullName 0 $audioClipPathId 'm_Frequency') '22050' 'battle audio frequency'
Assert-Equal (Get-Field $battle.FullName 0 $audioClipPathId 'm_Name') 'battle_shoujinv' 'battle audio name'
$dumpText = (Invoke-Checked -Arguments @('dump', $battle.FullName, '0', "$bundleObjectPathId", '4') -What 'dump battle AssetBundle' | Out-String)
Assert-Matches $dumpText '"m_PreloadTable"' 'battle dump content'
Assert-Matches $dumpText '"m_AssetBundleName"' 'battle dump field name'

$edited1 = Join-Path $battleDir 'battle.edited1.unity3d'
$edited2 = Join-Path $battleDir 'battle.edited2.unity3d'
$edited3 = Join-Path $battleDir 'battle.edited3.unity3d'
Set-Field -Bundle $battle.FullName -FileIndex 0 -PathId $bundleObjectPathId -Field 'm_Name' -Value 'edited/bundle.unity3d' -Output $edited1
Assert-Equal (Get-Field $edited1 0 $bundleObjectPathId 'm_Name') 'edited/bundle.unity3d' 'edited m_Name'
Assert-Equal (Get-Field $edited1 0 $audioClipPathId 'm_Name') 'battle_shoujinv' 'untouched AudioClip name'

Set-Field -Bundle $edited1 -FileIndex 0 -PathId $bundleObjectPathId -Field 'm_Container[0].first' -Value 'assets/edited.wav' -Output $edited2
Set-Field -Bundle $edited2 -FileIndex 0 -PathId $bundleObjectPathId -Field 'm_Container[0].second.preloadSize' -Value '7' -Output $edited3
Assert-Equal (Get-Field $edited3 0 $bundleObjectPathId 'm_Name') 'edited/bundle.unity3d' 'chained m_Name'
Assert-Equal (Get-Field $edited3 0 $bundleObjectPathId 'm_Container[0].first') 'assets/edited.wav' 'chained container key'
Assert-Equal (Get-Field $edited3 0 $bundleObjectPathId 'm_Container[0].second.preloadSize') '7' 'chained preloadSize'
Assert-Equal (Get-Field $edited3 0 $bundleObjectPathId 'm_Container[0].second.asset.m_PathID') "$audioClipPathId" 'chained asset PPtr'
Assert-Equal (Get-Field $edited3 0 $audioClipPathId 'm_Frequency') '22050' 'chained untouched AudioClip'
$editedObjects = (Invoke-Checked -Arguments @('objects', $edited3) -What 'objects edited' | Out-String)
Assert-Matches $editedObjects 'class=AssetBundle.*modified=no decoded=yes' 'reloaded edited object decodes'
if ((Get-Sha256 $edited3) -eq (Get-Sha256 $battle.FullName)) {
    throw 'Edited bundle is byte-identical to the source'
}

$origExtract = Join-Path $battleDir 'original-extract'
$editExtract = Join-Path $battleDir 'edited-extract'
Invoke-Checked -Arguments @('extract', $battle.FullName, $origExtract) -What 'extract battle original' | Out-Null
Invoke-Checked -Arguments @('extract', $edited3, $editExtract) -What 'extract battle edited' | Out-Null
$battleNode = 'CAB-ae7ca663fa2cfbd62d7ecd119d587a46'
if ((Get-Sha256 (Join-Path $origExtract "$battleNode.resource")) -ne (Get-Sha256 (Join-Path $editExtract "$battleNode.resource"))) {
    throw 'Resource node changed after editing the serialized file'
}
if ((Get-Sha256 (Join-Path $origExtract $battleNode)) -eq (Get-Sha256 (Join-Path $editExtract $battleNode))) {
    throw 'SerializedFile node did not change after editing'
}

$badOutput = Join-Path $battleDir 'invalid.unity3d'
$invalidText = Invoke-ExpectedExit -Arguments @('set', $battle.FullName, '0', "$audioClipPathId", 'm_Frequency', 'not-a-number', $badOutput) -Expected 2 -What 'invalid numeric edit'
Assert-Matches $invalidText 'cannot parse' 'invalid numeric edit message'
if (Test-Path -LiteralPath $badOutput) {
    throw 'Invalid edit unexpectedly created an output file'
}
Write-Host '[battle_shoujinv] PASS: list/read/edit/writeback/reload'

# ---------------------------------------------------------------------------
# Case 2: audio_sence_dongtaicheng - numeric/float edits, in-place writeback
# ---------------------------------------------------------------------------
$audio = Find-Bundle 'audio_sence_dongtaicheng.unity3d'
$audioDir = Join-Path $artifactsRoot 'audio'
New-Item -ItemType Directory -Force -Path $audioDir | Out-Null
$audioClip2 = [int64]6915003063282919154
$audioInplace = Join-Path $audioDir 'audio.inplace.unity3d'
Copy-Item -LiteralPath $audio.FullName -Destination $audioInplace -Force
Assert-Equal (Get-Field $audioInplace 0 $audioClip2 'm_Frequency') '44100' 'audio frequency before'
Assert-Equal (Get-Field $audioInplace 0 $audioClip2 'm_Length') '120.11243' 'audio length before'
Set-Field -Bundle $audioInplace -FileIndex 0 -PathId $audioClip2 -Field 'm_Frequency' -Value '48000' -Output $audioInplace
Set-Field -Bundle $audioInplace -FileIndex 0 -PathId $audioClip2 -Field 'm_Length' -Value '3.5' -Output $audioInplace
Assert-Equal (Get-Field $audioInplace 0 $audioClip2 'm_Frequency') '48000' 'audio frequency after in-place'
Assert-Equal (Get-Field $audioInplace 0 $audioClip2 'm_Length') '3.5' 'audio length after in-place'
Assert-Equal (Get-Field $audioInplace 0 ([int64]1) 'm_Name') 'ui/audio/bgm/audio_sence_dongtaicheng.unity3d' 'audio bundle name untouched'
$audioOrigExtract = Join-Path $audioDir 'original-extract'
$audioEditExtract = Join-Path $audioDir 'edited-extract'
Invoke-Checked -Arguments @('extract', $audio.FullName, $audioOrigExtract) -What 'extract audio original' | Out-Null
Invoke-Checked -Arguments @('extract', $audioInplace, $audioEditExtract) -What 'extract audio edited' | Out-Null
$audioNode = 'CAB-cae1456b1d4f692741fb0207bb64f9eb'
if ((Get-Sha256 (Join-Path $audioOrigExtract "$audioNode.resource")) -ne (Get-Sha256 (Join-Path $audioEditExtract "$audioNode.resource"))) {
    throw 'Audio resource node changed after editing'
}
if ((Get-Sha256 (Join-Path $audioOrigExtract $audioNode)) -eq (Get-Sha256 (Join-Path $audioEditExtract $audioNode))) {
    throw 'Audio SerializedFile node did not change after editing'
}
Write-Host '[audio_sence_dongtaicheng] PASS: numeric/float edit + in-place writeback'

# ---------------------------------------------------------------------------
# Case 3: m_29_attack - Sprite edit, 71 MiB streamed-LZMA input, 74 objects
# ---------------------------------------------------------------------------
$big = Find-Bundle 'm_29_attack.unity3d'
$bigDir = Join-Path $artifactsRoot 'm29'
New-Item -ItemType Directory -Force -Path $bigDir | Out-Null
$spritePathId = [int64](-8892598371616305674)
$texturePathId = [int64]627117462446042577
$bigFiles = (Invoke-Checked -Arguments @('files', $big.FullName) -What 'files m29' | Out-String)
Assert-Matches $bigFiles 'types=3 objects=74' 'm29 file counts'
$bigObjects = @(Invoke-Checked -Arguments @('objects', $big.FullName) -What 'objects m29')
$objectLines = @($bigObjects | Where-Object { $_ -match '^\s+\[\d+\] pathID=' })
if ($objectLines.Count -ne 74) {
    throw "m29 expected 74 object lines, got $($objectLines.Count)"
}
$bigObjectsText = $bigObjects -join "`n"
Assert-Matches $bigObjectsText 'classID=213 class=Sprite' 'm29 Sprite class'
Assert-Matches $bigObjectsText 'classID=28 class=Texture2D' 'm29 Texture2D class'
if ($bigObjectsText -match 'decoded=no') {
    throw 'm29 contains undecoded objects'
}
Assert-Equal (Get-Field $big.FullName 0 $spritePathId 'm_Name') 'attack_7_04' 'm29 sprite name before'
Assert-Equal (Get-Field $big.FullName 0 $texturePathId 'm_Name') 'm_29_attack' 'm29 texture name'
Assert-Equal (Get-Field $big.FullName 0 $texturePathId 'm_Width') '4096' 'm29 texture width'
Assert-Equal (Get-Field $big.FullName 0 $texturePathId 'm_StreamData.size') '67108864' 'm29 texture stream size'
Assert-Equal (Get-Field $big.FullName 0 $texturePathId 'm_StreamData.path') 'archive:/CAB-c027f781c5d713fcbfc663079b623c17/CAB-c027f781c5d713fcbfc663079b623c17.resS' 'm29 texture stream path'

$bigEdited = Join-Path $bigDir 'm29.edited.unity3d'
Set-Field -Bundle $big.FullName -FileIndex 0 -PathId $spritePathId -Field 'm_Name' -Value 'attack_7_04_edited_longer_name' -Output $bigEdited
Assert-Equal (Get-Field $bigEdited 0 $spritePathId 'm_Name') 'attack_7_04_edited_longer_name' 'm29 edited sprite name'
Assert-Equal (Get-Field $bigEdited 0 $texturePathId 'm_Name') 'm_29_attack' 'm29 texture name untouched'
Assert-Equal (Get-Field $bigEdited 0 $texturePathId 'm_StreamData.size') '67108864' 'm29 texture stream size untouched'

$bigOrigExtract = Join-Path $bigDir 'original-extract'
$bigEditExtract = Join-Path $bigDir 'edited-extract'
Invoke-Checked -Arguments @('extract', $big.FullName, $bigOrigExtract) -What 'extract m29 original' | Out-Null
Invoke-Checked -Arguments @('extract', $bigEdited, $bigEditExtract) -What 'extract m29 edited' | Out-Null
$bigNode = 'CAB-c027f781c5d713fcbfc663079b623c17'
if ((Get-Sha256 (Join-Path $bigOrigExtract "$bigNode.resS")) -ne (Get-Sha256 (Join-Path $bigEditExtract "$bigNode.resS"))) {
    throw 'm29 .resS node changed after editing Sprite name'
}
if ((Get-Sha256 (Join-Path $bigOrigExtract $bigNode)) -eq (Get-Sha256 (Join-Path $bigEditExtract $bigNode))) {
    throw 'm29 SerializedFile node did not change after editing Sprite name'
}
Write-Host '[m_29_attack] PASS: 74 objects decoded, Sprite edit, 64 MiB .resS preserved'

Write-Host "Object edit test passed ($Configuration, x64). Outputs under $artifactsRoot"
