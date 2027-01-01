#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The quests at the left of the screen ([UI] Quests): what is open in the log book, the story's first, then the others, with an arrow to where each leads and
// how far it is. A click on one of the others has the game follow it, as a click in the book does; one on the heading folds all of it to a disc with a book
// and the number of them, and another opens it again. It is gone while something else stands at the left.
namespace Panels::Quests
{
    enum class Group : uint8_t { Story, Side, Event, count };

    struct Row
    {
        int id = -1;                        // its place in the log book
        Group group = Group::Side;
        std::wstring title, goal;           // as the game writes them
        int away = -1;                      // tiles, which are as wide as a metre; -1: it leads nowhere in particular
        int heading = 0;                    // where to on the screen: 0 to the right, then clockwise, kHeadings all round
        bool followed = false;              // the game's own arrow points to it
        bool fresh = false, done = false;   // for a few seconds
        bool failed = false;                // done, but not as it was meant to be
        bool operator==(const Row&) const = default;
    };
    constexpr int kHeadings = 32;
    constexpr int kNothing = -1, kHead = -2;

    struct Shown
    {
        std::vector<Row> rows;              // the groups one after the other
        bool folded = false, news = false;  // `news`: folded, and something changed since
        int over = kNothing;                // the id of the row under the mouse, or kHead
        float scale = 1.0f, high = 1440.0f; // pixels to a line of the 1440, and how many such lines there are
        float x = 0.0f, y = 0.0f;           // where the lines begin, in pixels
        bool moved = false;                 // it stands elsewhere than at the left end of the screen (arrange.h)
        bool operator==(const Shown&) const = default;
    };
    // DDrawRhi::Context lock held. For tools\esplora, too.
    void draw(const Shown& what, nvrhi::ITexture* target);
    // Rounded as it is written.
    int rounded(float away);

    // The game's, on the thread that draws, once the small map is there.
    void frame();
    // Something else stands at the left, or over all of it.
    bool taken();
    // Either thread; in the screen's pixels.
    bool covers(int x, int y);
    // The window's: a click that went down there. It is ours, whatever the button.
    void click(int x, int y, bool left);
}
