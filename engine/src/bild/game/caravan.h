#pragma once
#include <cstdint>
#include <string>

namespace Sacred
{
    struct cCreature;
}

// [Render] Caravan, in Sacra Ancaria and alone, not in a network game: every so many hours of the game a merchant with a wagon comes to one of the
// towns not far from the hero, a line at the top of the picture says where, and some hours later he is gone. He sells what the others don't have,
// rare things and arts, none of the unique ones, and takes a good deal more for them.
//
// To the game he is one of its merchants, made with its own functions and taken away again: his window, the trade, the gold are the game's. What is
// ours is when he comes and where, what lies on his table, what it costs, and that no savegame keeps him: after a load he is where the clock says.
namespace Caravan
{
    // The setting, or without one: in Sacra Ancaria, not in Vanilla, where the towns have more people (crowd.h).
    bool wanted();
    bool on();          // and the game has all he needs

    void install();     // the game's functions; in the caller's Patch transaction
    void frame();       // once a frame of the world, as soon as the game has drawn it, on its thread

    // His name, while the window of a merchant shows his wares; null: another's.
    const std::wstring* trades();

    // The town he is in, by the number of its name; 0: none.
    uint32_t town();

    // The name of the town that is nearest to a tile, in the game's language; empty: none is.
    std::wstring townNear(int column, int row);

    // His wagon, for who draws it: where it stands (the world's pixels, crowd.h) and how much of it is to be seen. False: there is none.
    struct Wagon
    {
        double x = 0.0, y = 0.0;
        float shown = 0.0f;
        int kind = 0;
    };
    bool wagon(Wagon& out);

    // He himself, for who draws him: the body he has in the game is one of the usual merchants', and only the cursor finds that.
    struct Stranger
    {
        uint32_t id = 0;                    // in the game
        const void* object = nullptr;       // there; null: for the explorer
        double x = 0.0, y = 0.0;            // the world's pixels
        float shown = 0.0f;
        bool hero = false;                  // where the hero stands is known
        double heroX = 0.0, heroY = 0.0;
    };
    bool stranger(Stranger& out);

    // A piece as he sells them, for that hero's kind and level: rare (`quality`), never unique nor of a set. 0: the game found none.
    uint32_t rare(const Sacred::cCreature* hero, uint32_t& quality);
    // One of the best there are for him: a unique thing or a piece of a set, of his own level or as near below it as such things come. 0: the game has none for
    // him. `quality` and `level`: what the game is to make it with.
    uint32_t finest(const Sacred::cCreature* hero, uint32_t& quality, uint32_t& level);

    // For the explorer: the wagon is there from now on, and he before it, nothing else of him.
    void only(double column, double row, int kind);
}
