#pragma once

// Where a sound comes from is heard: the game has known since 2004 how to give every sound its place, and since Windows Vista there has been nothing left that takes
// it. DSOAL, a dsound.dll over OpenAL Soft, does: it is loaded from ancaria\suono in place of Windows' for the game's sound library alone, only if [Sound] Space
// asks for it, and only if it works; Windows' own is there otherwise, as ever.
#include "sound/echo.h"

namespace Space
{
    void install();                         // before the game opens its sound
    void onFrame();
    void place(const Echo::Place& place);   // the echo of the sounds it places
    bool there();                           // its files are
}
