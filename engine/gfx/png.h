#pragma once
// PNG lesen und schreiben über WIC (Windows Imaging Component, Bordmittel ab Windows 7), ohne fremde Bibliothek.
// Für Bildtests gegen Mesen-Aufnahmen (shot.png) und Belegbilder.
#include <string>

#include "gfx/image.h"

namespace evermore {

// Liest ein PNG (oder anderes WIC-Format) als 32-Bit-Bild. false mit Grund in error.
bool load_png(const std::wstring& path, Image& out, std::string& error);

// Schreibt ein 24-Bit-PNG. false bei Fehler.
bool save_png(const Image& img, const std::wstring& path);

}  // namespace evermore
