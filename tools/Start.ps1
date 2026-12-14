[CmdletBinding()]
param(
    [string]$GamePath,
    [switch]$Check,
    [switch]$Inspect
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$supportRoot = $PSScriptRoot
$root = Split-Path $PSScriptRoot -Parent

try {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        $arguments = @(
            '-NoLogo', '-NoProfile', '-ExecutionPolicy', 'Bypass',
            '-File', ('"' + $PSCommandPath + '"')
        )
        if ($GamePath) {
            if ($GamePath.Contains('"')) { throw 'Invalid game path.' }
            $arguments += @('-GamePath', ('"' + $GamePath + '"'))
        }
        if ($Check) { $arguments += '-Check' }
        if ($Inspect) { $arguments += '-Inspect' }
        $elevated = Start-Process -FilePath "$PSHOME\powershell.exe" -ArgumentList $arguments -Verb RunAs -Wait -PassThru
        exit $elevated.ExitCode
    }

    $dllPath = Join-Path $root 'bin\skeet_client.dll'
    if (!(Test-Path -LiteralPath $dllPath)) { throw 'bin\skeet_client.dll is missing. Run build.ps1 first.' }
    $dll = (Resolve-Path -LiteralPath $dllPath).Path
    $buildInfo = Join-Path $root 'bin\BUILD.json'
    if (Test-Path -LiteralPath $buildInfo) {
        $info = Get-Content -LiteralPath $buildInfo -Raw | ConvertFrom-Json
        Write-Host ('Build ' + $info.built + ' | dll ' + $info.dll_sha256.Substring(0, 12) + ' | ' + $info.tests_passed + ' suites passed')
    }
    Write-Host ('DLL: ' + $dll)

    $localRuntime = & (Join-Path $supportRoot 'Ensure-Prerequisites.ps1') -PackageRoot $supportRoot
    $python = $localRuntime.Python
    $dependencies = $localRuntime.Dependencies
    $loader = Join-Path $supportRoot 'load_source_dll.py'
    $loaderArguments = @($loader, '--dll', $dll)

    if ($Check) {
        $loaderArguments += '--check'
    } else {
        $targets = @(Get-Process -Name csgo -ErrorAction SilentlyContinue)
        if ($GamePath) {
            $GamePath = (Resolve-Path -LiteralPath $GamePath).Path
            if ([IO.Path]::GetFileName($GamePath) -ine 'csgo.exe') {
                throw 'Select the restored csgo.exe.'
            }
            $targets = @($targets | Where-Object { $_.Path -eq $GamePath })
        }

        if (!$targets.Count -and !$Inspect) {
            if (!$GamePath) {
                Add-Type -AssemblyName System.Windows.Forms
                $dialog = [Windows.Forms.OpenFileDialog]::new()
                try {
                    $dialog.Title = 'Select the restored CS:GO executable'
                    $dialog.Filter = 'CS:GO executable (csgo.exe)|csgo.exe'
                    if ($dialog.ShowDialog() -ne [Windows.Forms.DialogResult]::OK) {
                        throw 'Game selection canceled.'
                    }
                    $GamePath = $dialog.FileName
                } finally { $dialog.Dispose() }
            }
            Write-Host 'Starting the restored CS:GO with -steam -insecure.'
            Start-Process -FilePath $GamePath -WorkingDirectory (Split-Path -Parent $GamePath) -ArgumentList '-steam', '-insecure' | Out-Null
            $deadline = [Diagnostics.Stopwatch]::StartNew()
            do {
                $targets = @(Get-Process -Name csgo -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $GamePath })
                if ($targets.Count) { break }
                Start-Sleep -Milliseconds 500
            } while ($deadline.Elapsed.TotalSeconds -lt 30)
        }
        if ($targets.Count -ne 1) {
            throw 'Exactly one matching csgo.exe is required. Use -GamePath to select an instance.'
        }
        $target = $targets[0]

        if (!$Inspect) {
            Write-Host 'Waiting for CS:GO and the Steam overlay modules.'
            $previousPath = $env:PYTHONPATH
            try {
                $env:PYTHONPATH = $dependencies
                & $python -X utf8 (Join-Path $supportRoot 'wait_game_modules.py') --pid $target.Id
            } finally { $env:PYTHONPATH = $previousPath }
            if ($LASTEXITCODE -ne 0) { throw 'The game module readiness check failed.' }
        }
        # The loader refuses a skeet_client.dll loaded from any other path,
        # so a build from another folder already in the game stops here.
        $loaderArguments += @('--pid', [string]$target.Id, '--reuse')
        if ($Inspect) { $loaderArguments += '--inspect' }
    }

    $previousPath = $env:PYTHONPATH
    try {
        $env:PYTHONPATH = $dependencies
        & $python -X utf8 @loaderArguments
        $result = $LASTEXITCODE
    } finally { $env:PYTHONPATH = $previousPath }
    if ($result -eq 0 -and !$Check) { Write-Host 'Source DLL initialized successfully.' }
    exit $result
} catch {
    [Console]::Error.WriteLine($_.Exception.GetBaseException().Message)
    exit 1
}
