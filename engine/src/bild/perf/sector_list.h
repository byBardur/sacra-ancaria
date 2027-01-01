#pragma once

// The game keeps up to 96 sectors of the map in memory and lists them by their numbers (ENG 00634340). A sector that goes in another way, as all of them do
// when a savegame is loaded, stays in the list and gets into it again when it is read again: those around the hero, which are not to go, once more with each
// savegame. After the third the large map, which asks for the sectors of all the towns, 72 of them, throws them out and reads them again at every frame
// (36 ms); after ten so does whatever asks for a sector. Before one is read, what the list has twice and what is not in memory goes.
namespace SectorList
{
    void install();
}
