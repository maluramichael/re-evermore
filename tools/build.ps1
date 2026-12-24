# Baut evermore.exe, evermore_test.exe und re-evermore-setup.exe (Release, Win32, Toolset v141_xp) nach .local/bin und lässt den Test
# im Hintergrundmodus laufen. -Version setzt die Versionsnummer in Engine und Setup, sonst gilt die zuletzt gesetzte.
#   pwsh -File tools/build.ps1 [-NoTest] [-Roms <ordner>] [-Version 0.1.0] [-Filter <teil des testnamens>]
# -Filter lässt nur die passenden Testfälle laufen (Zwischenstand; test-results.json schreibt nur der ganze Lauf).
# Windows XP bis heute: Visual Studio 2022 mit Toolset v141_xp, Win32 (#3944, HANDBUCH.md Abschnitt 1). Höchstens 4 parallele Jobs, der Rechner läuft nebenher (HANDBUCH.md Abschnitt 1).
param([switch]$NoTest, [string]$Roms = "", [string]$Version = "", [string]$Filter = "")
$ErrorActionPreference = "Stop"
# Drosselung (der Rechner wird nebenher benutzt): Build und Test mit niedriger Priorität (Kindprozesse erben sie) und höchstens
# ein Build zur Zeit auf dem Rechner, auch über mehrere Worktrees und Agents. Die Sperre ist direkt nach dem Build
# wieder frei (bei Fehlern gibt Windows sie mit dem Prozessende frei); ein Abbruch hinterlässt sie verlassen, das wird abgefangen. Nie unbegrenzt warten (der
# Pre-Push-Hook ruft dieses Skript) und nie ohne die Sperre bauen: nach der Wartezeit Abbruch.
(Get-Process -Id $PID).PriorityClass = 'BelowNormal'
$buildLock = [System.Threading.Mutex]::new($false, 'Global\re-evermore-build')
$locked = $true
try { $locked = $buildLock.WaitOne(600000) } catch [System.Threading.AbandonedMutexException] { }
if (-not $locked) { throw "Build-Sperre Global\re-evermore-build nach 10 min noch belegt: ein anderer Build läuft. Nichts gebaut, später erneut starten." }
$repo = Split-Path -Parent $PSScriptRoot
# ROMs: eigene .local/roms, sonst die des Hauptarbeitsbaums (Worktrees haben keine Kopie).
if (-not $Roms) {
	$Roms = Join-Path $repo ".local/roms"
	if (-not (Test-Path $Roms) -and (Test-Path (Join-Path $PSScriptRoot "machine.ps1"))) {
		. (Join-Path $PSScriptRoot "machine.ps1")
		$Roms = Join-Path (Get-MainWorktree $repo) ".local/roms"
	}
}
$build = Join-Path $repo ".local/build-xp"
$bin = Join-Path $repo ".local/bin"

# Doppelte Typnamen zwischen Modulen verletzen die ODR still (tools/check-names.ps1).
& (Join-Path $PSScriptRoot "check-names.ps1")

if (-not (Test-Path (Join-Path $build "CMakeCache.txt"))) {
	cmake -S $repo -B $build -G "Visual Studio 17 2022" -A Win32 -T v141_xp
	if ($LASTEXITCODE -ne 0) { throw "CMake-Konfiguration fehlgeschlagen" }
}
if ($Version) {
	cmake -S $repo -B $build "-DEVERMORE_VERSION=$Version" | Out-Null
	if ($LASTEXITCODE -ne 0) { throw "CMake-Konfiguration fehlgeschlagen" }
}
# Höchstens zwei schwere Builds gleichzeitig auf dem Rechner, auch über Projekte hinweg (HANDBUCH.md Abschnitt 1).
# Two slots shared by all re repos, so keep the names. Mutexes, not a semaphore: a semaphore slot is lost for good
# when its holder is killed before finally runs, the mutex of a dead process passes on as "abandoned" (NFS-6203).
$slots = [System.Threading.WaitHandle[]]@([System.Threading.Mutex]::new($false, "re-build-slot-1"), [System.Threading.Mutex]::new($false, "re-build-slot-2"))
try { $slot = [System.Threading.WaitHandle]::WaitAny($slots, 1800000) }
catch [System.Threading.AbandonedMutexException] { $slot = $_.Exception.MutexIndex }   # ours now
if ($slot -eq [System.Threading.WaitHandle]::WaitTimeout) { $slots | ForEach-Object Dispose; throw "nach 30 min noch zwei andere Builds: später erneut" }
try { cmake --build $build --config Release -- /m:4 /nologo /v:minimal /p:XPDeprecationWarning=false; $built = $LASTEXITCODE }
finally { $slots[$slot].ReleaseMutex(); $slots | ForEach-Object Dispose }
if ($built -ne 0) { throw "Build fehlgeschlagen" }

New-Item -ItemType Directory -Force $bin | Out-Null
foreach ($exe in "app/Release/evermore.exe", "launcher/Release/re-evermore-launcher.exe", "tests/Release/evermore_test.exe", "setup/Release/re-evermore-setup.exe") {
	# Läuft die Exe gerade (z. B. über eine Verknüpfung), ist sie gesperrt.
	try { Copy-Item (Join-Path $build $exe) $bin -Force }
	catch { throw "$(Split-Path -Leaf $exe) läuft gerade und ist gesperrt: schließen, dann neu bauen" }
}
# Frei vor den Tests: wer dieses Skript im selben Prozess ruft, läuft danach minutenlang weiter (HANDBUCH.md 26).
$buildLock.ReleaseMutex()
Write-Host "gebaut: $bin/evermore.exe, $bin/re-evermore-launcher.exe, $bin/evermore_test.exe, $bin/re-evermore-setup.exe"

if (-not $NoTest) {
	# Testläufe immer im Hintergrundmodus (engine/core/background.h): ohne Fokus, hinten, ohne Ton.
	$env:EVERMORE_BACKGROUND = "1"
	if ($Filter) { & (Join-Path $bin "evermore_test.exe") $Roms $Filter }
	else { & (Join-Path $bin "evermore_test.exe") $Roms }
	if ($LASTEXITCODE -ne 0) { throw "evermore_test fehlgeschlagen" }
}
