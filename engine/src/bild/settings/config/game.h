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
        // A tap of Alt (L3) switches the names over everything on or off; holding it shows them as ever (controller/names_toggle.h). `namesOn`: how it was left.
        bool namesToggle = false;
        bool namesOn = false;
    };
    inline Game game;
}
