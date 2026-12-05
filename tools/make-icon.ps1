# Zeichnet das Icon eines re-Projekts: eigene Zeichnung, keine Assets aus dem Spiel. Kachel mit Verlauf in den
# Farben des Spiels, Rand und Buchstabe in der Akzentfarbe, dazu das rote "re"-Abzeichen, das alle re-Projekte gleich
# tragen. So sieht man an Exe, Fenster, Taskleiste und Verknüpfung, dass die eigene Engine läuft und nicht das
# Original. 16 und 24 px zeigen nur "re".
# Vorlage: re-playbook/templates/tools/make-icon.ps1 (Ursprung re-silver, Fassung aus re-sacredgold mit Parametern).
#   pwsh -File tools/make-icon.ps1 -Out app/<spiel>.ico -Letter S [-Font Georgia] [-Top 3a2818] [-Bottom 120a08]
#        [-Accent e2b24c] [-Preview vorschau.png] [-Png docs/images/icon.png]
# Im Projekt die Vorgaben der Parameter auf das Spiel setzen, damit ein Aufruf ohne Argumente das Icon des Repos
# ergibt. Wer ein eigenes Motiv will (re-nfsu: Neon-"U" mit Tempostreifen), ändert nur den Zweig "Groß" in New-Frame;
# das Abzeichen (Farbe, Lage, Größe) bleibt gleich.
# Das Ergebnis liegt im Repo, damit der Build nicht von den Schriften des Rechners abhängt.
# ICO-Aufbau: alle Größen als 32-Bit-BMP mit AND-Maske. PNG-Stufen lehnt rc.exe aus SDK 7.1A ab (RC2176 "old DIB").
param([string]$Out = "app/evermore.ico", [string]$Letter = "E", [string]$Font = "Georgia", [string]$Top = "2c5a3f",
	[string]$Bottom = "0d1f15", [string]$Accent = "e0bb5a", [string]$Preview = "", [string]$Png = "")
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$repo = Split-Path -Parent $PSScriptRoot
if (-not $Out) { throw "-Out fehlt (z. B. app/<spiel>.ico)" }
function ConvertFrom-Hex([string]$h) { return [System.Drawing.Color]::FromArgb(255, [Convert]::ToInt32($h.Substring(0, 2), 16), [Convert]::ToInt32($h.Substring(2, 2), 16), [Convert]::ToInt32($h.Substring(4, 2), 16)) }

function New-RoundRect([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
	$p = [System.Drawing.Drawing2D.GraphicsPath]::new()
	$d = 2 * $r
	$p.AddArc($x, $y, $d, $d, 180, 90)
	$p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
	$p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
	$p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
	$p.CloseFigure()
	return $p
}

# Text als Pfad, auf das Zielrechteck skaliert (unabhängig von den Schriftmetriken).
function Add-FittedText($g, [string]$text, [string]$font, [System.Drawing.RectangleF]$box, $brush) {
	$p = [System.Drawing.Drawing2D.GraphicsPath]::new()
	$p.AddString($text, [System.Drawing.FontFamily]::new($font), [int][System.Drawing.FontStyle]::Bold, 100,
		[System.Drawing.PointF]::new(0, 0), [System.Drawing.StringFormat]::GenericTypographic)
	$b = $p.GetBounds()
	$k = [Math]::Min($box.Width / $b.Width, $box.Height / $b.Height)
	$m = [System.Drawing.Drawing2D.Matrix]::new()
	$m.Translate($box.X + ($box.Width - $b.Width * $k) / 2, $box.Y + ($box.Height - $b.Height * $k) / 2)
	$m.Scale($k, $k)
	$m.Translate(-$b.X, -$b.Y)
	$p.Transform($m)
	$g.FillPath($brush, $p)
}

function New-Frame([int]$s) {
	$bmp = [System.Drawing.Bitmap]::new($s, $s, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
	$g = [System.Drawing.Graphics]::FromImage($bmp)
	$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
	$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
	$g.Clear([System.Drawing.Color]::Transparent)
	$red = [System.Drawing.Color]::FromArgb(255, 196, 30, 36)
	$white = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::White)

	$gold = ConvertFrom-Hex $Accent
	# Kachel mit senkrechtem Verlauf und Rand in der Akzentfarbe
	$inset = [Math]::Max(0.5, $s / 32)
	$tile = New-RoundRect $inset $inset ($s - 2 * $inset) ($s - 2 * $inset) ($s * 0.18)
	# Verlauf senkrecht und etwas über die Kachel hinaus, sonst fängt er in der Ecke wieder hell an
	$grad = [System.Drawing.Drawing2D.LinearGradientBrush]::new([System.Drawing.PointF]::new(0, -1),
		[System.Drawing.PointF]::new(0, $s + 1), (ConvertFrom-Hex $Top), (ConvertFrom-Hex $Bottom))
	$g.FillPath($grad, $tile)
	$g.DrawPath([System.Drawing.Pen]::new($gold, [Math]::Max(1, $s / 24)), $tile)

	if ($s -le 24) {
		# Klein: nur "re" auf rotem Abzeichen über die ganze Kachel (rot auf Dunkel wäre bei 16 px zu schwach)
		$badge = New-RoundRect ($s * 0.12) ($s * 0.2) ($s * 0.76) ($s * 0.6) ($s * 0.14)
		$g.FillPath([System.Drawing.SolidBrush]::new($red), $badge)
		$pad = $s * 0.2
		$box = [System.Drawing.RectangleF]::new($pad, $s * 0.3, $s - 2 * $pad, $s * 0.4)
		Add-FittedText $g "re" "Arial" $box $white
	} else {
		# Groß: Buchstabe oben links, rotes Abzeichen "re" unten rechts
		$box = [System.Drawing.RectangleF]::new($s * 0.13, $s * 0.1, $s * 0.56, $s * 0.62)
		Add-FittedText $g $Letter $Font $box ([System.Drawing.SolidBrush]::new($gold))
		$bw = $s * 0.58; $bh = $s * 0.38
		$badge = New-RoundRect ($s - $bw - $s * 0.06) ($s - $bh - $s * 0.06) $bw $bh ($bh * 0.28)
		$g.FillPath([System.Drawing.SolidBrush]::new($red), $badge)
		$g.DrawPath([System.Drawing.Pen]::new([System.Drawing.Color]::White, [Math]::Max(1, $s / 32)), $badge)
		$b = $badge.GetBounds()
		$tb = [System.Drawing.RectangleF]::new($b.X + $bw * 0.16, $b.Y + $bh * 0.2, $bw * 0.68, $bh * 0.56)
		Add-FittedText $g "re" "Arial" $tb $white
	}
	$g.Dispose()
	return $bmp
}

# 32-Bit-BMP-Eintrag: BITMAPINFOHEADER mit doppelter Höhe, BGRA von unten nach oben, dann 1-Bit-AND-Maske.
function Get-BmpEntry($bmp) {
	$s = $bmp.Width
	$rect = [System.Drawing.Rectangle]::new(0, 0, $s, $s)
	$data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, $bmp.PixelFormat)
	$px = [byte[]]::new($s * $s * 4)
	[System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $px, 0, $px.Length)
	$bmp.UnlockBits($data)
	$maskRow = [int][Math]::Floor(($s + 31) / 32) * 4
	$ms = [System.IO.MemoryStream]::new()
	$w = [System.IO.BinaryWriter]::new($ms)
	$w.Write([int]40); $w.Write([int]$s); $w.Write([int](2 * $s)); $w.Write([int16]1); $w.Write([int16]32)
	$w.Write([int]0); $w.Write([int]($s * $s * 4 + $maskRow * $s)); $w.Write([int]0); $w.Write([int]0)
	$w.Write([int]0); $w.Write([int]0)
	for ($y = $s - 1; $y -ge 0; $y--) { $w.Write($px, $y * $s * 4, $s * 4) }
	for ($y = $s - 1; $y -ge 0; $y--) {
		$row = [byte[]]::new($maskRow)
		for ($x = 0; $x -lt $s; $x++) {
			if ($px[($y * $s + $x) * 4 + 3] -lt 128) { $row[$x -shr 3] = $row[$x -shr 3] -bor (0x80 -shr ($x -band 7)) }
		}
		$w.Write($row)
	}
	$w.Flush()
	return , $ms.ToArray()  # Komma: sonst rollt PowerShell das byte[] beim Zurückgeben aus
}

