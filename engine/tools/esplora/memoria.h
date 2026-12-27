#pragma once
#include "finestre.h"
#include "ui/panels/facts.h"

#include <cstdint>
#include <string>
#include <vector>

// The game's memory as src/bild/ui/panels/facts_game.cpp reads it, and the functions of the game's that it calls, without the game (regia.h): a hero, his
// things, the containers, the tables of types and arts, the texts, all at the places docs/RE_NOTES.md gives them.
namespace Memoria
{
    // Out of the hero of finestre.h; the addresses are set.
    void build(Panels::Source& source, const Panels::Hero& hero, const std::vector<Finestre::Lying>& lying);

    // What has changed of him since. By the thread that draws.
    void write(const Panels::Hero& hero);
    // Another thing in a place on him, 0: none. What he wears has no models of its own.
    void wear(Panels::Place place, uint32_t id);
    // He gets off his horse, which is in none of his places then: the two of them know of each other, or (linked = false) nothing says which was his.
    void dismount(bool linked);
    // The game's window draws what he wears, with models it has for that.
    void drawWorn();
    // A label of the game's draws what is in the sockets of its thing; how often that came through.
    void drawInLabel();
    int inLabels();
    // The game hasn't shown the backpack yet: a thing in it has no models of its own. Those of its type can be got: how often that was, and how many didn't go back.
    void undraw(uint32_t id, bool on);
    int modelsGot();
    int modelsOut();
    // A thing goes to another cell of its container, or (column < 0) out of it.
    void move(int container, uint32_t id, int column, int row);
    void destroy(uint32_t id);
    // Its label and its values are others from now on.
    void change(uint32_t id, const std::wstring& label);

    // The label the game gives a disc of its page of the arts. What isn't learned is written in grey from its name on, in a color of the line's. `named`: the level it
    // says it is of, if that isn't the one its numbers are of.
    std::wstring artLabel(int art, int level, int named = 0);
    // One of its containers, as the page of a window has it.
    void* container(int number);
    // The place before the smith is container 25, and 26 is as large.
    constexpr int kBench = 25;
    // The arts of his three buttons as things, while they lie in his rings: their numbers, and their types with whatever lies before him.
    constexpr uint32_t kForged = 910;
    constexpr uint32_t kForgedTypes[3] = {8000, 8020, 8030};
    // His horse and one that is for sale, by their objects.
    constexpr uint32_t kOwnHorse = 900, kOtherHorse = 901;
    // What the game says of one of his three buttons, the same with a weapon, with armour and with nothing before him.
    std::wstring workLabel(int button);

    // For a while: there is no hero; the texts can't be read.
    void hide(bool on);
    void breakTexts(bool on);

    // Strings that were handed out and didn't come back, or came back with another size.
    int lent();
    int wrongSizes();
    // How many figures the game's renderer has drawn, and how often it was called with a thing it doesn't know.
    int figures();
    // Every read there is (Panels::Live) gives what the game's memory has: how many of them don't. It says which.
    int compare(const Panels::Hero& hero);
    // Of these the numbers of all his arts at twenty levels, whether the game's label of one was seen already or not.
    int compareArts();
}
