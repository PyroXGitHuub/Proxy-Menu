# Proxy Menu - Installer / Deinstaller für Vodkas Mod-Loader (mods-Ordner neben vodka.exe). Kopiert, sichert oder löscht nur Menü-Dateien.
param([switch]$Deinstallieren, [string]$VodkaDir, [switch]$OhnePause)
$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$Pkg = Split-Path -Parent $Here

function Say($t, $c = 'Cyan') { Write-Host $t -ForegroundColor $c }
function Pause-End { if (-not $OhnePause) { Read-Host 'Enter zum Beenden' | Out-Null } }
# Pfade ohne Benutzernamen anzeigen (für Videos)
function Show-Path($p) {
    $map = @(
        @([Environment]::GetFolderPath('Desktop'), 'Desktop'),
        @([Environment]::GetFolderPath('MyDocuments'), 'Dokumente'),
        @((Join-Path $env:USERPROFILE 'Downloads'), 'Downloads'),
        @($env:USERPROFILE, 'Benutzer'))
    foreach ($m in $map) { if ($m[0] -and $p.StartsWith($m[0], 'OrdinalIgnoreCase')) { return $m[1] + $p.Substring($m[0].Length) } }
    $p
}
# Vodka lädt die Mods aus dem Ordner "mods" neben vodka.exe.
function Get-VodkaRoot($dir) {
    if ($dir -and (Test-Path (Join-Path $dir 'vodka.exe'))) { return $dir }
    $null
}
function Find-Vodkas {
    $roots = @((Join-Path $env:USERPROFILE 'Downloads'), [Environment]::GetFolderPath('Desktop'), [Environment]::GetFolderPath('MyDocuments'))
    Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Root -match '^[A-Z]:\\$' -and $_.Used -gt 0 } | ForEach-Object {
        $roots += $_.Root; $roots += (Join-Path $_.Root 'Games') }
    $found = New-Object System.Collections.Generic.List[string]
    foreach ($r in ($roots | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique)) {
        $queue = New-Object System.Collections.Queue
        $queue.Enqueue([pscustomobject]@{ Dir = $r; Depth = 0 })
        while ($queue.Count) {
            $item = $queue.Dequeue()
            $root = Get-VodkaRoot $item.Dir
            if ($root) { if (-not $found.Contains($root)) { $found.Add($root) } continue }
            if ($item.Depth -ge 3) { continue }
            try { Get-ChildItem $item.Dir -Directory -ErrorAction Stop | Where-Object { $_.Name -notmatch '^(Windows|Program Files.*|ProgramData|\$.*|AppData|System Volume Information)$' } |
                ForEach-Object { $queue.Enqueue([pscustomobject]@{ Dir = $_.FullName; Depth = $item.Depth + 1 }) } } catch {}
        }
    }
    $found
}

Say "=== Proxy Menu ===" 'Magenta'
# 1. Vodka-Ordner
$root = $null
if ($VodkaDir) { $root = Get-VodkaRoot $VodkaDir }
if (-not $root) { $root = Get-VodkaRoot (Split-Path $Pkg -Parent) }   # Zip im Vodka-Ordner entpackt
if (-not $root) { $root = Get-VodkaRoot (Split-Path (Split-Path $Pkg -Parent) -Parent) }   # ...oder in dessen mods-Ordner
if (-not $root) {
    Say 'Suche Vodka in Downloads, Desktop, Dokumente und auf den Laufwerken ...'
    $list = @(Find-Vodkas)
    if ($list.Count -eq 0) { Say 'Kein Vodka-Ordner (mit vodka.exe) gefunden. Entpack dieses Zip in deinen Vodka-Ordner und versuch es nochmal.' 'Red'; Pause-End; exit 1 }
    if ($list.Count -eq 1) { $root = $list[0] }
    else {
        for ($i = 0; $i -lt $list.Count; $i++) { Write-Host ("  {0}) {1}" -f ($i + 1), (Show-Path $list[$i])) }
        $n = Read-Host 'Welcher? (Nummer)'
        if ($n -notmatch '^\d+$' -or [int]$n -lt 1 -or [int]$n -gt $list.Count) { Say 'Ungültige Nummer.' 'Red'; exit 1 }
        $root = $list[[int]$n - 1]
    }
}
Say ("Vodka: " + (Show-Path $root)) 'Green'
$mods = Join-Path $root 'mods'
$shvi = Join-Path $mods 'shvi'
$record = Join-Path $shvi 'proxymenu-installiert.txt'
$loader = Join-Path $mods 'ProxyMenu.dll'
$loaderOff = "$loader.disabled"   # so schaltet der Vodka-Launcher (Mods) eine Mod aus

if (Get-Process vodka -ErrorAction SilentlyContinue) { Say 'Schließ zuerst das Spiel.' 'Red'; Pause-End; exit 1 }