$sizes = 16, 24, 32, 48, 256
$frames = @{}
$entries = [System.Collections.Generic.List[byte[]]]::new()
foreach ($s in $sizes) {
	$frames[$s] = New-Frame $s
	$entries.Add((Get-BmpEntry $frames[$s]))
}

$ms = [System.IO.MemoryStream]::new()
$w = [System.IO.BinaryWriter]::new($ms)
$w.Write([int16]0); $w.Write([int16]1); $w.Write([int16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
	$s = $sizes[$i]
	$dim = if ($s -ge 256) { 0 } else { $s }
	$w.Write([byte]$dim); $w.Write([byte]$dim); $w.Write([byte]0); $w.Write([byte]0)
	$w.Write([int16]1); $w.Write([int16]32); $w.Write([int]$entries[$i].Length); $w.Write([int]$offset)
	$offset += $entries[$i].Length
}
foreach ($e in $entries) { $w.Write($e) }
$w.Flush()
[System.IO.File]::WriteAllBytes($Out, $ms.ToArray())
Write-Host "geschrieben: $Out ($($ms.Length) Bytes, $($sizes -join ', ') px)"

# PNG in 256 px (README, Doku)
if ($Png) {
	$frames[256].Save($Png, [System.Drawing.Imaging.ImageFormat]::Png)
	Write-Host "PNG: $Png"
}

# Vorschau: alle Größen nebeneinander, kleine 8-fach ohne Glättung vergrößert, auf grauem Grund
if ($Preview) {
	$cell = 256
	$pv = [System.Drawing.Bitmap]::new($cell * ($sizes.Count + 1), $cell * 2)
	$g = [System.Drawing.Graphics]::FromImage($pv)
	$g.Clear([System.Drawing.Color]::FromArgb(255, 200, 200, 200))
	$g.FillRectangle([System.Drawing.Brushes]::Black, 0, $cell, $pv.Width, $cell)
	$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
	$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
	$x = 0
	foreach ($s in $sizes) {
		$z = [Math]::Min(8, [Math]::Floor($cell / $s))
		foreach ($row in 0, 1) { $g.DrawImage($frames[$s], $x + 8, $row * $cell + 8, $s * $z, $s * $z) }
		$x += $cell
	}
	foreach ($row in 0, 1) {
		$left = @{ 16 = 8; 32 = 32; 48 = 72 }
		foreach ($s in 16, 32, 48) { $g.DrawImage($frames[$s], $x + $left[$s], $row * $cell + 8, $s, $s) }
	}
	$g.Dispose()
	$pv.Save($Preview, [System.Drawing.Imaging.ImageFormat]::Png)
	Write-Host "Vorschau: $Preview"
}
