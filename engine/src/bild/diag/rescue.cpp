#include "diag/rescue.h"
#include "game/saving.h"
#include "log.h"

#include <windows.h>

#include <cstdint>
#include <string>

namespace
{
    Rescue::State g_state = Rescue::State::None;
    std::string g_file;

    bool there()
    {
        WIN32_FILE_ATTRIBUTE_DATA data = {};
        return GetFileAttributesExA(g_file.c_str(), GetFileExInfoStandard, &data) && !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            (data.nFileSizeLow || data.nFileSizeHigh);
    }
}

bool Rescue::ask()
{
    if (const char* why = Saving::ask(Saving::kFirstFree, "Sacra Ancaria", false))      // no picture: there is no frame any more
    {
        LOG("Rescue: nothing is saved: {}", why);
        return false;
    }
    g_file = Saving::file(Saving::number());
    if (there())        // never over one that is there, whatever the game says
    {
        Saving::forget();
        LOG("Rescue: nothing is saved: number {} is taken", Saving::number());
        return false;
    }
    LOG("Rescue: the game saves to the free number {}", Saving::number());
    g_state = State::Writing;
    return true;
}

Rescue::State Rescue::state()
{
    if (g_state == State::Writing && !Saving::busy())
    {
        g_state = there() ? State::Written : State::Failed;
        LOG("Rescue: number {} {}", Saving::number(), g_state == State::Written ? "is written" : "was not written");
    }
    return g_state;
}

void Rescue::giveUp()
{
    if (g_state == State::Writing)
    {
        g_state = State::Failed;
        LOG("Rescue: the game did not come to the end of it{}", there() && DeleteFileA(g_file.c_str()) ? "; the half file is gone" : "");
    }
}
