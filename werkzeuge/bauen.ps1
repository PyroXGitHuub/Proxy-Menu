# Proxy Menu - baut alles aus dem Quellcode dieses Ordners und packt das fertige Zip.
# Benutzung: Doppelklick auf BAUEN.cmd (sonst nichts nötig).
$ErrorActionPreference = 'Stop'
$Version = '1.4'
$Root = Split-Path -Parent $PSScriptRoot
$Build = Join-Path $Root 'build'
$Out = Join-Path $Root 'ausgabe'

function Say($t, $c = 'Cyan') { Write-Host $t -ForegroundColor $c }
# Startet ein Programm und zeigt seine Ausgabe (landet auch in bauen-log.txt)
function Run($exe, [string[]]$params) {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    & $exe @params 2>&1 | ForEach-Object { "$_" } | Out-Host
    $code = $LASTEXITCODE; $ErrorActionPreference = $old
    return $code
}

Say "=== Proxy Menu ${Version} - bauen ===" 'Magenta'

# 1. Visual Studio (Build Tools) mit C++
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = $null
if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json | ConvertFrom-Json | Select-Object -First 1
}
if (-not $vs) {
    Say 'Visual Studio Build Tools mit C++ nicht gefunden.' 'Yellow'
    Say 'Kostenlos und offiziell von Microsoft. Installieren mit:' 'Yellow'
    Write-Host '  winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"'
    exit 1
}
Say "Visual Studio: $($vs.displayName)"

# 2. CMake: das von Visual Studio
$cmake = Join-Path $vs.installationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $cmake)) { $c = Get-Command cmake -ErrorAction SilentlyContinue; if ($c) { $cmake = $c.Source } }
if (-not (Test-Path $cmake)) { Say 'CMake fehlt. Im Visual Studio Installer "C++-CMake-Tools für Windows" anhaken.' 'Red'; exit 1 }

$major = [int]($vs.installationVersion.Split('.')[0])
$gen = switch ($major) { 17 { 'Visual Studio 17 2022' } 18 { 'Visual Studio 18 2026' } default { "Visual Studio $major" } }

# 3. Konfigurieren und bauen (keine Downloads: alles liegt in third_party)
if (Run $cmake @('-S', $Root, '-B', $Build, '-G', $gen, '-A', 'x64')) { Say 'Fehler beim Konfigurieren.' 'Red'; exit 1 }
if (Run $cmake @('--build', $Build, '--config', 'Release', '--target', 'shvi_core', 'shvi_crash', 'proxy_loader', 'proxy_menu', '--', '/m')) { Say 'Fehler beim Bauen.' 'Red'; exit 1 }

# 4. Paket zusammenstellen
$name = "ProxyMenu-Vodka-v$Version"
$pkg = Join-Path $Out $name
if (Test-Path $pkg) { Remove-Item $pkg -Recurse -Force }
$mods = Join-Path $pkg 'mods'   # genau das, was in Vodkas mods-Ordner gehört
New-Item -ItemType Directory -Force (Join-Path $mods 'shvi\plugins'), (Join-Path $mods 'shvi\natives') | Out-Null

function Find-Built($file) {
    $f = Get-ChildItem $Build -Recurse -Filter $file | Where-Object { $_.FullName -match '\\Release\\|\\plugins\\' } | Select-Object -First 1
    if (-not $f) { throw "$file nicht im build-Ordner gefunden" }
    $f.FullName
}
Copy-Item (Find-Built 'ProxyMenu.dll') $mods
Copy-Item (Find-Built 'shvi_core.dll') (Join-Path $mods 'shvi')
Copy-Item (Find-Built 'shvi_crash.exe') (Join-Path $mods 'shvi')
Copy-Item (Find-Built 'proxy_menu.asi') (Join-Path $mods 'shvi\plugins')
Copy-Item (Join-Path $Root 'third_party\scripthook-vi\nativedb\db\1794606036\native_table_full.json') (Join-Path $mods 'shvi\natives\1794606036.json')
Copy-Item (Join-Path $Root 'third_party\scripthook-vi\samples\trainer\trainer_names_objects.txt') (Join-Path $mods 'shvi\trainer_names.txt')

Copy-Item (Join-Path $Root 'paket\*') $pkg -Recurse -Force
Copy-Item (Join-Path $Root 'LICENSE') (Join-Path $pkg 'LIZENZ-GPL-3.0.txt')

# Quellcode ins Zip (GPL-3.0)
$src = Join-Path $env:TEMP "proxy-src-$PID"
if (Test-Path $src) { Remove-Item $src -Recurse -Force }
New-Item -ItemType Directory $src | Out-Null
Get-ChildItem $Root -Force | Where-Object { $_.Name -notin @('build', 'ausgabe', '.git', 'bauen-log.txt') } | Copy-Item -Destination $src -Recurse -Force
Compress-Archive -Path (Join-Path $src '*') -DestinationPath (Join-Path $pkg 'quellcode.zip') -Force
Remove-Item $src -Recurse -Force

$zip = Join-Path $Out "$name.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $pkg -DestinationPath $zip
Say ''
Say "Fertig: $zip" 'Green'
Get-ChildItem $mods -Recurse -File | ForEach-Object {
    '{0}  {1}' -f (Get-FileHash $_.FullName -Algorithm SHA256).Hash, $_.FullName.Substring($pkg.Length + 1)
}
'{0}  {1}' -f (Get-FileHash $zip -Algorithm SHA256).Hash, (Split-Path $zip -Leaf)
