# Erzeugt alle Galerie-Bilder neu und schreibt die Galerie ins README.
#   pwsh -File tools/shots.ps1 [-Only name1,name2] [-Copy <ordner>]   Bilder aufnehmen (braucht Spieldaten)
#   pwsh -File tools/shots.ps1 -Check                                  nur prüfen: Galerie im README passt zu
#                                                                      docs/images/shots.txt, alle Bilder da
# Vorlage: re-playbook/templates/tools/shots.ps1 (nach re-nfsu tools/shots.ps1; HANDBUCH.md Abschnitt 21).
#
# docs/images/shots.txt, je Zeile:  name | Bildunterschrift (englisch) | Argumente der Engine
#   glass-hall | Glass hall of the castle (map 16) | -room 16                      ganze Karte (-shot)
#   title      | Title screen                      | -shot-at 1900                  Bild 1900 des Ablaufs
#   intro      | Podunk, 1965                      | -keys @docs/images/keys-boy.txt -shot-at 3450
#   bolts      | Title lightning                   | -gif 1560 1860 3               animiert
#   flight     | The escape pod                    | -autopilot ../../tests/playthrough -pick 06-flug   Bild "shot flug" der Route (Pfad ab .local/bin)
# "@<pfad>" (relativ zum Repo) ist eine Tastendatei, die die Engine selbst liest (-keys @<datei>); hier wird nur der
# Pfad absolut, weil die Engine in .local/bin läuft. "-gif <von> <bis> <schritt>" nimmt die Bilder von..bis
# mit -shot-at auf und macht daraus docs/images/<name>.gif in halber Breite (Pillow über uv, 60 Bilder je Sekunde
# geteilt durch den Schritt).
# Jede Aufnahme: Engine im Hintergrundmodus (minimiert, ohne Fokus, ohne Ton), Bild aus dem eigenen Bildspeicher
# (-shot), dann als JPEG nach docs/images/<name>.jpg. Der Ablauf ist deterministisch (fester Logik-Takt, -shot-at
# spielt ohne Echtzeit), dieselbe Zeile ergibt dasselbe Bild.
# Danach steht die Galerie zwischen <!-- gallery:start --> und <!-- gallery:end --> im README (zwei Spalten).
# -Copy legt die Bilder zusätzlich mit Zeitstempel als Beleg ab (z. B. ein Bilderordner außerhalb des Repos).
param([string[]]$Only = @(), [string]$Copy = "", [switch]$Check)
$ErrorActionPreference = "Stop"

# Projekt
$Exe = "evermore.exe"                    # in .local/bin
$BackgroundEnv = "EVERMORE_BACKGROUND"   # Hintergrundmodus (HANDBUCH.md Abschnitt 18)
$Fixed = @()                             # gilt für jede Aufnahme (-res und -mute gibt es noch nicht)
$ShotAt = "-shot"                        # Schalter für die Bilddatei (BMP)
$Limit = 120                             # Sekunden je Aufnahme
$Width = 1024                            # Breite der JPEGs im Repo
$GifWidth = 512                          # Breite der GIFs

$repo = Split-Path -Parent $PSScriptRoot
$images = Join-Path $repo "docs/images"
$list = Join-Path $images "shots.txt"
if (-not (Test-Path $list)) { throw "docs/images/shots.txt fehlt" }
$shots = Get-Content $list -Encoding utf8 | Where-Object { $_.Trim() -and -not $_.TrimStart().StartsWith("#") } | ForEach-Object {
	$name, $caption, $argLine = $_ -split "\|", 3 | ForEach-Object { $_.Trim() }
	if ($name -notmatch '^[a-z0-9-]+$') { throw "Name '$name' in shots.txt: nur a-z, 0-9 und -" }
	$words = @(-split $argLine | ForEach-Object {
			if ($_.StartsWith("@")) { "@" + (Join-Path $repo $_.Substring(1)) } else { $_ }
		})
	$gif = $null
	$i = [array]::IndexOf($words, "-gif")
	if ($i -ge 0) {
		$gif = @([int]$words[$i + 1], [int]$words[$i + 2], [int]$words[$i + 3])
		$words = @($words | Select-Object -First $i) + @($words | Select-Object -Skip ($i + 4))
	}
	$pick = $null
	$i = [array]::IndexOf($words, "-pick")
	if ($i -ge 0) {
		$pick = $words[$i + 1]
		$words = @($words | Select-Object -First $i) + @($words | Select-Object -Skip ($i + 2))
	}
	$ext = if ($gif) { "gif" } else { "jpg" }
	[pscustomobject]@{ Name = $name; Caption = $caption; Args = $words; Gif = $gif; Ext = $ext; Pick = $pick }
}

