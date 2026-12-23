# signs the test build and puts it where testers' mods look for it. they get it the next time they
# start the game. bump mod/dev_build.txt and run build.bat first.
#
# dev_sign.key is the private key. it stays on this pc, whoever has it can run code on the testers' pcs.
# -NewKey makes a new one, testers then need a new setup.
param([switch]$NewKey, [string]$Out = '', [switch]$NoUpload)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$keyFile = Join-Path $root 'dev_sign.key'
$ec = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
if ($NewKey) {
    if (Test-Path $keyFile) { throw 'dev_sign.key is already there, move it away first' }
    [IO.File]::WriteAllText($keyFile, [Convert]::ToBase64String($ec.ExportPkcs8PrivateKey()))
    $q = $ec.ExportParameters($false).Q
    [IO.File]::WriteAllText((Join-Path $root 'mod\dev_update.pub'), [Convert]::ToHexString($q.X + $q.Y).ToLower() + "`n")
    'new key made, run build.bat'
    return
}
$n = 0
$ec.ImportPkcs8PrivateKey([Convert]::FromBase64String([IO.File]::ReadAllText($keyFile)), [ref]$n)
$build = [uint32](Get-Content (Join-Path $root 'mod\dev_build.txt')).Trim()
$body = [BitConverter]::GetBytes($build) + [IO.File]::ReadAllBytes((Join-Path $root 'build\mod\starsky_mp_probe.asi'))
$sig = $ec.SignData([byte[]]$body, [Security.Cryptography.HashAlgorithmName]::SHA256)
if (-not $Out) { $Out = Join-Path $root 'build\starsky_mp_dev.bin' }
[IO.File]::WriteAllBytes($Out, [byte[]]($sig + $body))
"build $build signed: $((Get-Item $Out).Length) bytes"
if (-not $NoUpload) {
    gh release upload dev $Out -R orestislef/starsky-mp --clobber
    if ($LASTEXITCODE) { throw 'upload failed' }
}
