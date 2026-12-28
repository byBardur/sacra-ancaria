#pragma once
#include <string>

// The graphics card gave the game up (Rhi::lost): its driver crashed, or a piece of work never came to an end. Nothing is drawn any more, so
// the game has to end: it still saves where it can (Rescue), and the player is told, instead of being left in front of a picture that stands
// still.
namespace CardLost
{
    // Call before the graphics card is used. If the run before this one ended so (its log says it), the card is used one step more carefully
    // from now on ([DDraw] Careful, 1 and 2); this run also notes what it does and makes its pipelines anew.
    // The same where the graphics driver itself fell in the first moments, as an old one may over something Direct3D 12 offers: carefully from
    // then on, and Direct3D 9 if it falls again.
    void startAfter(const std::wstring& gameDir);
    // Whether the run that has just ended, of a game started by this program (FourGb), fell so.
    bool driverFell(const std::wstring& gameDir);
}
