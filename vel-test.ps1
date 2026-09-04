# vel test - Veldanava test runner
# Usage: powershell -ExecutionPolicy Bypass -File vel-test.ps1

param(
    [string]$PositiveDir = "tests\positive",
    [string]$NegativeDir = "tests\negative",
    [string]$Veldanc = "build\veldanc.exe"
)

$ErrorActionPreference = "Stop"
$root = (Get-Location).Path

if (-not (Test-Path $Veldanc)) {
    Write-Host "[ERROR] veldanc not found at $Veldanc" -ForegroundColor Red
    Write-Host "Run 'cmake --build build' first"
    exit 1
}

$env:PATH = (Split-Path $Veldanc -Parent) + ";$root\build\Veldanava\compiler;" + $env:PATH

function Test-Dir {
    param([string]$Dir, [string]$Label, [bool]$ExpectPass)
    Write-Host ""
    Write-Host "=== $Label ===" -ForegroundColor Cyan
    $pass = 0; $fail = 0; $failList = @()
    Get-ChildItem $Dir -Filter "*.veldanava" | ForEach-Object {
        $out = "C:\Veldanava\build\vel_test_out.veldora"
        Remove-Item $out -ErrorAction SilentlyContinue
        $srcCopy = Join-Path $env:TEMP "vel_test_src.veldanava"
        Copy-Item $_.FullName $srcCopy -Force
        # Write tiny batch file to set PATH and call veldanc
        $bat = Join-Path $env:TEMP "vel_run.bat"
        Set-Content -Path $bat -Value "@echo off`r`nset PATH=C:\Veldanava\build\Veldanava\compiler;%PATH%`r`n`"$Veldanc`" `"$srcCopy`" -o `"$out`"`r`nexit /B %ERRORLEVEL%"
        $proc = Start-Process -FilePath "cmd.exe" -ArgumentList @("/c", $bat) -NoNewWindow -Wait -PassThru -WorkingDirectory "C:\Veldanava" -RedirectStandardOutput "$env:TEMP\vel_stdout.txt" -RedirectStandardError "$env:TEMP\vel_stderr.txt"
        $ok = ($proc.ExitCode -eq 0)
        $isPass = ($ok -eq $ExpectPass)
        if ($isPass) {
            $pass++
            Write-Host "  [PASS] $($_.Name)" -ForegroundColor Green
        } else {
            $fail++
            $failList += $_.Name
            $color = if ($ExpectPass) { "Red" } else { "Yellow" }
            $label2 = if ($ExpectPass) { "FAIL" } else { "WRONG PASS" }
            Write-Host "  [$label2] $($_.Name) exit=$($proc.ExitCode)" -ForegroundColor $color
        }
        Remove-Item $srcCopy -ErrorAction SilentlyContinue
        Remove-Item $bat -ErrorAction SilentlyContinue
    }
    Write-Host "  ---"
    Write-Host "  $Label : pass=$pass fail=$fail"
    return $fail
}

$pos = Test-Dir $PositiveDir "POSITIVE" $true
$neg = Test-Dir $NegativeDir "NEGATIVE" $false

Write-Host ""
Write-Host "=================" -ForegroundColor Cyan
if ($pos -eq 0 -and $neg -eq 0) {
    Write-Host "  ALL TESTS PASSED" -ForegroundColor Green
    exit 0
} else {
    Write-Host "  SOME TESTS FAILED ($pos positive, $neg negative)" -ForegroundColor Red
    exit 1
}
