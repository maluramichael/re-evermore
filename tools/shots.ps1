# Erzeugt alle Galerie-Bilder neu und schreibt die Galerie ins README.
#   pwsh -File tools/shots.ps1 [-Only name1,name2] [-Copy <ordner>]   Bilder aufnehmen (braucht Spieldaten)
#   pwsh -File tools/shots.ps1 -Check                                  nur prüfen: Galerie im README passt zu
#                                                                      docs/images/shots.txt, alle Bilder da
# Vorlage: re-playbook/templates/tools/shots.ps1 (nach re-nfsu tools/shots.ps1; HANDBUCH.md Abschnitt 21).
# Im Projekt nur den Block "Projekt" anpassen und docs/images/shots.txt schreiben.
#
# docs/images/shots.txt, je Zeile:  name | Bildunterschrift (englisch) | Argumente der Engine
#   menu  | Main menu                  | -mode menu -shot-at 4
#   chapel| The hero at the chapel     | -level 1 -cam 1200,800 -shot-at 6
# Jede Aufnahme: Engine im Hintergrundmodus (minimiert, ohne Fokus, ohne Ton), feste Auflösung, Bild aus dem eigenen
# Bildspeicher (-shot), dann als JPEG nach docs/images/<name>.jpg. Die Engine muss im Aufnahmemodus deterministisch
# sein (feste Zeitschritte, fester Zufall), damit dieselbe Szene dasselbe Bild ergibt.
# Danach steht die Galerie zwischen <!-- gallery:start --> und <!-- gallery:end --> im README (zwei Spalten).
# -Copy legt die Bilder zusätzlich mit Zeitstempel als Beleg ab (z. B. <Bilderordner>/).
param([string[]]$Only = @(), [string]$Copy = "", [switch]$Check)
$ErrorActionPreference = "Stop"

# Projekt
$Exe = "evermore.exe"                    # in .local/bin
$BackgroundEnv = "EVERMORE_BACKGROUND"   # Hintergrundmodus (HANDBUCH.md Abschnitt 18)
$Fixed = @()                             # gilt für jede Aufnahme (-res und -mute gibt es noch nicht)
$ShotAt = "-shot"                        # Schalter für die Bilddatei (BMP)
$Limit = 120                             # Sekunden je Aufnahme
$Width = 1024                            # Breite der JPEGs im Repo

$repo = Split-Path -Parent $PSScriptRoot
$images = Join-Path $repo "docs/images"
$list = Join-Path $images "shots.txt"
if (-not (Test-Path $list)) { throw "docs/images/shots.txt fehlt" }
$shots = Get-Content $list -Encoding utf8 | Where-Object { $_.Trim() -and -not $_.TrimStart().StartsWith("#") } | ForEach-Object {
	$name, $caption, $argLine = $_ -split "\|", 3 | ForEach-Object { $_.Trim() }
	if ($name -notmatch '^[a-z0-9-]+$') { throw "Name '$name' in shots.txt: nur a-z, 0-9 und -" }
	[pscustomobject]@{ Name = $name; Caption = $caption; Args = @(-split $argLine) }
}

function Get-Gallery {
	$rows = @("| | |", "|---|---|")
	for ($i = 0; $i -lt $shots.Count; $i += 2) {
		$cells = foreach ($s in $shots[$i..([Math]::Min($i + 1, $shots.Count - 1))]) { "![$($s.Caption)](docs/images/$($s.Name).jpg)<br>$($s.Caption)" }
		if (@($cells).Count -eq 1) { $cells = @($cells) + "" }
		$rows += "| $($cells -join ' | ') |"
	}
	return ($rows -join "`n")
}

function Set-Gallery([string]$text) {
	$block = "<!-- gallery:start -->`n$(Get-Gallery)`n<!-- gallery:end -->"
	if ($text -match "<!-- gallery:start -->") { return [regex]::Replace($text, "(?s)<!-- gallery:start -->.*?<!-- gallery:end -->", { param($m) $block }) }
	return $text.TrimEnd() + "`n`n## Screenshots`n`n$block`n"
}

$readmePath = Join-Path $repo "README.md"
$readme = (Get-Content $readmePath -Raw -Encoding utf8) -replace "`r`n", "`n"

if ($Check) {
	$missing = @($shots | Where-Object { -not (Test-Path (Join-Path $images "$($_.Name).jpg")) } | ForEach-Object { "docs/images/$($_.Name).jpg" })
	$stale = (Set-Gallery $readme) -ne $readme
	if ($missing.Count) { Write-Host "Bilder fehlen: $($missing -join ', ')" }
	if ($stale) { Write-Host "Galerie im README passt nicht zu docs/images/shots.txt: pwsh -File tools/shots.ps1" }
	if ($missing.Count -or $stale) { exit 1 }
	Write-Host "Galerie passt ($($shots.Count) Bilder)"
	exit 0
}

Add-Type -AssemblyName System.Drawing
$rom = Join-Path $repo ".local/roms/Secret of Evermore (Europe).sfc"  # re-evermore: ROM statt Spielordner
$bin = Join-Path $repo ".local/bin"
$tmp = Join-Path $repo ".local/shots"
New-Item -ItemType Directory -Force $tmp | Out-Null
Set-Item "Env:$BackgroundEnv" "1"
$jpeg = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq "image/jpeg" }
$quality = [System.Drawing.Imaging.EncoderParameters]::new(1)
$quality.Param[0] = [System.Drawing.Imaging.EncoderParameter]::new([System.Drawing.Imaging.Encoder]::Quality, [long]88)
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$failed = @()
foreach ($s in $shots) {
	if ($Only.Count -and $Only -notcontains $s.Name) { continue }
	$bmp = Join-Path $tmp "$($s.Name).bmp"
	Remove-Item $bmp -ErrorAction SilentlyContinue
	$argv = @("-rom", "`"$rom`"") + $Fixed + $s.Args + @($ShotAt, "`"$bmp`"")
	$p = Start-Process (Join-Path $bin $Exe) -ArgumentList $argv -WorkingDirectory $bin -WindowStyle Minimized -PassThru
	if (-not $p.WaitForExit($Limit * 1000)) { $p.Kill(); Write-Host "$($s.Name): Zeitgrenze" }
	if (-not (Test-Path $bmp)) { Write-Host "$($s.Name): kein Bild (Exit $($p.ExitCode))"; $failed += $s.Name; continue }
	$src = [System.Drawing.Image]::FromFile($bmp)
	$h = [int][Math]::Round($src.Height * $Width / $src.Width)
	$dst = [System.Drawing.Bitmap]::new($Width, $h)
	$g = [System.Drawing.Graphics]::FromImage($dst)
	# re-evermore: Pixelgrafik nächster Nachbar statt bikubisch, sonst verschwimmen die 16x16-Kacheln.
	$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
	$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
	$g.DrawImage($src, 0, 0, $Width, $h)
	$g.Dispose(); $src.Dispose()
	$out = Join-Path $images "$($s.Name).jpg"
	$dst.Save($out, $jpeg, $quality)
	$dst.Dispose()
	Remove-Item $bmp
	if ($Copy) {
		New-Item -ItemType Directory -Force $Copy | Out-Null
		Copy-Item $out (Join-Path $Copy "$stamp-$($s.Name).jpg")
	}
	Write-Host "$($s.Name): $out"
}
[System.IO.File]::WriteAllText($readmePath, (Set-Gallery $readme), [System.Text.UTF8Encoding]::new($false))
Write-Host "Galerie im README aktualisiert ($($shots.Count) Bilder)"
if ($failed.Count) { throw "ohne Bild: $($failed -join ', ')" }
