#pragma once
// Textanzeige einer Szene mit Skripten, Zustand mit Bedeutung: das Textfenster der Skripte und ob es offen ist. Wie
// daraus Tilemap, Kacheln und Farben auf BG3 werden, steht in der SNES-Ausgabe (scene/text_screen_snes). Der Vorspann
// führt beides und reicht es in der Übergabe an die Kartenszene weiter (game/scene.h, SceneCarry).
#include "text/window.h"

namespace evermore {

struct TextScreen {
    TextWindow window;  // Fenster 0 ($034D): Schreibposition, Abstände, Flags, Größe, gesetzte Glyphen
    bool open = false;  // zwischen MSGBOX ($47) und CLEAR_TEXT ($55)
};

}  // namespace evermore
