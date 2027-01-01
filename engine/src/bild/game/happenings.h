#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What goes on in the world and is no quest of the game's: a merchant who came, a town that is attacked. Who has something going on says so here, and the
// panel of the quests shows it below them, with the way there (ui/panels/quests.h). On the game's thread.
namespace Happenings
{
    enum class Which : uint8_t { Caravan, Invasion, Arena, count };

    struct Happening
    {
        enum class End : uint8_t { Not, Good, Bad };
        std::wstring title, says;           // `says`: in a few words, where or what is to be done
        bool placed = false;
        double column = 0.0, row = 0.0;     // tiles of the world
        End end = End::Not;                 // it is over: shown as such for a few seconds, then it is gone
        uint32_t endedAt = 0;               // milliseconds
    };
    using All = std::array<std::optional<Happening>, static_cast<size_t>(Which::count)>;

    void set(Which which, Happening what);
    void end(Which which, bool good);
    void clear(Which which);
    const All& all();

    // News at the top of the picture, below the bar of the events (ui/panels/event_bar.h), and a line in smaller letters under it (UTF-8); without our panels in the
    // game's own large letters. It goes over the world: a dialogue, a question of the
    // game's, the map would lie on it, and it would be over before they are closed; so ask first whether it would be seen.
    bool heard();
    void announce(const std::wstring& line, const char* aside);
    std::wstring wide(const char* text);
    std::string narrow(const std::wstring& text);
    // What such lines are made of, in the language of the game: %1, %2 and so on by what is given; 25000 as 25.000.
    std::string filled(const char* text, const std::vector<std::string>& with);
    std::string large(uint32_t number);
    // From 0 to 1, the same for the same day: a load finds it as it was. `which`: for what.
    double chance(int day, uint32_t which);
}
