# re-evermore

Eigene Engine für Secret of Evermore (Squaresoft, SNES, 1995) in C++. Der Spieler gibt seine eigene ROM an, die Engine extrahiert beim ersten Start einmalig alle Daten (Karten, Grafik, Sprites, Text, Skripte, Ton) und arbeitet danach nur noch mit diesen Daten. Kein Emulator, kein ROM-Code zur Laufzeit.

- Basisbranch `master`, gerade History ohne Merge-Commits. Keine Spieldaten und keine ROM im Repo.
- Grundlage: github.com/maluramichael/secret-of-evermore-re (Python): Formate, Kompression, Karten, Sprites, Text, Skript-VM, RAM-Karte, Labels und die ROM-Extraktion (`python -m soe`). Primäres Ziel ist die Europa/PAL-ROM, SHA1 `ae17166919fdfdf26cc5771f83cfd19eaf71806c`.
- Plattform: Windows XP SP3 und neuer, Win32 mit Toolset v141_xp, C++14 (#3944; optional, string_view und filesystem als `re::optional`, `re::string_view`, `re::fs` aus anvil). Bauen nur mit `tools/build.ps1`; `tools/xp_check.py` prüft das Setup auf XP-Importe. Details in `docs/plan.md`.
- macOS (arm64, nativ, SDL2 über `anvil::sdl`, ohne Wine): `sh tools/build-mac.sh [-t [filter]]`, Spieldaten außerhalb des Repos, Aufbau und Eigenheiten in `docs/macos.md`. Plattformcode steht nur in `*_sdl`, `*_posix`, `*_coretext`, `*_imageio` und `platform/os.h`; der Windows-Pfad bleibt unverändert und muss nach Änderungen an gemeinsamem Code unter Windows gebaut werden.
- Gemeinsamer Code: anvil (`github.com/maluramichael/anvil`), per FetchContent auf festem Tag in `CMakeLists.txt`, nie auf master und nie hier ändern; lokal mit `-DFETCHCONTENT_SOURCE_DIR_ANVIL=<pfad>`.
- Git-Hooks in `.githooks/`, je Klon einschalten: `git config core.hooksPath "<hauptbaum>/.githooks"` (absoluter Pfad).
- Lokales (Rechner, Pfade, Board, gemeinsames Handbuch) steht in `CLAUDE.local.md`, die nicht eingecheckt wird.

## Original: the Ghidra repository

The analysis of the original lives in its own private repository `re-evermore-ghidra`, cloned next to this one (where to clone it from is in the project's knowledge base, scope `re-evermore`). Europe ROM, 65816; run `uv run setup.py` there once per machine.

- Before guessing how the original behaves, look it up there: `uv run tools/ghidra.py find <0xaddress|name>`.
- Write what you find out back at once (`tools/ghidra.py name` / `comment`, structs in `types/`, mark guesses with `assumption:`), then add a summary with the address to `docs/` here.
- Never in this repository: Ghidra projects or archives (`*.gpr`, `*.rep`, `*.gar`), decompiled code, original game files.

## graphify

This project has a knowledge graph at graphify-out/ with god nodes, community structure, and cross-file relationships.

Rules:
- For codebase questions, first run `graphify query "<question>"` when graphify-out/graph.json exists. Use `graphify path "<A>" "<B>"` for relationships and `graphify explain "<concept>"` for focused concepts. These return a scoped subgraph, usually much smaller than GRAPH_REPORT.md or raw grep output.
- If graphify-out/wiki/index.md exists, use it for broad navigation instead of raw source browsing.
- Read graphify-out/GRAPH_REPORT.md only for broad architecture review or when query/path/explain do not surface enough context.
- After modifying code, run `graphify update .` to keep the graph current (AST-only, no API cost).
