#pragma once
#include <cstdint>
#include <vector>

namespace Sacred
{
    struct cObject;
}

// A command of the game's own scripts, put together here and given to the interpreter that runs them (docs/RE_NOTES.md, "Scripts"): what
// the game does with it is what it does with the same line of a quest. Only on the game's thread, and with a world there.
namespace GameScript
{
    void install();         // finds the interpreter; in no Patch transaction, nothing is changed
    bool there();
    bool alone();           // no network game

    // The game's numbers for what is used here: its commands ...
    enum Command : uint16_t
    {
        CreateNpc = 1,
        CreateObject = 8,
        AddGold = 18,
        SetUpQuest = 21,
        Teleport = 46,
        CreateTrigger = 48,
        TriggerPatch = 50,
        If = 58,
        Else = 59,
        Nothing = 62,
        SetVar = 67,
        SetVarBit = 68,
        FillChest = 78,
    };
    // ... and what stands in them.
    enum Label : uint8_t
    {
        Name = 1,           // text
        Type = 2,           // number
        Direction = 3,      // half: degrees
        Position = 4,       // tile
        Enemy = 8,          // alone, as the next
        Number = 11,        // number
        Friend = 14,
        Attack = 18,
        Level = 31,         // number; without it that of the land, 1000: the hero's
        TriggerCloses = 39,
        TriggerType = 40,   // byte
        UseTrigger = 41,    // text
        PatchTile = 42,     // tile
        Farmer = 43,
        OnTake = 65,        // text: a function of the scripts
        Townsman = 66,
        Soldier = 70,
        IsVarBit = 73,      // number, text
        RandomWeapon = 84,  // number
        MatchHero = 87,     // number
    };

    class Line
    {
    public:
        explicit Line(uint16_t command);
        Line& alone(uint8_t label);
        Line& byte(uint8_t label, uint8_t value);
        Line& half(uint8_t label, uint16_t value);
        Line& number(uint8_t label, int32_t value);
        Line& tile(uint8_t label, int32_t column, int32_t row, int32_t layer = 0);
        Line& text(uint8_t label, const char* value);
        // `object`: what the line is about, as the chest whose lid was opened. False: the interpreter is not there, or refused it.
        bool run(Sacred::cObject* object = nullptr);

    private:
        std::vector<uint8_t> m_bytes;
    };

    // A line as it stands in the game's files, or the first of several: `at`, how far the game has read.
    bool run(const std::vector<uint8_t>& line, Sacred::cObject* object = nullptr, int32_t* at = nullptr);

    // One of 32 marks under a name of our own among the variables of the scripts, which the game keeps in the savegame: for what may happen but once in
    // a hero's life. Without the DLL nobody asks for it.
    bool marked(const char* name, int32_t bit);
    bool mark(const char* name, int32_t bit);
    // The same for a whole number: false, there is none of that name. A name has 31 letters at most.
    bool value(const char* name, int32_t& out);
    bool keep(const char* name, int32_t value);
}
