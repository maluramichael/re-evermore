# Rechnerangaben für die Werkzeuge (Testrechner mit Windows XP, Quelle der Spieldaten, Bilderordner).
# Werden aus .local/machine.json gelesen (gitignored, liegt nur auf dem eigenen Rechner), Werte fehlen sonst.
# Vorlage: tools/machine.example.json. Einbinden mit:  . (Join-Path $PSScriptRoot "machine.ps1")
function Get-MachineConfig([string]$Repo) {
	$file = Join-Path $Repo ".local/machine.json"
	if (-not (Test-Path $file)) {
		# Worktrees haben kein eigenes .local: die Datei des Hauptarbeitsbaums nehmen.
		$common = (& git -C $Repo rev-parse --path-format=absolute --git-common-dir 2>$null)
		if ($common) { $file = Join-Path (Split-Path -Parent $common) ".local/machine.json" }
	}
	if (-not (Test-Path $file)) { throw "Rechnerangaben fehlen: tools/machine.example.json nach .local/machine.json kopieren und ausfüllen" }
	return Get-Content $file -Raw | ConvertFrom-Json
}

function Get-MainWorktree([string]$Repo) {
	$common = (& git -C $Repo rev-parse --path-format=absolute --git-common-dir 2>$null)
	if ($common) { return Split-Path -Parent $common }
	return $Repo
}
