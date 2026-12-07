# re-evermore

Eigene Engine für Secret of Evermore (Squaresoft, SNES, 1995) in C++, nach dem Playbook für Spiele-Nachbauten (`../re-playbook/HANDBUCH.md`). Idee (05.12.2026): Der Spieler gibt seine eigene ROM an, die Engine extrahiert beim ersten Start einmalig alle Daten (Karten, Grafik, Sprites, Text, Skripte, Ton) und arbeitet danach nur noch mit diesen Daten. Kein Emulator, kein ROM-Code zur Laufzeit.

- Repo: `git@github.com:maluramichael/re-evermore.git`, Basisbranch `master`. Öffentlich auf GitHub erst nach der Entscheidung, dann mit normaler History (Playbook Abschnitt 15). Keine Spieldaten und keine ROM im Repo.
- Projektboard.
- Grundlage: `../secret-of-evermore-re` (github.com/maluramichael/secret-of-evermore-re, Python): Formate, Kompression, Karten, Sprites, Text, Skript-VM, RAM-Karte, Labels und die ROM-Extraktion (`python -m soe`). Primäres Ziel ist die Europa/PAL-ROM, SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`.
- Arbeitsphase 1: Exploration (was gibt es schon an Projekten, Werkzeugen, Dokumentation, Remakes, Decomps; was fehlt; Plan mit Meilensteinen). Noch kein Engine-Code ohne Plan.

## Playbook (gemeinsames Handbuch aller re-Projekte, Vorgabe vom 06.12.2026)

Gemeinsames Handbuch und Vorlagen für alle re-Projekte: `../re-playbook` (`HANDBUCH.md`, `templates/`). Es ist die Quelle der Wahrheit für Renderer, Auflösung und Skalierung, Fenster und Alt+Enter, Maus, Launcher, Installer, CI, Icons, Hintergrundmodus, Tests, Orakel und Filme. Vor Arbeit an so einem Thema den Abschnitt lesen: `pwsh -File ../re-playbook/tools/handbuch.ps1 <Nummer oder Stichwort>` (ohne Argument die Abschnittsliste). Etwas Grundsätzliches, das besser gelöst ist als im Handbuch, als Datei nach `../re-playbook/.inbox/` legen (`<JJJJMMTT-HHMM>-<projekt>-<thema>.md`: was, wo gebaut mit Commit, warum, offen). Die Session `private-re-playbook` ordnet es ein und meldet Widersprüche.

## graphify

This project has a knowledge graph at graphify-out/ with god nodes, community structure, and cross-file relationships.

Rules:
- For codebase questions, first run `graphify query "<question>"` when graphify-out/graph.json exists. Use `graphify path "<A>" "<B>"` for relationships and `graphify explain "<concept>"` for focused concepts. These return a scoped subgraph, usually much smaller than GRAPH_REPORT.md or raw grep output.
- If graphify-out/wiki/index.md exists, use it for broad navigation instead of raw source browsing.
- Read graphify-out/GRAPH_REPORT.md only for broad architecture review or when query/path/explain do not surface enough context.
- After modifying code, run `graphify update .` to keep the graph current (AST-only, no API cost).
