#pragma once
#include "ui/panels/facts.h"

#include <array>
#include <span>
#include <vector>

struct IDirect3DDevice7;

// What Ancaria's windows show, out of the running game. Its memory is read, never written (but for freeKey), and every read is guarded: what can't be read stays empty.
// All of this runs on the thread the game draws on, which is the one it plays on.
namespace Panels::Live
{
    // Finds the tables and functions it needs. False, and a line in the log: one is missing, and the game's windows stay as they are.
    bool install();

    // How a thing lies in one of the game's containers: 1 to 16 the backpack of the hero with this number, 17 the chest, 20 to 22 a merchant's stalls.
    struct Held
    {
        uint32_t id = 0;
        int column = 0, row = 0, wide = 1, high = 1;
        bool operator==(const Held&) const = default;
    };
    const std::vector<Held>& contents(int container);

    // The three stalls of the merchant's window: the game's control that has their tabs, and the container each of them shows.
    struct Stalls
    {
        const void* tabs = nullptr;
        std::array<int, 3> containers = {-1, -1, -1};
    };
    // Looked for below the window by what its pages show, wherever the game keeps it.
    Stalls stallsOf(const void* window);
    // The tabs of the combo master's window, kept as the backpack has its own; null: they aren't there.
    const void* tabsOfMaster(const void* window);
    // The runes that lie in the four places of his page where they are exchanged; all 0: it isn't that page.
    std::array<uint32_t, 4> runesIn(const void* page);
    // ... and the arts in the four rings of the page where a combo is made; 0: none, or it isn't that page.
    std::array<int, 4> artsIn(const void* page);
    // What lies in the four rings of the smith's window.
    struct Socket
    {
        uint32_t id = 0;                // the thing; 0: it is none, or not known
        int work = -1;                  // the art of the smith's that this button of his gives
        bool filled = false;            // there is something, known or not
    };
    std::array<Socket, 4> socketsIn(const void* window);
    // The place before the smith is as large as no other container, three cells by five. Those that are: there may be two of them, one over the other.
    std::vector<int> benches();
    // For the log ([Debug] UiTrace): what such a window is made of; its first object of a class; each time they change, the numbers in such an object and what lies
    // in the game's containers; a label (the game's vector of letters), once.
    void trace(const char* what, const void* window);
    const void* part(const void* window, const char* ofClass);
    void watch(const char* what, const void* object, size_t size);
    void watchContainers();
    // A horse the stable's window shows: whose number it has where, and where the hero has its. Once for each.
    void traceMount(uint32_t horse);
    void noteLabel(const char* of, const void* text);

    // Once a frame while a window of ours is open: looks at the hero, at what he wears, at these containers and at these things, wherever they are. The label of a
    // thing is asked for a few at a time; of the one the mouse is on, at once.
    void refresh(std::span<const int> containers, std::span<const uint32_t> things, uint32_t hovered);

    // The function key that picks an art of the hero's, F1 to F6, or 0; and what the game's page of the arts forgets to do: to take it away again. For the thread the game
    // handles its events on.
    int keyOf(int art);
    void freeKey(int art);

    // Of a type of Items.pak: it is a rune.
    bool isRune(uint32_t type);

    // A thing that is in none of those windows, what a mount of his wears: with its label, read at once if it isn't known yet. Null: there is no such thing.
    const Thing* labelled(uint32_t id);

    // What still lasts of the hero's arts, a shield, an aura: which, by its place on the page, and how many seconds are left of it. The first he cast comes first,
    // after them all the potions he drank.
    // `kind`: what he is. Read anew at every call, whether a window is open or not.
    struct Lasting
    {
        int art = 0;
        float left = 0.0f;
        int image = 0;          // no art but a potion: the game's picture of it
        int thing = -1;         // nor that, but a fish he ate: Things::Kind
    };
    std::vector<Lasting> lasting(int& kind);
    // A picture of the game's interface by its number; no texture: it can't be had.
    Picture image(int number);
    nvrhi::ITexture* painted(int thing);        // one of Things::Kind

    // The last of our windows is closed.
    void rest();
    Source& source();

    // What the game's own sheet writes, listened to while it draws it (panels.cpp).
    struct Heard
    {
        std::wstring experience, hit, weapon, arts;
        int attributePoints = 0;
        bool operator==(const Heard&) const = default;
    };
    void hear(const Heard& heard);
    // The portrait of the last foe in that sheet: it is kept until there is another one.
    void hearFoe(const Picture& picture);
    // What that sheet says of one of its lower rows.
    void hearDetail(Detail of, const std::vector<Line>& lines);
    // The game's label of an art on its page: the numbers of the hero's level and of the next one.
    void hearArt(int art, std::wstring_view label);
    // The numbers for this art are known at the hero's level.
    bool heardArt(int art);
    // The art of this hero's class that a label of the game's is about, the one he has now if two are called the same; 0: none is.
    int artOf(std::wstring_view label);
    // The game's label of one of the smith's three buttons, and its disc. `armour`: such a thing lies before him, else a weapon or nothing.
    void hearWork(int button, bool armour, std::wstring_view label);
    void hearWorkDisc(int button, const Picture& picture);
    // From now on what the game draws of its things is listened to, for the figures of what is worn: that has no models of its own, the window that shows it
    // brings them. How many calls of the game's code go by here now. Part of install().
    int listenToThings();

    // The figure of a thing in the units of the frame that is drawn in (UiCanvas::frame), as the game's windows draw it; false: it isn't loaded (a rune is then, one in a
    // frame), or it is worn and no window has shown it yet in this frame.
    bool figure(IDirect3DDevice7* device, const Thing& thing, float x, float y, float w, float h);
}
