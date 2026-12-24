# Code-Regeln

Vorgabe vom 06.12.2026: Der Code soll so sauber wie möglich sein und den üblichen Regeln folgen. Diese Regeln gelten für jeden Commit, auch für Agents. Was ein Werkzeug prüft, steht dabei.

## Aufbau

- Abhängigkeiten nur von oben nach unten (docs/architecture.md, "Layers"). Keine Kreise, kein Rückgriff von `core`, `codec`, `world` auf Fenster, Grafik oder Szenen.
- Spiellogik, Skript-VM, Figuren und Menüs halten Zustand mit Bedeutung (Karte, Kamera, Figur an x/y mit Animationsbild, Fenster, Cursor). Nur die SNES-Ausgabe macht daraus `PpuState` (VRAM, OAM, CGRAM, Register). Spiellogik fasst nie VRAM, OAM oder Register an (docs/plan.md, "Weg zur eigenen Engine").
- Was nur der Byte-Gleichheit mit dem Original dient (Registerreste, Ringpuffer-Altlasten, Reihenfolge von Schreibzugriffen), steht in der SNES-Ausgabe und ist dort so kommentiert.
- Die Grafikschicht ist austauschbar: Fenster und Szenen kennen nur die Schnittstelle `Presenter`.
- Daten zur Laufzeit: Kein ROM-Code läuft. Bytecode (Ereignisskripte, Animationsskripte) und große Tabellen (Metasprites, Lieder) lesen VMs und Szenen über eine Datensicht (heute das geprüfte ROM-Abbild im Speicher, später die eigene Datendatei, M1b). Diese Sicht ist die einzige Stelle, die weiß, woher die Bytes kommen. Kleine Daten (Paletten, Fenstermuster, Schriften) holt die Extraktion vorab in eigene Strukturen.
- Eine Aufgabe je Datei und je Funktion. Richtwerte: Funktion bis 60 Zeilen, Datei bis 800 Zeilen. Wer darüber liegt, begründet es oder teilt.
- Kein doppelter Code: gemeinsame Helfer (Bytes lesen, ROM-Adressen umrechnen, BGR555) liegen einmal in `core` oder `codec`.

## C++

- C++14, builds as C++17 too: `re::optional`, `re::string_view`, `re::fs`, `re::clamp` (anvil), `evermore::from_chars` and `evermore::make_span` instead of the `std` ones, no structured bindings, no `if` with initialiser, no `if constexpr` (clang reports them as errors) (baut mit v143 und mit v141, dem Compiler von v141_xp), `/W4 /WX /permissive-`, keine Warnung abschalten außer in `third_party`.
- RAII für jede Ressource (Handles, COM über `Microsoft::WRL::ComPtr`), kein rohes `new`/`delete`, kein `malloc`.
- Sichten als `evermore::span` (`core/span.h`)/`std::string_view`, Texte mit `evermore::format` (`core/format.h`, Gleitkomma nur mit `{:.Nf}`), Besitz als Wert, `std::vector` oder `std::unique_ptr`.
- `const` überall, wo es geht; `enum class` statt loser Zahlen; `constexpr` für Tabellen und Konstanten.
- Keine globalen veränderlichen Variablen. Makros nur für Testregistrierung, Ressourcen-IDs (.rc) und Build-Schalter.
- Fehler: Ladefehler der ROM und kaputte Daten werfen an der Extraktionsgrenze (`std::runtime_error` mit Adresse im Text); im Spiel-Takt wird nicht geworfen.
- Namen: Typen `PascalCase`, Funktionen und Variablen `snake_case`, Member mit `_` am Ende, Konstanten `kName`.
- ROM-Adressen als benannte Konstanten mit der SNES-Adresse im Namen oder Kommentar (`$92:8000`), keine nackten Zahlen im Code.

## Form

- Formatierung: `.clang-format`, prüfen mit `pwsh -File tools/check.ps1 -Only format`, formatieren mit `-Fix` (alle Dateien). Immer clang-format aus Visual Studio 2022, nie aus dem PATH. Neue und geänderte Dateien vor dem Commit formatieren.
- Prüfsystem: `pwsh -File tools/check.ps1` (Format, clang-tidy über die gegen `origin/master` geänderten Dateien, Tests mit AddressSanitizer ohne Spieldaten) läuft auch im Pre-Push-Hook; `-Full` prüft mit Spieldaten. Gemeinsamer Code kommt aus anvil (FetchContent, fester Tag in `CMakeLists.txt`) und wird nie hier geändert.
- Kommentare deutsch mit echten Umlauten, keine Em-Dashes (U+2014). Sie sagen, warum etwas so ist und woher es kommt (Adresse, Abzug, Quelle), nicht, was die nächste Zeile tut.
- Doppelte Typnamen zwischen Modulen prüft `tools/check-names.ps1` (läuft in `build.ps1`).

## Tests

- Jede nicht triviale Logik hat einen Test. Gleichheit mit dem Original wird gegen Orakel-Abzüge geprüft; ohne Spieldaten gilt der Fall als übersprungen (`skip()`), nie als bestanden.
- Tests laufen unsichtbar im Hintergrundmodus und ohne Ton.

## Review

- Jeder Agent-Branch wird vor dem Merge gegen diese Regeln und auf Fehler geprüft (Review-Agent auf dem Diff). Funde werden vor dem Merge behoben oder als Ticket festgehalten.
