[CmdletBinding()]
param([string]$PackageRoot = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (![Environment]::Is64BitOperatingSystem) { throw 'This package requires 64-bit Windows.' }
$PackageRoot = [IO.Path]::GetFullPath($PackageRoot)
$manifest = Get-Content -LiteralPath (Join-Path $PackageRoot 'prerequisites.json') -Raw | ConvertFrom-Json
if ($manifest.schemaVersion -ne 1 -or $manifest.architecture -ne 'amd64') { throw 'Unsupported prerequisite manifest.' }
$runtime = Join-Path $PackageRoot 'runtime'
$pythonDirectory = Join-Path $runtime 'python'
$dependencies = Join-Path $runtime 'deps'
$cache = Join-Path $PackageRoot 'assets'
$python = Join-Path $pythonDirectory 'python.exe'
New-Item -ItemType Directory -Path $runtime, $cache -Force | Out-Null

function Write-RuntimePath {
    if (Test-Path -LiteralPath $pythonDirectory) {
        Set-Content -LiteralPath (Join-Path $pythonDirectory 'python312._pth') -Encoding ASCII -Value @(
            'python312.zip', '.', '..\deps', '..\..', 'import site'
        )
    }
}
function Expand-VerifiedArchive([string]$ArchivePath, [string]$Destination) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $destinationRoot = [IO.Path]::GetFullPath($Destination).TrimEnd('\') + '\'
    New-Item -ItemType Directory -Path $Destination -Force | Out-Null
    $archive = [IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        foreach ($entry in $archive.Entries) {
            if ($entry.FullName -match '(^[\\/]|:)' -or (($entry.ExternalAttributes -shr 16) -band 0xF000) -eq 0xA000) {
                throw 'Unsafe archive entry.'
            }
            $target = [IO.Path]::GetFullPath((Join-Path $Destination $entry.FullName))
            if (!$target.StartsWith($destinationRoot, [StringComparison]::OrdinalIgnoreCase)) { throw 'Archive entry leaves the runtime directory.' }
            if ($entry.FullName.EndsWith('/')) { New-Item -ItemType Directory -Path $target -Force | Out-Null; continue }
            New-Item -ItemType Directory -Path ([IO.Path]::GetDirectoryName($target)) -Force | Out-Null
            $inputStream = $entry.Open()
            try {
                $outputStream = [IO.File]::Open($target, [IO.FileMode]::Create, [IO.FileAccess]::Write, [IO.FileShare]::None)
                try { $inputStream.CopyTo($outputStream) } finally { $outputStream.Dispose() }
            } finally { $inputStream.Dispose() }
        }
    } finally { $archive.Dispose() }
}

$setupLock = $null
$lockDeadline = [Diagnostics.Stopwatch]::StartNew()
while (!$setupLock) {
    try { $setupLock = [IO.File]::Open((Join-Path $runtime '.setup.lock'), 'OpenOrCreate', 'ReadWrite', 'None') }
    catch [IO.IOException] {
        if ($lockDeadline.Elapsed.TotalSeconds -ge 60) { throw 'Another prerequisite setup is still running.' }
        Start-Sleep -Milliseconds 250
    }
}
try {
    Write-RuntimePath
    $ready = $false
    if ((Test-Path -LiteralPath $python) -and (Test-Path -LiteralPath $dependencies)) {
        $probeOutput = & $python -X utf8 -I (Join-Path $PackageRoot 'check_runtime.py')
        $ready = $LASTEXITCODE -eq 0
    }
    if (!$ready) {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        foreach ($artifact in $manifest.artifacts) {
            $uri = [Uri]$artifact.url
            if ($uri.Scheme -ne 'https' -or $uri.Host -notin @('www.python.org', 'files.pythonhosted.org')) { throw 'Prerequisite download source is not allowed.' }
            if ([IO.Path]::GetFileName($artifact.filename) -ne $artifact.filename) { throw 'Invalid prerequisite filename.' }
            $asset = Join-Path $cache $artifact.filename
            if (!(Test-Path -LiteralPath $asset)) {
                Write-Host ('Downloading ' + $artifact.name + ' ' + $artifact.version + '...')
                $partial = $asset + '.partial'
                Invoke-WebRequest -UseBasicParsing -Uri $artifact.url -OutFile $partial -TimeoutSec 60
                if ((Get-FileHash -LiteralPath $partial -Algorithm SHA256).Hash -ine $artifact.sha256) { throw ('Download checksum failed: ' + $artifact.filename) }
                Move-Item -LiteralPath $partial -Destination $asset -Force
            }
            if ((Get-FileHash -LiteralPath $asset -Algorithm SHA256).Hash -ine $artifact.sha256) { throw ('Cached prerequisite checksum failed: ' + $artifact.filename) }
            Write-Host ('Preparing ' + $artifact.name + ' ' + $artifact.version + '...')
            $destination = if ($artifact.name -eq 'python') { $pythonDirectory } else { $dependencies }
            Expand-VerifiedArchive $asset $destination
        }
        Write-RuntimePath
        $probeOutput = & $python -X utf8 -I (Join-Path $PackageRoot 'check_runtime.py')
        if ($LASTEXITCODE -ne 0) { throw ('Prerequisite setup failed: ' + ($probeOutput -join ' ')) }
    }
    Write-Host 'Local prerequisites ready.'
    [pscustomobject]@{ Python = $python; Dependencies = $dependencies }
} finally { $setupLock.Dispose() }
