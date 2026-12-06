# Formatiert den eigenen C++-Code mit clang-format aus Visual Studio nach .clang-format (docs/conventions.md).
#   pwsh -File tools/format.ps1 [-Check] [dateien...]
# Ohne Dateien: alle .cpp/.h außer third_party, auch neue, noch nicht hinzugefügte (ignorierte nicht). -Check ändert
# nichts und endet mit 1, wenn eine Datei anders formatiert wäre.
param([switch]$Check, [Parameter(ValueFromRemainingArguments)][string[]]$Files)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$cf = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\2022\*\VC\Tools\Llvm\x64\bin\clang-format.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $cf) { throw "clang-format aus Visual Studio 2022 (Komponente C++ Clang Tools) nicht gefunden" }
Push-Location $repo
try {
	if (-not $Files) { $Files = git ls-files --cached --others --exclude-standard "*.cpp" "*.h" | Where-Object { $_ -notlike "third_party/*" } }
	$bad = @()
	foreach ($f in $Files) {
		if ($Check) {
			& $cf.FullName --dry-run --Werror $f 2>$null
			if ($LASTEXITCODE -ne 0) { $bad += $f }
		} else {
			& $cf.FullName -i $f
		}
	}
	if ($Check -and $bad) { "nicht formatiert:"; $bad; exit 1 }
	if ($Check) { "Formatierung passt ($($Files.Count) Dateien)" }
} finally { Pop-Location }
