#pragma once
#include <array>
#include <cstdint>
#include <string>

// [UI] HeroesPage: the choice of the hero for a new game on one page at the screen's resolution, in the place of the game's eight statues: the hero on the
// left as he has always been, on the right who he is, how he fights, his four strengths (from the values the game gives him at level 1), his name and the
// difficulty, and all eight of them below. The heroes saved have the same page, each with what he wears and carries. The game draws them, into the room and
// the mist that behind() lays; those two are in ancaria\eroi.anc (made by menu\eroi), and without it the game's own window stays.
// Drawn on the presenting thread; what the player asks for is done by controller/heroes_screen.
namespace HeroesPage
{
    constexpr int kHeroes = 8;          // Seraphim, Gladiator, Battle Mage, Dark Elf, Wood Elf, Vampiress, Dwarf, Daemon

    struct Answer
    {
        enum What { None, Back, Start, Import, Pick, Erase } what = None;       // Back from the heroes saved: to the new ones
        int hero = 0;
        int place = -1;                 // Pick, Erase, and Start with one that was saved
        int difficulty = 0;             // 0 bronze, 1 silver
        std::wstring name;              // empty: the game's own for him
    };

    struct Given
    {
        std::string language;           // "IT", as the game names it
        uint32_t there = 0xFF;          // a bit per hero: he can be chosen
        int hero = 0;
        int difficulties = 2;
        bool import = false;            // there are heroes to bring in
    };

    // One that was saved, on one of the game's eight places.
    struct Saved
    {
        int hero = -1;                  // -1: nobody there
        int level = 0;
        bool can = true;                // he may go where this game is played
        std::wstring name;
    };
    constexpr int kPlaces = 8;
    using SavedOnes = std::array<Saved, kPlaces>;

    // The page can be shown: [UI] HeroesPage, Direct3D 12, the pictures.
    bool available();
    void open(const Given& given);
    // Who can be chosen from here on, as Given::there.
    void offer(uint32_t heroes);
    // The page is the one of the heroes saved, until offer() is called again; `chosen`: whom the game has chosen (-1 nobody), `difficulties`: how many he may play.
    void saved(const SavedOnes& ones, int chosen, int difficulties);
    // The game's thread, into the picture it is drawing, `high` pixels high: the room, the mist behind him and, if there is `someone`, what shadow he throws.
    // False: not yet, the page itself covers everything.
    bool behind(int wide, int high, bool someone);
    // How far the player has turned him, degrees.
    float round();
    // The small faces are theirs too, on the game's thread as well: before behind() covers it the game draws a head into the corner of its picture, and
    // it is taken from there. Which of those that are `wanted` (a bit for each of the eight, new or `saved`) have none yet.
    uint32_t faceless(bool saved, uint32_t wanted, int high);
    void forgetFaces();                 // of the heroes saved: they may be others now
    constexpr float kFaceSide = 208.0f; // of that corner, from (0, 0) of the game's 1024x768
    bool behindFace(int wide, int high);
    void takeFace(bool saved, int which, int wide, int high);
    // Where the game draws him, in its 1024x768: the middle of his feet, and how tall he may be.
    constexpr float kStandsX = 226.0f, kStandsY = 708.0f, kStandsHigh = 556.0f;
    // One frame, between ImGui::NewFrame and Render.
    Answer draw();
    // Who is chosen now.
    int hero();
}
