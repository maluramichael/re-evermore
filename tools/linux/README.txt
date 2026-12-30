re-evermore for Linux (x86_64)

A new engine for Secret of Evermore (1995). It brings no game files: you need your
own ROM of the Europe release (.sfc or .smc). The ROM is only read.

1. Unpack the archive to a folder you may write to, for example ~/Games. It makes
   the folder re-evermore. Settings, save games and logs are kept there, beside the
   programs.
2. Copy your ROM into that folder, or choose it later in the launcher.
3. Start ./re-evermore-launcher and press Play.

Without the launcher:  ./evermore  (takes the ROM in its folder) or
                       ./evermore -rom <file>

On a Steam Deck: unpack in Desktop mode and add re-evermore-launcher to Steam as a
"Non-Steam game". Do not turn on Proton for it. Not tried on a real Steam Deck yet.

Needed: a 64-bit system with glibc 2.28 or newer (Debian 10, Ubuntu 20.04,
Fedora 29, SteamOS 3 or later), X11 or Wayland, a graphics driver with OpenGL,
FreeType, fontconfig and libpng 1.6 (a desktop system has them). SDL2 is built
into the programs. The button that opens a file dialog uses zenity or kdialog;
without them type or paste the path.

An update: unpack the new archive over the old folder. Your settings and save
games stay.

Manual, source and bug reports: https://github.com/maluramichael/re-evermore
Licences: the LICENSE, NOTICE and SDL2-LICENSE files in this folder
