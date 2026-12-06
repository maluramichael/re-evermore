#pragma once
// Gemeinsame Helfer der Ton-Tests: Nachbau des Treibers (audio::Driver) gegen den echten Treiber in der Referenz-APU
// (audio_oracle), Laden der Europa-ROM und der lokalen Mesen2-Abzüge.
#include <cstdint>
#include <string>
#include <vector>

#include "audio_oracle.h"

namespace evermore::test {

// Ordner der APU-Abzüge: <rom-ordner>/../apu/ (nicht im Repo).
std::string apu_dir(const std::string& rom_dir);
bool have_file(const std::string& path);
std::string hex(unsigned value, int width);
std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir);

struct CompareOptions {
    std::vector<std::int16_t>* reference = nullptr;  // bekommt die Ausgabe des Originals
    std::vector<std::uint32_t>* coverage = nullptr;  // zählt die Befehlsadressen des Originals (64 Ki Einträge)
    const std::uint8_t* aram = nullptr;              // Ton-RAM nur des Nachbaus statt des Abzugs (64 KiB)
};

// Nachbau gegen Original, beide ab dem Abzug start (Einsprung in den Treiber) mit denselben Kommandos der SNES-CPU:
// gleiche Ablaufpunkte zum gleichen Takt, gleiche DSP-Schreibzugriffe (Takt, Register, Wert) und bit-gleiche
// 32-kHz-Ausgabe über n Samples. Meldet jede Prüfung mit label; true, wenn alles gleich ist.
bool compare_driver(const std::string& label, const ApuDump& start, const std::vector<PortWrite>& writes, std::size_t n,
                    const CompareOptions& options = {});

}  // namespace evermore::test
