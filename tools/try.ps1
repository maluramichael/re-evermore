# Frisch Gebautes direkt ausprobieren: startet evermore.exe an der Stelle, um die es geht, mit echter Tastatur. Ohne
# Namen kommt die Auswahl. Die Stellen stehen in tools/try.txt (neues Merkmal gebaut: eine Zeile dazu).
#   pwsh -File tools/try.ps1                     Liste, Nummer eingeben
#   pwsh -File tools/try.ps1 dschungel           direkt starten
#   pwsh -File tools/try.ps1 kampf -Background   unsichtbar (Hintergrundmodus): das Fenster liegt außerhalb der
#                                                Bildschirme, ein Klick auf das Taskleistensymbol holt es, X schickt es
#                                                zurück. -Quit <s> beendet nach s Sekunden (Vorgabe 600).
#   pwsh -File tools/try.ps1 kampf -Wide off     Zusatzschalter der Engine hinten anhängen (-Extra "-hud center")
# ROM: Europa (.local/roms/*Europe*.sfc), sonst -Rom <datei>. Meldungen der Engine: .local/bin/evermore.log.
param([string]$Name = "", [switch]$Background, [int]$Quit = 600, [string]$Wide = "", [string]$Extra = "", [string]$Rom = "")
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $repo ".local/bin"
$presets = [ordered]@{}
foreach ($line in Get-Content -Encoding utf8 (Join-Path $PSScriptRoot "try.txt")) {
	if (-not $line.Trim() -or $line.StartsWith("#")) { continue }
	$n, $text, $args = $line -split "\|", 3 | ForEach-Object { $_.Trim() }
	$presets[$n] = @{ text = $text; args = @($args -split " " | Where-Object { $_ }) }
}
if (-not $Name) {
	$i = 0
	foreach ($k in $presets.Keys) { $i++; Write-Host ("{0}  {1,-12} {2}" -f $i, $k, $presets[$k].text) }
	$pick = Read-Host "Nummer oder Name"
	$Name = if ($pick -match "^\d+$") { @($presets.Keys)[[int]$pick - 1] } else { $pick }
}
if (-not $presets.Contains($Name)) { throw "try: '$Name' steht nicht in tools/try.txt" }
if (-not $Rom) { $Rom = (Get-ChildItem (Join-Path $repo ".local/roms") -Filter "*Europe*.sfc" | Select-Object -First 1).FullName }
if (-not $Rom) { throw "try: keine ROM unter .local/roms, -Rom <datei> angeben" }
$a = @("-rom", "`"$Rom`"") + @($presets[$Name].args)
if ($Wide) { $a += @("-wide", $Wide) }
if ($Extra) { $a += @($Extra -split " " | Where-Object { $_ }) }
if ($Background) {
	$env:EVERMORE_BACKGROUND = "1"
	$a += @("-quit", "$Quit")
} else {
	Remove-Item env:EVERMORE_BACKGROUND -ErrorAction SilentlyContinue
}
Start-Process -FilePath (Join-Path $bin "evermore.exe") -ArgumentList $a -WorkingDirectory $bin
Write-Host "try: $Name gestartet ($($a -join ' '))"
