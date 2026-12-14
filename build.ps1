<#
.SYNOPSIS
Build, test and stage the client and launcher.
.DESCRIPTION
Configures and builds source\ into out\build, runs every CTest suite, checks
that the number of suites run equals the number declared in CMakeLists.txt,
validates the DLL with the loader's --check, and compiles Launch.exe.
Only when every step passes is bin\ replaced (the previous bin\ is kept in
out\bin-previous). On any failure bin\ and Launch.exe are left untouched.
#>
[CmdletBinding()]
param(
    [string]$ToolchainRoot = $env:SKEET_LLVM_MINGW_ROOT,
    [string]$CMake,
    [string]$Ninja,
    [ValidateRange(1, 64)]
    [int]$Jobs = 4,
    [switch]$Clean
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = $PSScriptRoot
$source = Join-Path $root 'source'
$tools = Join-Path $root 'tools'
$out = Join-Path $root 'out'
$buildDir = Join-Path $out 'build'
$logDir = Join-Path $out 'logs'
$bin = Join-Path $root 'bin'
$models = Join-Path $root 'assets\preview-models'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
New-Item -ItemType Directory -Path $logDir -Force | Out-Null
$log = Join-Path $logDir "build-$stamp.log"

function Find-CMakeTool([string]$Explicit, [string]$Name, [string]$VsRelative) {
    if ($Explicit) { return (Resolve-Path -LiteralPath $Explicit).Path }
    foreach ($edition in @('Community', 'Professional', 'Enterprise', 'BuildTools')) {
        $candidate = Join-Path $env:ProgramFiles ("Microsoft Visual Studio\18\$edition\Common7\IDE\CommonExtensions\Microsoft\CMake\" + $VsRelative)
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }
    $command = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    throw "$Name was not found. Pass its path with -$Name."
}

function Invoke-Step([string]$Label, [string]$Executable, [string[]]$Arguments) {
    Write-Host "== $Label"
    # Native stderr must not become a terminating error in Windows PowerShell.
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $lines = @(& $Executable @Arguments 2>&1 | ForEach-Object { $text = "$_"; Write-Host $text; $text })
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previous }
    Add-Content -LiteralPath $log -Value (@("== $Label") + $lines) -Encoding UTF8
    if ($code -ne 0) { throw "$Label failed (exit $code). Log: $log. bin\ was not changed." }
}

if (!$ToolchainRoot) {
    $ToolchainRoot = Join-Path (Split-Path $root -Parent) 'work\llvm-mingw\llvm-mingw-20261104-ucrt-x86_64'
}
$toolchain = (Resolve-Path -LiteralPath $ToolchainRoot).Path
if (!(Test-Path -LiteralPath (Join-Path $toolchain 'bin\i686-w64-mingw32-clang++.exe'))) {
    throw "No i686 LLVM-MinGW toolchain in $toolchain. Pass -ToolchainRoot."
}
$cmakePath = Find-CMakeTool $CMake 'CMake' 'CMake\bin\cmake.exe'
$ninjaPath = Find-CMakeTool $Ninja 'Ninja' 'Ninja\ninja.exe'
$ctestPath = Join-Path (Split-Path $cmakePath -Parent) 'ctest.exe'
if (!(Test-Path -LiteralPath $ctestPath)) { throw "ctest.exe not found next to $cmakePath" }
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path -LiteralPath $csc)) { $csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319\csc.exe' }
if (!(Test-Path -LiteralPath $csc)) { throw 'The .NET Framework 4 C# compiler (csc.exe) was not found.' }

Write-Host "Toolchain: $toolchain"
Write-Host "CMake:     $cmakePath"
Write-Host "Log:       $log"

if ($Clean -and (Test-Path -LiteralPath $buildDir)) {
    Write-Host '== clean'
    Remove-Item -LiteralPath $buildDir -Recurse -Force
}

$env:SKEET_LLVM_MINGW_ROOT = $toolchain
$sourceSlash = $source.Replace('\', '/')
$toolchainSlash = $toolchain.Replace('\', '/')
$buildStart = Get-Date

Invoke-Step 'configure' $cmakePath @(
    '-S', $source, '-B', $buildDir, '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release',
    "-DCMAKE_TOOLCHAIN_FILE=$sourceSlash/cmake/llvm-mingw-x86.cmake",
    "-DSKEET_LLVM_MINGW_ROOT=$toolchainSlash",
    "-DCMAKE_MAKE_PROGRAM=$($ninjaPath.Replace('\', '/'))")
Invoke-Step 'build' $cmakePath @('--build', $buildDir, '--parallel', [string]$Jobs)

$builtDll = Join-Path $buildDir 'bin\skeet_client_v41.dll'
if (!(Test-Path -LiteralPath $builtDll)) { throw "Build reported success but $builtDll is missing." }
if ((Get-Item -LiteralPath $builtDll).LastWriteTime -lt $buildStart.AddMinutes(-1) -and !$Clean) {
    Write-Host 'Note: the DLL was already up to date; nothing in source\ changed since the last build.'
}

function Copy-Models([string]$To) {
    $target = Join-Path $To 'preview-models'
    New-Item -ItemType Directory -Path $target -Force | Out-Null
    Copy-Item -Path (Join-Path $models '*') -Destination $target -Recurse -Force
}
Copy-Models $buildDir
Invoke-Step 'test' $ctestPath @('--test-dir', $buildDir, '--output-on-failure')

$declared = @(Select-String -LiteralPath (Join-Path $source 'CMakeLists.txt') -Pattern '^\s*add_test\(').Count
$summary = Select-String -LiteralPath $log -Pattern '(\d+)% tests passed, (\d+) tests failed out of (\d+)' | Select-Object -Last 1
if (!$summary) { throw "No CTest summary found in $log." }
$failed = [int]$summary.Matches[0].Groups[2].Value
$total = [int]$summary.Matches[0].Groups[3].Value
if ($failed -ne 0) { throw "$failed of $total test suites failed. bin\ was not changed." }
if ($total -ne $declared) { throw "CTest ran $total suites but CMakeLists.txt declares $declared. bin\ was not changed." }
Write-Host "Tests: $total/$total suites passed."

$stage = Join-Path $out "stage-$stamp"
New-Item -ItemType Directory -Path $stage | Out-Null
Copy-Item -LiteralPath $builtDll -Destination (Join-Path $stage 'skeet_client.dll')
Copy-Models $stage

Write-Host '== loader check'
$runtime = & (Join-Path $tools 'Ensure-Prerequisites.ps1') -PackageRoot $tools
Invoke-Step 'loader check' $runtime.Python @('-X', 'utf8', '-I', (Join-Path $tools 'load_source_dll.py'), '--check', '--dll', (Join-Path $stage 'skeet_client.dll'))

$stagedExe = Join-Path $stage 'Launch.exe'
Invoke-Step 'launcher' $csc @('/nologo', '/optimize+', '/target:exe', "/out:$stagedExe",
    "/win32manifest:$(Join-Path $tools 'Launch.manifest')", (Join-Path $tools 'Launch.cs'))

$fileHashes = Get-ChildItem -LiteralPath $source -Recurse -File | Sort-Object FullName | ForEach-Object {
    $_.FullName.Substring($source.Length + 1).Replace('\', '/') + ':' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
}
$fingerprintBytes = [Text.Encoding]::UTF8.GetBytes(($fileHashes -join "`n"))
$sha = [Security.Cryptography.SHA256]::Create()
try { $fingerprint = -join ($sha.ComputeHash($fingerprintBytes) | ForEach-Object { $_.ToString('x2') }) } finally { $sha.Dispose() }

$commit = $null
if ((Get-Command git -ErrorAction SilentlyContinue) -and (Test-Path -LiteralPath (Join-Path $root '.git'))) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $commit = (& git -C $root rev-parse --short HEAD 2>$null)
        if ($LASTEXITCODE -ne 0) { $commit = $null }
        elseif (& git -C $root status --porcelain 2>$null) { $commit = "$commit-dirty" }
    } finally { $ErrorActionPreference = $previous }
}

[ordered]@{
    built            = (Get-Date).ToString('yyyy-MM-ddTHH:mm:sszzz')
    dll_sha256       = (Get-FileHash -LiteralPath (Join-Path $stage 'skeet_client.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    launcher_sha256  = (Get-FileHash -LiteralPath $stagedExe -Algorithm SHA256).Hash.ToLowerInvariant()
    source_files     = $fileHashes.Count
    source_sha256    = $fingerprint
    git_commit       = $commit
    tests_passed     = $total
    tests_declared   = $declared
    toolchain        = $toolchain
    log              = $log
    live_verified    = $false
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $stage 'BUILD.json') -Encoding ASCII

# Every check passed: swap the new build in.
$previousBin = Join-Path $out 'bin-previous'
if (Test-Path -LiteralPath $previousBin) { Remove-Item -LiteralPath $previousBin -Recurse -Force }
if (Test-Path -LiteralPath $bin) { Move-Item -LiteralPath $bin -Destination $previousBin }
Move-Item -LiteralPath $stage -Destination $bin
Copy-Item -LiteralPath (Join-Path $bin 'Launch.exe') -Destination (Join-Path $root 'Launch.exe') -Force

Write-Host ''
Write-Host "Staged bin\skeet_client.dll and Launch.exe ($total/$total suites passed)."
Write-Host 'Not run in the game. Restart CS:GO, then run Launch.exe.'
