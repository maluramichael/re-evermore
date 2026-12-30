#pragma once
// Window, input and time types: windows.h on Windows, anvil's stand-ins with the same names elsewhere.
#include "re/os.h"
#ifdef _WIN32
// re/os.h undefines near and far, but headers of SDK 7.1A included later (commdlg.h) still use FAR.
#define near
#define far
#endif
