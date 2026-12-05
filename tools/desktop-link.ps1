# Legt auf dem Desktop eine Verknüpfung "re-<spiel> (dev)" an, die den neuesten lokalen Build aus .local/bin startet.
#   pwsh -File tools/desktop-link.ps1 [-Name "re-<spiel> (dev)"]
# Vorlage: re-playbook/templates/tools/desktop-link.ps1 (aus re-sacredgold). Im Projekt nur den Block "Projekt" anpassen.
# tools/build.ps1 überschreibt .local/bin bei jedem Build, die Verknüpfung startet also immer den neuesten Stand
# des Hauptarbeitsbaums (Worktrees bauen in ihr eigenes .local/bin). Ziel ist der Launcher, wenn es einen gibt,
# sonst die Engine; beide bekommen die ROM aus .local/roms per -rom (re-evermore). Läuft Launcher oder Engine
# während eines Builds, schlägt das Kopieren fehl: vorher schließen.
param([string]$Name = "")
$ErrorActionPreference = "Stop"

# Projekt
$Project = "re-evermore"              # Repo-Name, erscheint als Name der Verknüpfung
$Targets = "re-evermore-launcher.exe", "evermore.exe"   # erste vorhandene Exe in .local/bin gewinnt

if (-not $Name) { $Name = "$Project (dev)" }
$repo = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $repo ".local/bin"
$game = Join-Path $repo ".local/roms/Secret of Evermore (Europe).sfc"  # re-evermore: ROM statt Spielordner
$target = $Targets | ForEach-Object { Join-Path $bin $_ } | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $target) { throw "keine Exe in $bin ($($Targets -join ', ')): erst pwsh -File tools/build.ps1" }
if (-not (Test-Path $game)) { throw "ROM fehlt: $game" }
$link = Join-Path ([Environment]::GetFolderPath("Desktop")) "$Name.lnk"
$shell = New-Object -ComObject WScript.Shell
$sc = $shell.CreateShortcut($link)
$sc.TargetPath = (Resolve-Path $target).Path
$sc.Arguments = "-rom `"$((Resolve-Path $game).Path)`""
$sc.WorkingDirectory = (Resolve-Path $bin).Path
$sc.IconLocation = "$((Resolve-Path $target).Path),0"
$sc.Description = "${Project}: newest local build"
$sc.Save()
Write-Host "Verknüpfung: $link -> $target"
