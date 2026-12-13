# Self-test of tools/ci/install_nsis.ps1 (hash check only: no download, no makensis):  pwsh -NoProfile -File tools/ci/test/install_nsis.tests.ps1
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\install_nsis.ps1')
$fails = 0
function Assert([bool]$ok, [string]$what) { if ($ok) { Write-Host "  ok   $what" } else { Write-Host "  FAIL $what"; $script:fails++ } }
$pj = Get-Content (Join-Path $PSScriptRoot '..\nsis-pin.json') -Raw | ConvertFrom-Json
Assert ($pj.sha256 -match '^[0-9a-f]{64}$') 'the pin holds a 64-hex SHA-256'
Assert ($pj.url -match '^https://' -and $pj.url -like "*nsis-$($pj.version).zip") 'the pin is an https url of the pinned version'
$t = Join-Path ([IO.Path]::GetTempPath()) ('nsis-pin-test-' + [guid]::NewGuid())
New-Item -ItemType Directory $t | Out-Null
$f = Join-Path $t 'a.zip'
[IO.File]::WriteAllBytes($f, [byte[]](1..200))
$h = (Get-FileHash $f -Algorithm SHA256).Hash
Assert (Test-NsisZipHash $f $h) 'a file whose SHA-256 equals the pin passes (either case)'
Assert (Test-NsisZipHash $f $h.ToLowerInvariant()) 'lower case too'
[IO.File]::WriteAllBytes($f, [byte[]](1..201))
Assert (-not (Test-NsisZipHash $f $h)) 'one byte more: refused (red control)'
# the whole script, offline, with a wrong file: it refuses and exits 1
$bad = Join-Path $t 'bad.zip'; [IO.File]::WriteAllBytes($bad, [byte[]](5..50))
$out = & pwsh -NoProfile -File (Join-Path $PSScriptRoot '..\install_nsis.ps1') -Dest (Join-Path $t 'd') -Zip $bad 2>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $out -match 'refused') 'the script refuses a zip that is not the pinned one (exit 1)'
# the failure CI 49087838707 showed: an HTML interstitial page instead of the zip is named as such
$page = Join-Path $t 'page.zip'; [IO.File]::WriteAllText($page, "<!doctype html>`n<html><head></head><body>Your download will start shortly</body></html>")
Assert (Test-LooksLikeHtml $page) 'an HTML page is recognised'
Assert (-not (Test-LooksLikeHtml $bad)) 'binary bytes are not taken for HTML'
$out = & pwsh -NoProfile -File (Join-Path $PSScriptRoot '..\install_nsis.ps1') -Dest (Join-Path $t 'd2') -Zip $page 2>&1 | Out-String
Assert ($LASTEXITCODE -eq 1 -and $out -match 'HTML page' -and $out -match 'refused') 'the script says so when the download is an HTML page (exit 1)'
Assert ((Get-Content (Join-Path $PSScriptRoot '..\install_nsis.ps1') -Raw) -match "-UserAgent 'mithnah-ci-nsis-fetch'") 'the download names itself with a plain User-Agent'
Remove-Item $t -Recurse -Force
if ($fails) { Write-Host "$fails assertion(s) FAILED"; exit 1 }
Write-Host 'install_nsis self-test: all assertions passed'
exit 0