function Get-Gallery {
	$rows = @("| | |", "|---|---|")
	for ($i = 0; $i -lt $shots.Count; $i += 2) {
		$cells = foreach ($s in $shots[$i..([Math]::Min($i + 1, $shots.Count - 1))]) { "![$($s.Caption)](docs/images/$($s.Name).$($s.Ext))<br>$($s.Caption)" }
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
	$missing = @($shots | Where-Object { -not (Test-Path (Join-Path $images "$($_.Name).$($_.Ext)")) } | ForEach-Object { "docs/images/$($_.Name).$($_.Ext)" })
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
# Bilder nie löschen: Rohbilder und GIF-Einzelbilder wandern nach .local/screenshots.
$keep = Join-Path $repo ".local/screenshots/galerie/$stamp"
New-Item -ItemType Directory -Force $keep | Out-Null

# Ein Bild der Engine als BMP; $null, wenn keins kam.
function Invoke-Shot([string[]]$argList, [string]$bmp) {
	if (Test-Path $bmp) { Move-Item $bmp (Join-Path $keep ("alt-" + (Split-Path -Leaf $bmp))) -Force }
	$argv = @("-rom", "`"$rom`"") + $Fixed + @($argList | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }) + @($ShotAt, "`"$bmp`"")
	$p = Start-Process (Join-Path $bin $Exe) -ArgumentList $argv -WorkingDirectory $bin -WindowStyle Minimized -PassThru
	if (-not $p.WaitForExit($Limit * 1000)) { $p.Kill(); Write-Host "$(Split-Path -Leaf $bmp): Zeitgrenze" }
	if (Test-Path $bmp) { return $bmp }
	Write-Host "$(Split-Path -Leaf $bmp): kein Bild (Exit $($p.ExitCode))"
	return $null
}

# Pixelgrafik nächster Nachbar statt bikubisch, sonst verschwimmen die Kacheln (re-evermore).
function Save-Scaled([string]$bmp, [string]$out, [int]$w, $format) {
	$src = [System.Drawing.Image]::FromFile($bmp)
	$h = [int][Math]::Round($src.Height * $w / $src.Width)
	$dst = [System.Drawing.Bitmap]::new($w, $h)
	$g = [System.Drawing.Graphics]::FromImage($dst)
	$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
	$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
	$g.DrawImage($src, 0, 0, $w, $h)
	$g.Dispose(); $src.Dispose()
	if ($format) { $dst.Save($out, $format) } else { $dst.Save($out, $jpeg, $quality) }
	$dst.Dispose()
}

$failed = @()
foreach ($s in $shots) {
	if ($Only.Count -and $Only -notcontains $s.Name) { continue }
	$out = Join-Path $images "$($s.Name).$($s.Ext)"
	if ($s.Gif) {
		$dir = Join-Path $tmp $s.Name
		if (Test-Path $dir) { Move-Item $dir (Join-Path $keep "$($s.Name)-frames-alt") -Force }
		New-Item -ItemType Directory -Force $dir | Out-Null
		$from, $to, $step = $s.Gif
		$n = 0
		for ($f = $from; $f -le $to; $f += $step) {
			$bmp = Invoke-Shot ($s.Args + @("-shot-at", "$f")) (Join-Path $tmp "$($s.Name)-frame.bmp")
			if (-not $bmp) { break }
			Save-Scaled $bmp (Join-Path $dir ("{0:D5}.png" -f $n++)) $GifWidth ([System.Drawing.Imaging.ImageFormat]::Png)
			Move-Item $bmp (Join-Path $keep ("$($s.Name)-{0:D6}.bmp" -f $f)) -Force
		}
		$ms = [int](1000 * $step / 60)
		uv run --no-project --with "pillow==11.*" python -c "import glob,sys;from PIL import Image;fs=sorted(glob.glob(sys.argv[1]+'/*.png'));ims=[Image.open(f).convert('RGB') for f in fs];ims[0].save(sys.argv[2],save_all=True,append_images=ims[1:],duration=int(sys.argv[3]),loop=0,optimize=True)" $dir $out $ms
		if ($LASTEXITCODE -ne 0 -or $n -eq 0) { $failed += $s.Name; continue }
		Move-Item $dir (Join-Path $keep "$($s.Name)-frames") -Force
	} else {
		$bmp = Join-Path $tmp "$($s.Name).bmp"
		if ($s.Pick) {
			# Der Autopilot schreibt je "shot" der Route <ziel>-<abschnitt>-<name>.bmp, nie <ziel> selbst.
			$picked = Join-Path $tmp "$($s.Name)-$($s.Pick).bmp"
			if (Test-Path $picked) { Move-Item $picked (Join-Path $keep ("alt-" + (Split-Path -Leaf $picked))) -Force }
			$null = Invoke-Shot $s.Args $bmp
			$bmp = if (Test-Path $picked) { $picked } else { $null }
		} else { $bmp = Invoke-Shot $s.Args $bmp }
		if (-not $bmp) { $failed += $s.Name; continue }
		Save-Scaled $bmp $out $Width $null
		Move-Item $bmp (Join-Path $keep "$($s.Name).bmp") -Force
	}
	if ($Copy) {
		New-Item -ItemType Directory -Force $Copy | Out-Null
		Copy-Item $out (Join-Path $Copy "$stamp-$($s.Name).$($s.Ext)")
	}
	Write-Host "$($s.Name): $out"
}
[System.IO.File]::WriteAllText($readmePath, (Set-Gallery $readme), [System.Text.UTF8Encoding]::new($false))
Write-Host "Galerie im README aktualisiert ($($shots.Count) Bilder)"
if ($failed.Count) { throw "ohne Bild: $($failed -join ', ')" }