if ($Deinstallieren) {
    foreach ($f in @($loader, $loaderOff, (Join-Path $shvi 'plugins\proxy_menu.asi'), $record)) { if (Test-Path $f) { Remove-Item $f -Force } }
    # Den ScriptHook-VI-Kern nur entfernen, wenn kein anderes Plugin mehr da ist.
    $plugins = Join-Path $shvi 'plugins'
    $others = @(); if (Test-Path $plugins) { $others = @(Get-ChildItem $plugins -Filter *.asi -ErrorAction SilentlyContinue) }
    if ($others.Count -eq 0 -and (Test-Path $shvi)) {
        # Einstellungen, Outfits und gespeicherte Autos nicht wegwerfen: nach mods-sicherung\ (dort lädt Vodka nichts).
        $mine = @(Get-ChildItem $shvi -Filter 'proxy*.ini' -File -ErrorAction SilentlyContinue)
        if ($mine.Count) {
            $bak = Join-Path $root ('mods-sicherung\ProxyMenu-Einstellungen-' + (Get-Date -Format 'yyyy-MM-dd_HH-mm'))
            New-Item -ItemType Directory -Force $bak | Out-Null
            $mine | Copy-Item -Destination $bak -Force
            Say "Deine Einstellungen und gespeicherten Autos sind gesichert in: $bak"
        }
        Remove-Item $shvi -Recurse -Force
    }
    if ((Test-Path $mods) -and -not (Get-ChildItem $mods -Force)) { Remove-Item $mods -Force }
    Say 'Proxy Menu deinstalliert.' 'Green'
    if ($others.Count) { Say ('Der ScriptHook-VI-Kern bleibt, weil noch andere Plugins da sind: ' + (($others | ForEach-Object Name) -join ', ')) }
    Pause-End
    exit 0
}

# 2. CocoGameOver Menu ersetzen (beide Menüs zusammen gehen nicht: gleiche Tasten, gleicher Kern).
#    Nichts wird gelöscht: seine Dateien wandern nach mods-sicherung\ neben vodka.exe (dort lädt Vodka nichts).
$cocoMove = @('CocoGameOver.dll', 'CocoGameOver.dll.disabled', 'shvi\plugins\cocogameover_menu.asi', 'shvi\cocogameover-instalado.txt', 'shvi\cocogameover.ini', 'shvi\cocogameover_conjuntos.ini')
$cocoCopy = @('shvi\shvi_core.dll', 'shvi\shvi_crash.exe', 'shvi\natives\1794606036.json', 'shvi\trainer_names.txt')   # werden gleich überschrieben
$found = @($cocoMove | Where-Object { Test-Path (Join-Path $mods $_) })
if ($found.Count) {
    $bak = Join-Path $root ('mods-sicherung\CocoGameOver-' + (Get-Date -Format 'yyyy-MM-dd_HH-mm'))
    foreach ($rel in $cocoCopy) {
        $f = Join-Path $mods $rel
        if (Test-Path $f) { $d = Join-Path $bak $rel; New-Item -ItemType Directory -Force (Split-Path $d -Parent) | Out-Null; Copy-Item $f $d -Force }
    }
    foreach ($rel in $found) {
        $d = Join-Path $bak $rel; New-Item -ItemType Directory -Force (Split-Path $d -Parent) | Out-Null
        Move-Item (Join-Path $mods $rel) $d -Force
    }
    Say ('CocoGameOver Menu ersetzt. Gesichert in ' + (Show-Path $bak) + ' (zurück: Inhalt wieder nach mods kopieren).') 'Yellow'
}

# 3. Kopieren (Einstellungen und Outfits des Benutzers bleiben)
$src = Join-Path $Pkg 'mods'
if (-not (Test-Path (Join-Path $src 'ProxyMenu.dll'))) { Say 'Im Paket fehlt der Ordner mods (mit ProxyMenu.dll). Zip nochmal komplett entpacken.' 'Red'; Pause-End; exit 1 }
$wasOff = (Test-Path $loaderOff) -and -not (Test-Path $loader)
New-Item -ItemType Directory -Force $shvi | Out-Null
$keep = @('proxy.ini', 'proxy_outfits.ini', 'proxy_garage.ini')
Get-ChildItem $src -Recurse -File | ForEach-Object {
    $rel = $_.FullName.Substring($src.Length + 1)
    $dst = Join-Path $mods $rel
    if ($rel -eq 'ProxyMenu.dll' -and $wasOff) { $dst = $loaderOff }   # im Launcher ausgeschaltet: bleibt aus
    if ($keep -contains $_.Name -and (Test-Path $dst)) { return }
    New-Item -ItemType Directory -Force (Split-Path $dst -Parent) | Out-Null
    Copy-Item $_.FullName $dst -Force
}
if ((Test-Path $loader) -and (Test-Path $loaderOff)) { Remove-Item $loaderOff -Force }
"Proxy Menu installiert $(Get-Date -Format s)" | Set-Content $record -Encoding UTF8

# 4. Hinweise
if ($env:LARP_NO_MODS -eq '1' -or [Environment]::GetEnvironmentVariable('LARP_NO_MODS', 'User') -eq '1') {
    Say 'Achtung: LARP_NO_MODS=1 steht in deinen Windows-Variablen, dann lädt Vodka keine Mods. Entfern sie.' 'Yellow'
}
if ($wasOff) { Say 'Proxy Menu ist im Vodka-Launcher ausgeschaltet: unter Mods wieder einschalten.' 'Yellow' }
if (Get-ChildItem $mods -Filter 'ViceHook.dll' -ErrorAction SilentlyContinue | Select-Object -First 1) {
    Say 'ViceHook gefunden: die Story-Werkzeuge (Missionen bestehen, Kapitel springen) sind verfügbar.' 'Green'
} else {
    Say 'Hinweis: Für "Story & Missionen" (bestehen, Kapitel springen) braucht es zusätzlich ViceHook (siehe LIESMICH.txt). Alles andere geht ohne.'
}
Say ''
Say 'Installiert. Im Vodka-Launcher steht es unter Mods als ProxyMenu.dll (dort an/aus).' 'Green'
Say 'Spiel starten und im Spiel F4 drücken (oder RB + links am Controller).' 'Green'
Say 'Taste, Sprache, Design und mehr stellst du im Menü unter Einstellungen ein (gespeichert in mods\shvi\proxy.ini).'
Say 'Wenn nichts erscheint: im Launcher unter Console nachsehen und mods\shvi\shvi.log ansehen.'
Pause-End
