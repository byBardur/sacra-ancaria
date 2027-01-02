#pragma once

#include <string>

// [Game] in SacredBild.ini (read by config.cpp): fixes of the game's own behaviour.
namespace Config
{
    struct Game
    {
        // The game's area collector (combat arts like Multi-Hit, area attacks, creature searches) looks into the sectors around a
        // spot only when the spot is within 80 units of them, so an area with a larger radius misses creatures next door. On: the
        // eight neighbour sectors are always searched (every creature is still tested against the radius).
        bool areaSectors = true;
        // The language of the text and the speech, one of the game's codes ("IT") or PT, whatever settings.cfg says; empty: that one.
        std::string language;
        // Every so many minutes of play the game is saved by itself, when it is quiet (game/autosave.h). 0: never; -1: ten in Sacra Ancaria, never in Vanilla.
        int autoSave = -1;
        // The arts recharge sooner with their levels, what hurts grows less in strength, and only what strengthens the hero goes into a combo (game/arts.h).
        // For GameFiles::adds.
        int arts = -1;
        // What a common foe does to the hero rises evenly with its level, and five beasts out of all measure strike half as hard (game/balance.h). For GameFiles::adds.
        int balance = -1;
        // Bronze, silver and gold are harder, and give more, where there is what Ancaria adds; from the next savegame on that is loaded (game/balance.h).
        bool hard = false;
        // The chest in the towns has a second side, which all heroes of the player share (game/shared_chest.h). For GameFiles::adds.
        int chest = -1;
    };
    inline Game game;
}
