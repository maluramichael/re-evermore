#pragma once
// Wahl eines Monitormodus für ein exklusives Vollbild mit Moduswechsel (HANDBUCH.md Abschnitt 7). Die Engine wechselt
// heute keinen Modus (Vollbild über DXGI in der aktuellen Auflösung), daher liegt die Funktion in der Testhilfe-
// Bibliothek evermore_testsupport und nicht in der Engine; sie wandert zurück, sobald der Moduswechsel kommt.
#include <vector>

namespace evermore {

struct ScreenMode {
    int w = 0, h = 0, refresh = 0;
};

// Der vorhandene Modus, der w x h am nächsten kommt (kleinste Abweichung der Fläche), bei Gleichstand die höchste
// Bildwiederholrate. -1, wenn die Liste leer ist.
int choose_screen_mode(const std::vector<ScreenMode>& modes, int w, int h);

}  // namespace evermore
