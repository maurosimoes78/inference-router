# Starts two fake upstreams and the router, then drives some traffic.
# Usage: scripts\demo.ps1 [-BuildDir build] [-Telemetry auto] [-Requests 60]
param(
  [string]$BuildDir = "build",
  [string]$Telemetry = "auto",
  [int]$Requests = 60
)
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
# Multi-config generators (Visual Studio) put binaries under apps\<Config>.
$bin = @("apps\Release", "apps\RelWithDebInfo", "apps\Debug", "apps") |
  ForEach-Object { Join-Path $BuildDir $_ } |
  Where-Object { Test-Path (Join-Path $_ "inference-router.exe") } |
  Select-Object -First 1
if (-not $bin) { throw "inference-router.exe not found under $BuildDir\apps; build the project first" }
$dashboard = Join-Path $root "dashboard\dist"

$processes = @(
  Start-Process (Join-Path $bin "fake-upstream.exe") -ArgumentList "--port 9001 --model light-model --tps 120 --ttft-ms 40" -PassThru -NoNewWindow
  Start-Process (Join-Path $bin "fake-upstream.exe") -ArgumentList "--port 9002 --model heavy-model --tps 35 --ttft-ms 250" -PassThru -NoNewWindow
)
$routerArgs = "--config `"$root\config\router.example.json`" --telemetry $Telemetry"
if (Test-Path $dashboard) { $routerArgs += " --dashboard `"$dashboard`"" }
$processes += Start-Process (Join-Path $bin "inference-router.exe") -ArgumentList $routerArgs -PassThru -NoNewWindow

try {
  Start-Sleep -Seconds 1
  Write-Host "Dashboard: http://127.0.0.1:8080/  ·  Prometheus: http://127.0.0.1:8080/metrics"
  & (Join-Path $bin "ir-loadgen.exe") --requests $Requests --concurrency 4
  Write-Host "Press Enter to stop."
  [void][Console]::ReadLine()
}
finally {
  $processes | ForEach-Object { if (-not $_.HasExited) { Stop-Process -Id $_.Id } }
}
