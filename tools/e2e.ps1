# end to end check without the game: one relay server, N test hosts each loading the asi with
# the simulated car. every host must connect and see the other N-1 cars moving.
# run build.bat first. pass -Server host:port to test a deployed relay instead of a local one.
param(
    [int]$Players = 2,
    [int]$Port = 27999,
    [int]$TimeoutSeconds = 15,
    [string]$Server = '',
    # overrides the key built into the mod, to check that a wrong one is refused
    [string]$ClientKey = '',
    # log folder name, so several runs can go at once (give each its own -Port too)
    [string]$Tag = 'default'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$serverExe = Join-Path $root 'build\shmp-server.exe'
$hostExe = Join-Path $root 'build\mod\shmp_host.exe'
$asi = Join-Path $root 'build\mod\starsky_mp.asi'
foreach ($f in $serverExe, $hostExe, $asi) {
    if (-not (Test-Path $f)) { throw "missing $f, run build.bat first" }
}

$logDir = Join-Path $root "build\e2e\$Tag"
New-Item -ItemType Directory -Force $logDir | Out-Null
Remove-Item (Join-Path $logDir '*') -Recurse -Force -ErrorAction SilentlyContinue

$srv = $null
if (-not $Server) {
    $Server = "127.0.0.1:$Port"
    $env:SHMP_JOIN_KEY = (Get-Content (Join-Path $root 'join.key') -Raw).Trim()
    $sentDir = Join-Path $logDir 'sent'
    New-Item -ItemType Directory -Force $sentDir | Out-Null
    $srv = Start-Process $serverExe -ArgumentList '-listen', $Server, '-logs', "`"$sentDir`"" -PassThru -NoNewWindow `
        -RedirectStandardError (Join-Path $logDir 'server.log')
    Remove-Item Env:SHMP_JOIN_KEY
}
$failed = 0
try {
    Start-Sleep -Milliseconds 300
    $env:SHMP_SERVER = $Server
    if ($ClientKey) { $env:SHMP_JOIN_KEY = $ClientKey }
    $env:SHMP_ROOM = "e2e-$PID"
    $procs = foreach ($i in 1..$Players) {
        $env:SHMP_NAME = "player$i"
        $env:SHMP_LOG = Join-Path $logDir "player$i.log"
        Start-Process $hostExe -ArgumentList "`"$asi`"", ($Players - 1), $TimeoutSeconds -PassThru -NoNewWindow `
            -RedirectStandardOutput (Join-Path $logDir "player$i.out")
    }
    foreach ($p in $procs) { $p.WaitForExit() }
    foreach ($i in 1..$Players) {
        $code = $procs[$i - 1].ExitCode
        "player$i exit $code  " + (Get-Content (Join-Path $logDir "player$i.out") -Raw).Trim()
        if ($code -ne 0) { $failed++ }
    }
    if ($srv -and -not $ClientKey) {
        # each player's log must have reached the relay unchanged
        foreach ($i in 1..$Players) {
            $sent = Get-ChildItem $sentDir -Filter "*_player${i}_*.log" | Get-Content -Raw
            $own = (Get-Content (Join-Path $logDir "player$i.log") -Raw) -replace "`r`n", "`n"
            if (-not $sent -or $sent -notmatch 'connected as player' -or -not $own.StartsWith($sent)) {
                "player$i log did not reach the relay"
                $failed++
            }
        }
    }
}
finally {
    if ($srv) { Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue }
    Remove-Item Env:SHMP_SERVER, Env:SHMP_ROOM, Env:SHMP_NAME, Env:SHMP_LOG, Env:SHMP_JOIN_KEY -ErrorAction SilentlyContinue
}

if ($failed) { "e2e FAILED ($failed of $Players), logs in build\e2e\$Tag"; exit 1 }
"e2e ok, logs in build\e2e\$Tag"
