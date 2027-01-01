// Ancaria's windows over the game's own (src/bild/ui/panels/panels.cpp) without the game. The windows here have the game's objects and tables, draw at the
// places the traces of the real ones gave, ask the mouse where it is, write with the game's fonts, set the text of a label, and take the clicks. What they
// draw is of two colours: what is to be left out and what is to be seen. The hero and his things are those of finestre.cpp; what panels.cpp asks of the
// game (facts_game.h) it reads out of a memory like the game's (memoria.h).
#include "regia.h"
#include "finestre.h"
#include "memoria.h"

#include "controller/inject.h"
#include "engine/sacred_addr.h"
#include "game/beasts.h"
#include "render/device_proxy.h"
#include "sacred/mouse.h"
#include "sacred/ui.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "ui/panels/brush.h"
#include "ui/panels/facts_game.h"
#include "ui/panels/lore.h"
#include "ui/panels/panels.h"
#include "ui/panels/windows.h"
#include "ui/ui_anchor.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"
#include "ui/ui_windows.h"
#include "patch.h"

#include <windows.h>
#include <d3d.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <psapi.h>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace Sacred;
    using Panels::Spot;
    using Panels::Zone;
    using Held = Panels::Live::Held;
    using W = cUI_Manager::Window;
    constexpr int kWindows = static_cast<int>(W::count);

    constexpr uint32_t kGone = 0xFFFF00FF;      // of the game's: to be left out where ours is
    constexpr uint32_t kStays = 0xFF00FFFF;     // ... to be seen all the same
    constexpr uint32_t kLarge = 0xFF2040FF;     // the large pictures behind the arts and the combos
    constexpr uint32_t kBinding = 0xFF604020;   // the book's: below our pages
    constexpr uint32_t kMark = 0xFF8060FF;      // its tabs and its bookmarks: beside them
    constexpr uint32_t kBar = 0xFF808000;
    constexpr uint32_t kLabel = 0xFFFF8000;
    constexpr uint32_t kChosen = 0xFFD9B56A;        // of ours: the frame around what the mouse is on (drawChosen)
    constexpr Panels::Place kFingers[] = {Panels::Place::Ring1, Panels::Place::Ring2, Panels::Place::Ring3, Panels::Place::Ring4};
    constexpr uint32_t kFigure = 0xFF00FF00;

    int g_bad = 0;
    void check(bool right, const char* format, ...)
    {
        char text[512];
        va_list list;
        va_start(list, format);
        vsnprintf(text, sizeof(text), format, list);
        va_end(list);
        std::printf("regia: %s%s\n", text, right ? "" : "   <-- SBAGLIATO");
        g_bad += !right;
    }

    // ---- The hero ----

    // As the file has him, but for what is changed while it is played.
    struct Played
    {
        Panels::Source* from = nullptr;
        Panels::Hero now;
        bool changed = false;

        const std::wstring& word(uint32_t text) const { return from->word(text); }
        const Panels::Thing* thing(uint32_t id) const { return from->thing(id); }
        uint32_t wornAt(Panels::Place place) const { return from->wornAt(place); }
        std::wstring artName(int art) const { return from->artName(art); }
    };
    Played g_hero;
    // What a click changes of him: done as the next frame begins, by the thread that draws.
    std::mutex g_changesLock;
    std::vector<std::function<void()>> g_changes;
    void later(std::function<void()> change)
    {
        std::scoped_lock lock(g_changesLock);
        g_changes.push_back(std::move(change));
    }
    std::map<int, std::vector<Held>> g_lying;           // by container

    // What panels.cpp knows of him.
    const Panels::Hero& read()
    {
        static const Panels::Hero none;
        const Panels::Hero* const hero = Panels::Live::source().hero();
        return hero ? *hero : none;
    }

    // ---- The game's objects ----

    struct Fake { alignas(16) uint8_t bytes[0x2400]; };
    struct Table { const void* locator; void* slots[24]; };
    struct TypeName { void* table; void* spare; char name[32]; };
    struct Locator { uint32_t signature, offset, constructor; const TypeName* type; const void* hierarchy; };

    alignas(16) uint8_t g_managerBytes[0x4000];
    cUI_Manager* g_managerAt = reinterpret_cast<cUI_Manager*>(g_managerBytes);
    Fake g_fakes[kWindows], g_popupBytes;
    Table g_tables[kWindows], g_popupTable, g_tabTable, g_linesTable;
    TypeName g_tabType = {nullptr, nullptr, ".?AVcUI_TabControl@@"};
    Locator g_tabLocator = {0, 0, 0, &g_tabType, nullptr};
    cUI_BusyDlg g_dialog{};
    Table g_dialogTable;
    int g_places = 2;               // for weapons and for arts, on the bar
    cUI_Popup* g_popups[1] = {reinterpret_cast<cUI_Popup*>(&g_popupBytes)};
    cMouse g_mouse{};
    POINT g_cursor = {};
    uint32_t g_downTable[4] = {}, g_upTable[4] = {};
    IDirectDrawSurface7* g_white = nullptr;
    HWND g_messages = nullptr;

    struct At { W window; int x, y, w, h; };
    constexpr At kAt[] = {{W::taskbar, 0, 676, 1024, 92}, {W::inventory, 0, 388, 640, 256}, {W::equipment, 656, 388, 256, 256}, {W::merchant, 0, 0, 640, 336},
        {W::stats, 656, 0, 256, 420}, {W::questbook, 64, 64, 832, 576}, {W::chest, 0, 0, 640, 320}, {W::blacksmith, 0, 0, 640, 352}, {W::master, 0, 0, 640, 336},
        {W::horse, 256, 204, 512, 360}, {W::options, 0, 0, 1024, 768}, {W::savegame, 0, 0, 1024, 768}, {W::megamap, 0, 0, 1024, 768}};
    // As cUI_Manager draws them and as it asks them.
    constexpr W kDrawn[] = {W::blacksmith, W::merchant, W::master, W::chest, W::inventory, W::taskbar, W::stats, W::equipment, W::questbook, W::horse};
    // While one of these is open it draws nothing else.
    constexpr W kAlone[] = {W::savegame, W::options, W::megamap};
    constexpr W kAsked[] = {W::horse, W::questbook, W::stats, W::taskbar, W::inventory, W::equipment, W::merchant, W::blacksmith, W::master, W::chest};

    cUI_Window2* window(W w) { return reinterpret_cast<cUI_Window2*>(&g_fakes[static_cast<int>(w)]); }
    void show(W w, bool on) { on ? window(w)->flags |= cUI_Control2::visibleFlag : window(w)->flags &= ~cUI_Control2::visibleFlag; }

    cUI_TabControl g_packTabs{}, g_stallTabs{};
    cUI_TabControl::Page g_packPages[3] = {}, g_stallPages[3] = {};
    cUI_Control2 g_buttons[6] = {}, g_slots[10] = {};
    // The merchant has his tabs as the inventory has them, behind a member; or (linguette=1) among his children.
    cUI_Control2* g_merchantChildren[1] = {&g_stallTabs};
    TypeName g_panelType = {nullptr, nullptr, ".?AVcUI_TabPanel@@"}, g_pageType = {nullptr, nullptr, ".?AVcUI_Merchandise@@"};
    Locator g_panelLocator = {0, 0, 0, &g_panelType, nullptr}, g_pageLocator = {0, 0, 0, &g_pageType, nullptr};
    Table g_panelTable, g_pageTable;
    Fake g_stallPanel, g_stallWindows[3];
    cUI_Inventory3::Tabs g_tabs{};

    // The combo master's window: its two pages, each an object of its own class. What lies on them.
    TypeName g_sheetType = {nullptr, nullptr, ".?AVcUI_TabSheet@@"}, g_comboType = {nullptr, nullptr, ".?AVcUI_MasterCombo@@"}, g_lottoType = {nullptr, nullptr, ".?AVcUI_MasterLotto@@"};
    Locator g_sheetLocator = {0, 0, 0, &g_sheetType, nullptr}, g_comboLocator = {0, 0, 0, &g_comboType, nullptr}, g_lottoLocator = {0, 0, 0, &g_lottoType, nullptr};
    Table g_sheetTable, g_comboTable, g_lottoTable;
    Fake g_masterSheet, g_masterCombo, g_masterLotto;
    cUI_TabControl g_masterTabs{};
    cUI_TabControl::Page g_masterPages[2] = {};
    cUI_Control2 g_masterButtons[2] = {};
    bool g_symbol = false;          // a combo is being made
    int g_combined = 0;             // ... of so many arts
    int g_asks = -1;                // what the smith or the master wants for it, -1: nothing is written
    bool g_unknown = false;         // of what lies in the smith's rings one thing can't be known
    TypeName g_smithType = {nullptr, nullptr, ".?AVcUI_Blacksmith@@"};
    Locator g_smithLocator = {0, 0, 0, &g_smithType, nullptr};
    uint8_t* smiths(int ring) { return g_fakes[static_cast<int>(W::blacksmith)].bytes + ring * 0x10C; }
    // What lies in a ring of the smith's: a thing, or one of his arts, which is one as well. 0: nothing.
    void forge(int ring, uint32_t id = 0, uint32_t type = 0)
    {
        std::memcpy(smiths(ring) + 0x4C8, &id, sizeof(id));
        std::memcpy(smiths(ring) + 0x4CC, &type, sizeof(type));
    }
    uint32_t forged(int ring)
    {
        uint32_t type;
        std::memcpy(&type, smiths(ring) + 0x4CC, sizeof(type));
        return type;
    }
    // ... and in one of the master's: an art.
    void combine(int ring, uint32_t art)
    {
        const uint32_t lies = art != 0, level = 1;
        std::memcpy(g_masterCombo.bytes + ring * 0x188 + 0x25C, &lies, sizeof(lies));
        std::memcpy(g_masterCombo.bytes + ring * 0x188 + 0x2CC, &art, sizeof(art));
        std::memcpy(g_masterCombo.bytes + ring * 0x188 + 0x2D0, &level, sizeof(level));
    }
    void rune(int place, uint32_t id) { std::memcpy(g_masterLotto.bytes + 0x250 + place * 0x114, &id, sizeof(id)); }
    uint32_t rune(int place)
    {
        uint32_t id;
        std::memcpy(&id, g_masterLotto.bytes + 0x250 + place * 0x114, sizeof(id));
        return id;
    }
    cUI_Book g_books[4] = {};
    cUI_Book* g_bookList[4] = {&g_books[0], &g_books[1], &g_books[2], &g_books[3]};

    // The hero's page of the arts: column by column, above and below, as the wood elf has it.
    constexpr int kDiscX[8] = {16, 94, 172, 250, 328, 406, 484, 562}, kDiscY[8] = {432, 480, 480, 448, 432, 416, 416, 432};
    struct Disc { int art, x, y; };
    std::vector<Disc> g_discs;
    int g_hand = 0;                 // the art in it
    bool g_wornSeen = true;         // the window of what the hero wears draws it

    bool g_skills = false;          // the list of the hero's sheet
    bool g_picking = false;         // ... is the one a new skill is picked from (n_nuova_abilita, a photo of the game)
    std::vector<int> pickable()
    {
        std::vector<int> ids;
        for (int id = 1; id <= Panels::Game::kSkills && ids.size() < 8; ++id)
        {
            if (g_hero.now.skill(id) < 1 && !g_hero.word(Panels::Game::SkillName + static_cast<uint32_t>(id)).empty())
            {
                ids.push_back(id);
            }
        }
        return ids;
    }
    bool g_title = false;           // ... its title went down
    int g_plus = -1;

    // ---- Drawing ----

    void quad(IDirect3DDevice7* d, float x, float y, float w, float h, uint32_t color, bool picture = true)
    {
        struct V { float x, y, z, rhw; uint32_t color; float u, v; };
        V v[4] = {{x, y, 0, 1, color, 0, 0}, {x + w, y, 0, 1, color, 1, 0}, {x, y + h, 0, 1, color, 0, 1}, {x + w, y + h, 0, 1, color, 1, 1}};
        d->SetTexture(0, picture ? g_white : nullptr);
        d->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, v, 4, 0);
    }
    void quad(IDirect3DDevice7* d, int x, int y, int w, int h, uint32_t color, bool picture = true)
    {
        quad(d, static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h), color, picture);
    }

    // A text is a bar here, as wide as its letters are many.
    uint32_t g_ink = kGone;
    int __fastcall fontDraw(void*, void*, IDirect3DDevice7* d, const UiRect* rect, const wchar_t* text, uint32_t, uint32_t)
    {
        quad(d, rect->x, rect->y + 4, static_cast<int>(std::wcslen(text)) * 6, 8, g_ink);
        return 1;
    }
    uint32_t __fastcall nothing(void*) { return 0; }
    void* g_fontTable[16];
    struct { void** table; } g_font = {g_fontTable};
    struct { void *first, *last, *end; } g_fonts;
    void* g_fontList[1] = {&g_font};
    void* g_fontsAt = &g_fonts;

    void write(IDirect3DDevice7* d, int x, int y, const std::wstring& text, uint32_t color = kGone)
    {
        const UiRect rect = {x, y, 200, 16};
        g_ink = color;
        reinterpret_cast<int(__fastcall*)(void*, void*, IDirect3DDevice7*, const UiRect*, const wchar_t*, uint32_t, uint32_t)>(g_font.table[6])(&g_font, nullptr, d, &rect, text.c_str(), 0xFFFFFFFF, 0);
    }

    // The label's text, as the windows set it while they are drawn: a vector of letters.
    __declspec(noinline) uint32_t __fastcall setText(cUI_Popup* popup, void*, uint32_t, uint32_t, uint32_t)
    {
        popup->flags |= cUI_Control2::visibleFlag;
        return 1;
    }
    void label(int x, int y, const std::wstring& text)
    {
        cUI_Popup* const popup = g_popups[0];
        popup->x = x;
        popup->y = y;
        const wchar_t* range[2] = {text.data(), text.data() + text.size()};
        Addr::cUI_Popup_setText(popup, 0, reinterpret_cast<uint32_t>(range), 1);
    }

    void cells(IDirect3DDevice7* d, int container, int top)
    {
        int x = 0, y = 0;
        UiCanvas::frameCursor(x, y);
        for (const Held& h : g_lying[container])
        {
            const int left = h.column * 32, above = top + h.row * 32;
            for (int i = 0; i < h.wide * h.high; ++i)
            {
                quad(d, left + i % h.wide * 32, above + i / h.wide * 32, 32, 32, kGone, false);
            }
            quad(d, left + 2, above + h.high * 32 - 18, 17, 16, kStays);
            if (x >= left && x < left + h.wide * 32 && y >= above && y < above + h.high * 32)
            {
                label(x, y, g_hero.thing(h.id) ? g_hero.thing(h.id)->name : L"?");
            }
        }
        if (g_mouse.heldItem && x >= 0 && x < 640 && y >= top)
        {
            quad(d, x / 32 * 32, y / 32 * 32, 32, 32, 0xFF00C0FF, false);     // where it may go
        }
    }

    // The game draws a container in one call: its cells with what lies there, the marks for what the hand carries, and in the backpack that itself.
    struct Entry { int container, top; };       // container -1: none is there, only the hand
    __declspec(noinline) void __fastcall drawEntry(void* self, void*, IDirect3DDevice7* d, int)
    {
        const Entry& e = *static_cast<const Entry*>(self);
        if (e.container >= 0)
        {
            cells(d, e.container, e.top);
        }
        if (g_mouse.heldItem && e.top > 336)
        {
            int x = 0, y = 0;
            UiCanvas::frameCursor(x, y);
            quad(d, x - 24, y - 24, 48, 48, kStays);
        }
    }
    void entry(IDirect3DDevice7* d, int container, int top)
    {
        Entry e{container, top};
        Addr::cInventoryEntry_render(&e, d, 1);
    }

    // A line of letters, each of them a picture as the game draws them.
    void letters(IDirect3DDevice7* d, int x, int y, int count, uint32_t color = kGone)
    {
        for (int i = 0; i < count; ++i)
        {
            quad(d, x + i * 10, y, 11, 22, color);
        }
    }

    // As the traces of 26 December have them ([Debug] UiTrace): the back, the edges, the title, the face; what lies there and the discs.
    void drawSmithsWindow(IDirect3DDevice7* d, int x, int y)
    {
        quad(d, 0, 16, 640, 324, kGone, false);
        for (int i = 0; i < 10; ++i)
        {
            quad(d, 503, 22 + 32 * i, 6, 32, kGone);
            quad(d, 32 * i, 17, 32, 6, kGone);
            quad(d, 32 * i, 340, 32, 5, kGone);
        }
        quad(d, 0, 11, 38, 20, kGone);
        quad(d, 608, 10, 38, 18, kGone);
        quad(d, 607, 308, 38, 37, kGone);
        letters(d, 16, 32, 22);
        quad(d, 524, 42, 96, 128, kGone);
        quad(d, 16, 64, 96, 160, kGone);
        quad(d, 16, 64, 96, 160, kGone);
        const std::vector<Held>& lies = g_lying[Memoria::kBench];
        if (!lies.empty())
        {
            quad(d, 18, 200, 17, 16, kStays);
            // A ring for each of its sockets with an arrow between two of them, and the hammer.
            const int sockets = g_hero.thing(lies.front().id)->socketCount();
            for (int i = 0; i < sockets; ++i)
            {
                quad(d, 16 + 88 * i, 232, 64, 64, kStays);
                if (i)
                {
                    quad(d, 88 * i, 256, 13, 21, kStays);
                }
                // What lies there: five lines each, in two columns that run into each other.
                for (int line = 0; line < 5 && forged(i); ++line)
                {
                    letters(d, i < 2 ? 124 : 304, 58 + 13 * (line + i % 2 * 5), 17, g_unknown ? kStays : kGone);
                }
                if (x >= 16 + 88 * i && x < 80 + 88 * i && y >= 232 && y < 296)
                {
                    label(x, y, forged(i) ? L"quello che c'e' nel foro" : L"Colloca qui la modifica");
                }
            }
            if (sockets)
            {
                quad(d, 432, 232, 61, 60, kStays);
                if (g_asks >= 0)
                {
                    write(d, 429, 296, std::to_wstring(g_asks), kStays);
                }
                if (x >= 432 && x < 493 && y >= 232 && y < 292)
                {
                    label(x, y, L"il martello");
                }
            }
        }
        constexpr int kDiscs[3][2] = {{512, 192}, {576, 192}, {544, 256}};
        for (int i = 0; i < 3; ++i)
        {
            quad(d, kDiscs[i][0], kDiscs[i][1], 61, 60, kStays);
            if (x >= kDiscs[i][0] && x < kDiscs[i][0] + 61 && y >= kDiscs[i][1] && y < kDiscs[i][1] + 60)
            {
                label(x, y, Memoria::workLabel(i));
            }
        }
        if (x >= 16 && x < 112 && y >= 64 && y < 224)
        {
            label(x, y, lies.empty() ? L"Poni qui l'arma" : L"l'oggetto");
        }
    }

    void drawMastersWindow(IDirect3DDevice7* d, int x, int y)
    {
        quad(d, 512, 16, 128, 324, kGone, false);
        quad(d, 0, 50, 512, 292, kGone, false);
        for (int i = 0; i < 10; ++i)
        {
            quad(d, 511, 22 + 32 * i, 6, 32, kGone);
            quad(d, 64 * i, i % 3 ? 336 : 332, 64, 18 + i % 5, kGone);
            quad(d, 32 * i, 47, 32, 6, kGone);
        }
        quad(d, 607, 308, 38, 37, kGone);
        quad(d, 511, 11, 38, 20, kGone);
        quad(d, 613, 10, 38, 18, kGone);
        letters(d, 16, 62, 17);
        quad(d, 524, 26, 96, 128, kGone);
        quad(d, 16, 92, 89, 88, kGone);
        if (g_masterTabs.activePage == 0)
        {
            if (g_symbol)
            {
                quad(d, 27, 103, 64, 64, kStays);
                for (int i = 0; i < 4; ++i)
                {
                    if (i < g_combined)
                    {
                        // Its name with the level, and its price.
                        quad(d, 16 + 88 * i, 212, 64, 64, kStays);
                        letters(d, 146, 108 + 18 * i, 16, kStays);
                        write(d, 14 + 88 * i, 276, L"100", kStays);
                        letters(d, 14 + 88 * i, 292, 3, kStays);
                    }
                    quad(d, 16 + 88 * i, 212, 64, 64, kStays);
                    if (x >= 16 + 88 * i && x < 80 + 88 * i && y >= 212 && y < 276)
                    {
                        label(x, y, i < g_combined ? L"un'arte" : L"Per creare una Combo");
                    }
                    if (i < 3)
                    {
                        quad(d, 88 + 88 * i, 236, 13, 21, kStays);
                    }
                }
                quad(d, 432, 212, 61, 60, kStays);
                if (g_asks >= 0)
                {
                    write(d, 429, 276, std::to_wstring(g_asks), kStays);
                    letters(d, 429, 292, 3, kStays);
                }
            }
            if (x >= 16 && x < 105 && y >= 92 && y < 180)
            {
                label(x, y, g_symbol ? L"il simbolo" : L"Posiziona una Runa");
            }
        }
        else
        {
            for (int i = 1; i < 4; ++i)
            {
                quad(d, 16 + 105 * i, 92, 89, 88, kGone);
            }
            quad(d, 168, 200, 89, 88, kGone);
            quad(d, 432, 212, 61, 60, kStays);
            if (g_asks >= 0)
            {
                letters(d, 300, 224, 3, kStays);
                write(d, 300, 244, std::to_wstring(g_asks), kStays);
            }
            if (x >= 168 && x < 257 && y >= 200 && y < 288)
            {
                label(x, y, L"quello che ne verra'");
            }
            for (int i = 0; i < 4; ++i)
            {
                if (rune(i) && x >= 16 + 105 * i && x < 105 + 105 * i && y >= 92 && y < 180)
                {
                    label(x, y, L"una runa");
                }
            }
        }
        for (const cUI_Control2& b : g_masterButtons)
        {
            for (int at = 0; at < b.width; at += at ? 11 : 42)
            {
                quad(d, b.x + at, 5, at ? 11 : 42, 43, kGone);
            }
            letters(d, b.x + 29, 6, 5);
        }
        if (x >= 432 && x < 493 && y >= 212 && y < 272)
        {
            label(x, y, L"il bottone");
        }
        letters(d, 520, 190, 11);
        letters(d, 543, 212, 5);
    }

    std::wstring number(int n) { return std::to_wstring(n); }
    const wchar_t* c(const std::wstring& s) { return s.c_str(); }

    void drawBelow(IDirect3DDevice7* d)
    {
        write(d, 672, 241, L"ESP");
        write(d, 850, 241, L"2834");
        write(d, 672, 264, L"ATT");
        write(d, 770, 264, L"53");
        write(d, 672, 283, L"DIF");
        write(d, 770, 283, L"37");
        write(d, 850, 264, L"%");
        write(d, 850, 283, L"75%");
        write(d, 672, 306, L"ARMA");
        write(d, 850, 306, L"30-36");
        write(d, 672, 325, L"ARTI");
        write(d, 850, 325, L"56-67");
        quad(d, 804, 264, 40, 40, kGone);
        quad(d, 898, 10, 34, 33, kStays);
    }

    void drawStats(IDirect3DDevice7* d)
    {
        using namespace Panels::Game;
        const Panels::Hero& hero = g_hero.now;
        quad(d, 656, 0, 256, 420, kGone);
        quad(d, 656, 222, 256, 1, kGone, false);
        write(d, 672, 24, hero.name);
        write(d, 860, 24, number(hero.level));
        int x = 0, y = 0;
        UiCanvas::frameCursor(x, y);
        // With the mouse on a row below, what there is to say of it stands in the place of the list: a word, and behind it its value.
        const int told = x < 656 || x >= 912 || y < 262 || y >= 372 ? -1 : y < 304 ? 0 : y < 326 ? 1 : y < 345 ? 2 : 3;
        if (const std::vector<Panels::Line>* box = told < 0 ? nullptr : g_hero.from->detail(static_cast<Panels::Detail>(told)))
        {
            int at = 50;
            for (const Panels::Line& l : *box)
            {
                write(d, 672, at, l.label);
                l.value.empty() ? static_cast<void>(0) : write(d, 850, at, l.value);
                at += 19;
            }
            drawBelow(d);
            g_picking = false;
            return;
        }
        const std::vector<int> picks = g_picking ? pickable() : std::vector<int>();
        for (size_t i = 0; i < picks.size(); ++i)
        {
            write(d, 672, 69 + 19 * static_cast<int>(i), g_hero.word(SkillName + static_cast<uint32_t>(picks[i])));
            quad(d, 888, 72 + 19 * static_cast<int>(i), 16, 16, kGone);
        }
        if (g_picking)
        {
            write(d, 672, 50, g_hero.word(NewSkill));
        }
        else
        {
            write(d, 720, 48, g_hero.word(g_skills ? Skills : Attributes));
            write(d, 890, 48, number(g_skills ? hero.skillPoints : hero.attributePoints));
        }
        const int points = g_skills ? hero.skillPoints : hero.attributePoints;
        int rows = g_picking ? 0 : g_skills ? static_cast<int>(hero.skills.size()) : 6;
        if (g_skills && !g_picking && hero.newSkills > 0)
        {
            write(d, 672, 69 + 19 * rows, g_hero.word(NewSkill));
            write(d, 850, 69 + 19 * rows, number(hero.newSkills));
            quad(d, 888, 72 + 19 * rows, 16, 16, kGone);
        }
        for (int i = 0; i < rows; ++i)
        {
            const Panels::Hero::Skill s = g_skills ? hero.skills[static_cast<size_t>(i)] : Panels::Hero::Skill{i, hero.attributes[static_cast<size_t>(i)]};
            write(d, 672, 69 + 19 * i, g_hero.word((g_skills ? SkillName : Strength) + static_cast<uint32_t>(s.id)));
            write(d, 850, 69 + 19 * i, number(s.level));
            if (points)
            {
                quad(d, 888, 72 + 19 * i, 16, 16, kGone);
            }
        }
        rows += static_cast<int>(picks.size());
        // On a row of the list it explains that, and most of what stands below is gone.
        if (x >= 672 && x < 880 && y >= 69 && y < 69 + 19 * rows)
        {
            label(x, y, L"riga " + number((y - 69) / 19));
            return;
        }
        drawBelow(d);
        // With the mouse on the rows below, the list of the skills to pick from is gone in the next frame.
        if (g_picking && x >= 656 && x < 912 && y >= 241 && y < 420)
        {
            g_picking = g_skills = false;
        }
    }

    // The stable's box, for one horse at a time.
    uint32_t g_horse = 0;
    std::wstring g_owner;           // whose it is; empty: it is for sale
    int g_costs = 0, g_heals = -1;  // its price, and what healing costs (-1: nothing is written of that)
    bool g_another = false;         // what it says is of another horse
    std::vector<std::pair<int, std::wstring>> g_offers;     // the words to click on, and where they begin
    int g_stableX = 0, g_stableY = 0;                       // the pointer as it sees it
    __declspec(noinline) uint32_t __fastcall showHorse(void*, void*, uint32_t id)
    {
        g_horse = id;
        show(W::horse, true);
        return 1;
    }
    __declspec(noinline) uint32_t __fastcall classText(void*, void*, uint32_t horseClass) { return 9069 + std::min(horseClass, 9u); }

    // As the trace of 26 December has it: a veil, whose it is, who keeps the stable, the horse line by line, what it costs, the words.
    void drawStable(IDirect3DDevice7* d, int x, int y)
    {
        g_stableX = x;
        g_stableY = y;
        quad(d, 256, 204, 512, 364, kGone, false);
        quad(d, 272, 268, 96, 128, kStays);
        if (!g_owner.empty())
        {
            write(d, 468, 208, g_owner);
        }
        const Panels::Source& texts = *g_hero.from;
        const auto word = [&](uint32_t id) { return const_cast<Panels::Source&>(texts).word(id); };
        const std::wstring label = Finestre::horseLabel(g_horse == Memoria::kOwnHorse ? 0 : 1) + L"\\n";
        int line = 238;
        for (size_t from = 0, to; (to = label.find(L"\\n", from)) != std::wstring::npos; from = to + 2)
        {
            const std::wstring one = label.substr(from, to - from);
            const size_t colon = one.find(L": ");
            const std::wstring name = one.substr(0, colon);
            if (colon == std::wstring::npos || name == word(Panels::Game::Price) || name == word(Panels::Game::Riding))
            {
                continue;
            }
            write(d, 381, line, name);
            write(d, 640, line, g_another && name == word(Panels::Game::Level) ? L"999" : one.substr(colon + 2));
            line += 24;
        }
        write(d, 381, 454, word(Panels::Game::Riding));
        write(d, 664, 454, L"0/0");
        if (g_heals >= 0)
        {
            write(d, 381, 486, word(Panels::Game::HealingCosts));
            write(d, 670, 486, std::to_wstring(g_heals));
        }
        write(d, 381, 510, word(Panels::Game::StablePrice));
        write(d, 660, 510, std::to_wstring(g_costs));
        for (const auto& [at, text] : g_offers)
        {
            write(d, at, 544, text, kStays);
        }
    }

    void drawWindow(W w, IDirect3DDevice7* d)
    {
        int x = 0, y = 0;
        UiCanvas::frameCursor(x, y);
        switch (w)
        {
        case W::inventory:
        {
            quad(d, 0, 388, 640, 256, g_packTabs.activePage ? kLarge : kGone);
            for (int i = 0; i < 3; ++i)
            {
                const cUI_Control2& b = g_buttons[i];
                for (int at = 0; at < b.width; at += at ? 11 : 42)
                {
                    quad(d, b.x + at, 349, at ? 11 : 42, 43, kGone);
                }
            }
            if (g_packTabs.activePage == 0)
            {
                quad(d, -2, 642, 34, 34, kGone);
            }
            else if (g_packTabs.activePage == 1)
            {
                for (const Disc& disc : g_discs)
                {
                    quad(d, disc.x, disc.y, 64, 64, kGone);
                    quad(d, disc.x, disc.y, 64, 64, kGone);
                    if (x >= disc.x && x < disc.x + 64 && y >= disc.y && y < disc.y + 64)
                    {
                        // With two levels out of his things it names the one that he has without them: that the game does so is not known, nor that it doesn't.
                        const Panels::Hero::Known* const known = g_hero.now.art(disc.art);
                        label(x, y, Memoria::artLabel(disc.art, known ? known->whole() : 0, known && known->more == 2 ? known->level : 0));
                    }
                }
                if (g_hand)
                {
                    quad(d, x - 32, y - 32, 64, 64, kStays);
                }
            }
            else
            {
                for (const auto& [sx, sy] : {std::pair{32, 420}, {320, 420}, {32, 528}, {320, 528}})
                {
                    quad(d, sx, sy, 64, 64, kGone);
                }
            }
            entry(d, g_packTabs.activePage ? -1 : static_cast<int>(g_hero.now.id), 392);
            break;
        }
        case W::merchant: case W::chest:
            quad(d, 0, 0, 640, 336, kGone);
            entry(d, w == W::chest ? 17 : 20 + g_stallTabs.activePage, w == W::chest ? 20 : 52);
            break;
        case W::blacksmith: drawSmithsWindow(d, x, y); break;
        case W::master: drawMastersWindow(d, x, y); break;
        case W::horse: drawStable(d, x, y); break;
        case W::taskbar:
            quad(d, 100, 700, 824, 60, kBar);
            quad(d, 898, 10, 33, 33, kGone);
            break;
        case W::stats: drawStats(d); break;
        case W::equipment:
            quad(d, 656, 388, 256, 256, kGone);
            quad(d, 752, 400, 64, 64, kGone);
            quad(d, 760, 452, 8, 8, kStays);
            if (g_wornSeen)
            {
                Memoria::drawWorn();
            }
            if (x >= 752 && x < 816 && y >= 400 && y < 464)
            {
                label(x, y, L"addosso");
            }
            break;
        case W::questbook:
            for (int i = 0; i < 6; ++i)
            {
                quad(d, 128 + 256 * (i % 3), 128 + 256 * (i / 3), 256, 256, kBinding);
            }
            for (int i = 0; i < 4; ++i)
            {
                quad(d, 164 + 72 * i, 72, 64, 102, kMark);
                if (static_cast<cUI_Diary*>(window(w))->currentTab == 1 ? g_books[1].tabs[i].visible() : i == 0)
                {
                    quad(d, 85, 184 + 80 * i, 64, 64, kMark);
                }
            }
            for (int i = 0; i < 8; ++i)
            {
                quad(d, (i % 4 < 2 ? 128 : 132) + 256 * (i % 4) - (i % 4 > 1 ? 128 : 0), 128 + 256 * (i / 4), i % 2 ? 128 : 256, 256, kGone);
            }
            quad(d, 861, 129, 34, 34, kStays);
            write(d, 217, 160, L"libro");
            break;
        case W::options: case W::savegame: case W::megamap: quad(d, 0, 0, 1024, 768, kGone, false); break;
        default: break;
        }
    }

    W which(const cUI_Control2* self) { return static_cast<W>(reinterpret_cast<const Fake*>(self) - g_fakes); }
    uint32_t __fastcall render(cUI_Control2* self, void*, IDirect3DDevice7* d)
    {
        if (self->visible())
        {
            drawWindow(which(self), d);
        }
        return 1;
    }
    uint32_t __fastcall render2(cUI_Window2* self, void*, IDirect3DDevice7* d, uint32_t, uint32_t) { return render(self, nullptr, d); }
    uint32_t __fastcall renderPopup(cUI_Control2* self, void*, IDirect3DDevice7* d)
    {
        if (self->visible())
        {
            quad(d, self->x, self->y, 120, 40, kLabel);
            Memoria::drawInLabel();
        }
        self->flags &= ~cUI_Control2::visibleFlag;
        return 1;
    }

    // ---- Clicks ----

    struct Got { W window; bool down; int button, x, y; };
    std::vector<Got> g_got;
    int g_world = 0;

    bool in(const cUI_Control2& control, int x, int y)
    {
        const UiRect r = const_cast<cUI_Control2&>(control).absoluteRect();
        return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
    }

    uint32_t __fastcall receive(cUI_Control2* self, void*, cEvent* event)
    {
        const cEventMouse* const mouse = cEventMouse::of(event);
        const W w = which(self);
        const bool down = mouse->vtable == Addr::cEventMouseDown_vtable;
        const int x = mouse->x, y = mouse->y, button = reinterpret_cast<const int*>(mouse)[1];
        bool inside = in(*self, x, y);
        const size_t before = g_got.size();
        g_got.push_back({w, down, button, x, y});
        switch (w)
        {
        case W::inventory:
            for (int i = 0; i < 3; ++i)
            {
                if (down && in(g_buttons[i], x, y))
                {
                    g_packTabs.activePage = static_cast<uint16_t>(i);
                    inside = true;
                }
            }
            inside |= x >= 0 && x < 32 && y >= 642 && y < 676;
            if (g_packTabs.activePage == 1 && down)
            {
                for (const Disc& disc : g_discs)
                {
                    g_hand = x >= disc.x && x < disc.x + 64 && y >= disc.y && y < disc.y + 64 ? disc.art : g_hand;
                }
            }
            g_hand = down ? g_hand : 0;
            break;
        case W::merchant:
            for (int i = 0; i < 3; ++i)
            {
                g_stallTabs.activePage = down && in(g_buttons[3 + i], x, y) ? static_cast<uint16_t>(i) : g_stallTabs.activePage;
            }
            break;
        case W::master:
            for (int i = 0; i < 2; ++i)
            {
                g_masterTabs.activePage = down && in(g_masterButtons[i], x, y) ? static_cast<uint16_t>(i) : g_masterTabs.activePage;
            }
            break;
        case W::stats:
        {
            const int row = x >= 888 && x < 904 && y >= 72 && (y - 72) % 19 < 16 ? (y - 72) / 19 : -1;
            const bool title = x >= 700 && x < 860 && y >= 48 && y < 68;
            if (down)
            {
                g_title = title;
                g_plus = row;
                break;
            }
            later([title, row, pressed = g_plus, on = g_title] {
            if (g_picking && title && on)
            {
                g_picking = g_skills = false;
                return;
            }
            g_skills ^= title && on;
            Panels::Hero& hero = g_hero.now;
            if (g_picking)
            {
                if (const std::vector<int> picks = pickable(); row >= 0 && row == pressed && row < static_cast<int>(picks.size()) && hero.newSkills > 0)
                {
                    hero.skills.push_back({picks[static_cast<size_t>(row)], 1});
                    --hero.newSkills;
                    g_picking = false;
                    g_hero.changed = true;
                }
                return;
            }
            if (row >= 0 && row == pressed)
            {
                if (g_skills && hero.skillPoints > 0 && row < static_cast<int>(hero.skills.size()))
                {
                    ++hero.skills[static_cast<size_t>(row)].level;
                    --hero.skillPoints;
                }
                else if (g_skills && hero.newSkills > 0 && row == static_cast<int>(hero.skills.size()) && row < 8)
                {
                    g_picking = true;
                }
                else if (!g_skills && hero.attributePoints > 0 && row < 6)
                {
                    ++hero.attributes[static_cast<size_t>(row)];
                    --hero.attributePoints;
                }
                // The bar's "+" stops blinking with the first he gives out, whatever is left.
                static_cast<cUI_Taskbar2*>(window(W::taskbar))->levelUpButton.flags &= ~0x400000u;
                g_hero.changed = true;
            }
            });
            break;
        }
        case W::questbook:
        {
            auto* const diary = static_cast<cUI_Diary*>(self);
            for (int i = 0; i < cUI_Diary::tabCount && down; ++i)
            {
                diary->currentTab = in(diary->tabs[i], x, y) ? static_cast<uint16_t>(i) : diary->currentTab;
            }
            for (int i = 0; i < 4 && down && diary->currentTab == 1; ++i)
            {
                g_books[1].selectedTab = g_books[1].tabs[i].visible() && in(g_books[1].tabs[i], x, y) ? static_cast<uint16_t>(i) : g_books[1].selectedTab;
            }
            break;
        }
        default: break;
        }
        if (!inside)
        {
            g_got.resize(before);
        }
        return inside;
    }

    __declspec(noinline) uint32_t __fastcall worldMouse(cEngine*, void*, cEvent*, int)
    {
        ++g_world;
        return 1;
    }

    cMouse* __cdecl mouse() { return &g_mouse; }
    __declspec(noinline) void __cdecl cursorPos(HWND, POINT* pt) { *pt = g_cursor; }
    void __fastcall rectOf(cUI_Control2* self, void*, UiRect* out)
    {
        *out = {self->x, self->y, self->width, self->height};
        for (const cUI_Control2* p = self->parent; p; p = p->parent)
        {
            out->x += p->x;
            out->y += p->y;
        }
    }

    void pointer(float x, float y)
    {
        g_cursor = {static_cast<LONG>(x), static_cast<LONG>(y)};
        POINT p;
        Addr::getClientCursorPos(nullptr, &p);
        g_mouse.x = g_mouse.drawnX = p.x;
        g_mouse.y = g_mouse.drawnY = p.y;
    }

    // One button at the screen's point, as the engine hands it out: to the windows, and if none of them takes it to the world.
    void press(bool down, float x, float y, int button = 0)
    {
        pointer(x, y);
        struct { uintptr_t table; int button, x, y; uint32_t rest[4]; } e = {down ? Addr::cEventMouseDown_vtable : Addr::cEventMouseUp_vtable, button, g_mouse.x, g_mouse.y, {}};
        auto* const event = reinterpret_cast<cEvent*>(&e);
        for (const W w : kAsked)
        {
            if (window(w)->visible() && window(w)->vtable->receiveEvent(window(w), nullptr, event) & 0xFF)
            {
                return;
            }
        }
        Addr::cEngine_worldMouse(nullptr, event, 0);
    }
    void click(float x, float y, int button = 0)
    {
        press(true, x, y, button);
        press(false, x, y, button);
    }

    // The window's thread: what was posted to it (Inject).
    LRESULT CALLBACK gameProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        // It acts on the characters, not on the keys; Esc closes whatever is open.
        if (message == WM_CHAR)
        {
            const auto toggle = [](W w) { show(w, !window(w)->visible()); };
            switch (std::toupper(static_cast<int>(wParam & 0xFF)))
            {
            case VK_ESCAPE:
                for (const W w : {W::questbook, W::inventory, W::stats, W::equipment, W::merchant, W::chest, W::blacksmith, W::master})
                {
                    show(w, false);
                }
                break;
            case 'L': toggle(W::questbook); break;
            case 'I': toggle(W::inventory); toggle(W::stats); toggle(W::equipment); break;
            case 'M': toggle(W::merchant); break;
            case 'B': toggle(W::chest); break;
            default: break;
            }
        }
        return DefWindowProcA(hwnd, message, wParam, lParam);
    }
    LRESULT CALLBACK messageProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        LRESULT result = 0;
        if (Inject::unwrap(hwnd, message, wParam, lParam, &gameProc, result))
        {
            return result;
        }
        return Panels::message(message, wParam, lParam) ? 0 : gameProc(hwnd, message, wParam, lParam);
    }
    void pump()
    {
        MSG m;
        while (PeekMessageA(&m, g_messages, 0, 0, PM_REMOVE))
        {
            DispatchMessageA(&m);
        }
    }

    // ---- A frame ----

    DeviceProxy* g_proxy = nullptr;
    IDirectDrawSurface7* g_target = nullptr;
    int g_w = 0, g_h = 0;
    double g_took = 0.0;            // of the processor, in milliseconds

    void draw(int frames = 1)
    {
        LARGE_INTEGER a, b, f;
        QueryPerformanceFrequency(&f);
        for (; frames > 0; --frames)
        {
            pump();
            {
                std::scoped_lock lock(g_changesLock);
                for (const auto& change : g_changes)
                {
                    change();
                }
                g_changes.clear();
            }
            if (g_hero.changed)
            {
                g_hero.changed = false;
                Memoria::write(g_hero.now);
            }
            g_proxy->BeginScene();
            g_proxy->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF404040, 1.0f, 0);
            g_proxy->SetRenderState(D3DRENDERSTATE_ZENABLE, 0);
            g_proxy->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, 0);
            g_proxy->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, 1);
            g_proxy->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
            g_proxy->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
            g_proxy->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
            g_proxy->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            g_proxy->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
            g_proxy->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
            g_proxy->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
            QueryPerformanceCounter(&a);
            {
                UiCanvas::Scope ui;
                Panels::begin(g_proxy);
                const W* const alone = std::find_if(std::begin(kAlone), std::end(kAlone), [](W w) { return window(w)->visible(); });
                for (const W w : alone == std::end(kAlone) ? std::span<const W>(kDrawn) : std::span(alone, 1))
                {
                    cUI_Window2* const one = window(w);
                    w == W::merchant || w == W::questbook || w == W::blacksmith ? one->vtbl()->render2(one, nullptr, g_proxy, 0, 0) : one->vtable->render(one, nullptr, g_proxy);
                }
                g_popups[0]->vtable->render(g_popups[0], nullptr, g_proxy);
                Panels::end();
            }
            QueryPerformanceCounter(&b);
            g_took = static_cast<double>(b.QuadPart - a.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart);
            g_proxy->EndScene();
        }
    }

    // How many of the screen's pixels have this colour, in a part of it.
    int seen(uint32_t color, float x0 = 0.0f, float y0 = 0.0f, float x1 = 1e6f, float y1 = 1e6f)
    {
        DDSURFACEDESC2 l{};
        l.dwSize = sizeof(l);
        if (FAILED(g_target->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            std::printf("regia: lo schermo non si legge\n");
            return -1;
        }
        int n = 0;
        for (int y = std::max(static_cast<int>(y0), 0); y < std::min(static_cast<int>(y1), g_h); ++y)
        {
            const auto* p = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(l.lpSurface) + y * l.lPitch);
            for (int x = std::max(static_cast<int>(x0), 0); x < std::min(static_cast<int>(x1), g_w); ++x)
            {
                n += ((p[x] ^ color) & 0xFFFFFF) == 0;
            }
        }
        g_target->Unlock(nullptr);
        return n;
    }

    // What the whole screen shows, in a number.
    uint64_t shown()
    {
        DDSURFACEDESC2 l{};
        l.dwSize = sizeof(l);
        uint64_t sum = 14695981039346656037ull;
        if (SUCCEEDED(g_target->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            for (int y = 0; y < g_h; ++y)
            {
                const auto* p = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(l.lpSurface) + y * l.lPitch);
                for (int x = 0; x < g_w; ++x)
                {
                    sum = (sum ^ p[x]) * 1099511628211ull;
                }
            }
            g_target->Unlock(nullptr);
        }
        return sum;
    }
    // ... that are of the large pictures, dimmed.
    int blue()
    {
        DDSURFACEDESC2 l{};
        l.dwSize = sizeof(l);
        int n = 0;
        if (SUCCEEDED(g_target->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            for (int y = 0; y < g_h; ++y)
            {
                const auto* p = static_cast<const uint8_t*>(l.lpSurface) + y * l.lPitch;
                for (int x = 0; x < g_w; ++x, p += 4)
                {
                    n += p[0] > 90 && p[0] > 3 * p[1] && p[0] > 3 * p[2];
                }
            }
            g_target->Unlock(nullptr);
        }
        return n;
    }

    const Zone* zone(Spot spot, int id = 0) { return Panels::Zones::find(spot, id); }
    std::pair<float, float> middle(const Zone* z) { return z ? std::pair{z->x + z->w * 0.5f, z->y + z->h * 0.5f} : std::pair{-100.0f, -100.0f}; }
    void point(Spot spot, int id = 0)
    {
        const auto [x, y] = middle(zone(spot, id));
        pointer(x, y);
    }
    bool clickOn(Spot spot, int id = 0)
    {
        const Zone* const z = zone(spot, id);
        const auto [x, y] = middle(z);
        if (z)
        {
            g_got.clear();
            g_world = 0;
            click(x, y);
            pump();
        }
        return z != nullptr;
    }
    // Where the point (x, y) of the window's layout is on the screen.
    std::pair<float, float> onScreen(W w, float x, float y)
    {
        UiCanvas::Scope ui;
        UiCanvas::Frame frame;
        UiAnchor::frame(window(w), frame);
        const UiCanvas::Placement p = UiCanvas::placement();
        return {p.originX + (frame.x + x) * p.scale, p.originY + (frame.y + y) * p.scale};
    }

    void key(int vk)
    {
        const LPARAM l = 1 | static_cast<LPARAM>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC)) << 16;
        SendMessageA(g_messages, WM_KEYDOWN, static_cast<WPARAM>(vk), l);
        SendMessageA(g_messages, WM_CHAR, static_cast<WPARAM>(std::tolower(vk)), l);        // as TranslateMessage has it: after the key, whoever took that
        SendMessageA(g_messages, WM_KEYUP, static_cast<WPARAM>(vk), l | static_cast<LPARAM>(0xC0000000));
    }

    template <class T> uintptr_t here(T* f) { return reinterpret_cast<uintptr_t>(f); }

    // What stands behind the language: KEY=VALUE after commas.
    std::map<std::string, float> g_with;

    // LANGUAGE,alta=1, for a copy of this program that may have 4 GB (regia.py --alta): whatever is free below 2 GB is taken, in the heaps too. All that is
    // asked for from here on lies above, as it may in a game with 4 GB.
    bool above()
    {
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        constexpr uintptr_t kHalf = 0x80000000u, kStep = 0x10000;
        if (reinterpret_cast<uintptr_t>(info.lpMaximumApplicationAddress) < kHalf)
        {
            return false;
        }
        MEMORY_BASIC_INFORMATION m;
        for (uintptr_t p = kStep; p < kHalf && VirtualQuery(reinterpret_cast<const void*>(p), &m, sizeof(m));)
        {
            const uintptr_t first = (reinterpret_cast<uintptr_t>(m.BaseAddress) + kStep - 1) & ~(kStep - 1), end = reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize;
            if (m.State == MEM_FREE && std::min(end, kHalf) >= first + kStep)
            {
                VirtualAlloc(reinterpret_cast<void*>(first), (std::min(end, kHalf) - first) & ~(kStep - 1), MEM_RESERVE, PAGE_NOACCESS);
            }
            p = end;
        }
        for (size_t bytes = 512u << 10; bytes; bytes = bytes > 1024 ? bytes * 3 / 4 : bytes - 8)
        {
            for (int i = 0, high = 0; i < 200000 && high < 64; ++i)
            {
                void* const block = std::malloc(bytes);
                const bool there = reinterpret_cast<uintptr_t>(block) >= kHalf;
                high = there ? high + 1 : 0;
                if (there)
                {
                    std::free(block);
                }
            }
            bytes = bytes > 1024 ? bytes : bytes & ~size_t(7);
        }
        return true;
    }

    bool build(IDirectDraw7* ddraw, std::string language)
    {
        for (size_t at = language.find(','); at != std::string::npos;)
        {
            const size_t to = language.find(',', at + 1), is = language.find('=', at);
            if (is != std::string::npos)
            {
                g_with[language.substr(at + 1, is - at - 1)] = static_cast<float>(std::atof(language.c_str() + is + 1));
            }
            at = to;
        }
        language = language.substr(0, language.find(','));
        if (g_with.contains("alta"))
        {
            const bool room = above();
            check(room && reinterpret_cast<uintptr_t>(std::make_unique<Fake>().get()) >= 0x80000000u && reinterpret_cast<uintptr_t>(&g_hero) >= 0x80000000u,
                "tutto sopra i 2 GB: i dati del programma a %p", static_cast<void*>(&g_hero));
        }
        Config::ui.scale = g_with.contains("scala") ? g_with["scala"] : 0.0f;
        Config::debug.uiTrace = g_with.contains("traccia");
        Config::ui.anchor = !g_with.contains("ancora") || g_with["ancora"] != 0.0f;
        if (g_with.contains("sposta"))
        {
            Config::ui.inventory = {600, 4096};
            Config::ui.stats = Config::ui.equipment = {3000, 0};
            Config::ui.shops = {300, 500};
        }
        g_places = g_with.contains("posti") ? std::clamp(static_cast<int>(g_with["posti"]), 1, 5) : 2;
        std::vector<Finestre::Lying> lying;
        g_dialog.vtable = reinterpret_cast<const cUI_Control2::Vtable*>(g_dialogTable.slots);
        g_managerAt->dialog = &g_dialog;
        g_hero.from = Finestre::hero(language, lying);
        if (!g_hero.from)
        {
            std::printf("regia: non leggo l'eroe della prova (ANCARIA_PROVA?)\n");
            return false;
        }
        g_hero.now = *g_hero.from->hero();
        g_hero.now.attributePoints = 0;
        if (g_with.contains("classe"))
        {
            // Another class: some of its arts, and a combo of them.
            Panels::Hero& hero = g_hero.now;
            hero.kind = std::clamp(static_cast<int>(g_with["classe"]), 1, 9);
            const auto& rows = Panels::artRows(hero.kind);
            hero.known.clear();
            hero.combos = {};
            const auto learn = [&](int art, int level, int more) { hero.known.push_back({art, level, more, g_hero.from->artRecharge(art, level + more)}); };
            for (size_t i = 0; i < 3; ++i)
            {
                // Of two arts with one disc the Vampiress has the other one by night; a Daemon has both.
                const int other = hero.kind == 7 || hero.kind == 9 ? Panels::otherArt(rows[0][i]) : 0, art = other ? other : rows[0][i], level = static_cast<int>(1 + 4 * i);
                if (hero.kind == 9)
                {
                    learn(rows[0][i], level, static_cast<int>(i));
                }
                learn(art, level, static_cast<int>(i));
                hero.combos[0].steps.push_back({art, level});
            }
            learn(rows[1][0], 2, 0);
            hero.combos[0].recharge = 1.0f;     // charged
            // The Dark Elf's ballistics count in the damage of what he throws.
            if (hero.kind == 4)
            {
                hero.skills.push_back({26, 5});
            }
        }
        for (const Finestre::Lying& l : lying)
        {
            if (l.where == 3)
            {
                continue;
            }
            const Panels::Thing& t = *g_hero.thing(l.id);
            g_lying[l.where == 0 ? static_cast<int>(g_hero.now.id) : l.where == 1 ? 17 : 20].push_back({l.id, l.column, l.row, t.wide, t.high});
        }
        Memoria::build(*g_hero.from, g_hero.now, lying);
        static const int s_calls = Panels::Live::listenToThings();
        check(s_calls == 2, "memoria: il gioco finto disegna gli oggetti da %d posti, e passa da noi", s_calls);
        // Two rows of eight as the elf has them; other pages are full of them.
        const auto& rows = Panels::artRows(g_hero.now.kind);
        const bool full = rows.size() > 2 || std::max(rows[0].size(), rows[1].size()) > 8;
        for (size_t r = 0; r < rows.size(); ++r)
        {
            for (size_t i = 0; i < rows[r].size(); ++i)
            {
                const int place = static_cast<int>(i), row = static_cast<int>(r);
                // What the hero has there now; the Daemon stands there in the first of her shapes.
                const Panels::Hero::Known* const known = g_hero.now.art(rows[r][i]);
                const int art = g_hero.now.kind == 9 && !r && !i ? Panels::otherArt(rows[r][i]) : known ? known->id : rows[r][i];
                g_discs.push_back(full ? Disc{art, 2 + 63 * place, 398 + 78 * row + place % 2 * 12} : Disc{art, kDiscX[i], kDiscY[i] + row * 80});
            }
        }

        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.dwWidth = desc.dwHeight = 8;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000};
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(ddraw->CreateSurface(&desc, &g_white, nullptr)) || FAILED(g_white->Lock(nullptr, &lock, DDLOCK_WAIT, nullptr)))
        {
            std::printf("regia: la texture di prova\n");
            return false;
        }
        for (int r = 0; r < 8; ++r)
        {
            std::memset(static_cast<uint8_t*>(lock.lpSurface) + r * lock.lPitch, 0xFF, 32);
        }
        g_white->Unlock(nullptr);

        const auto fill = [](Table& t, void* draws, void* draws2) {
            std::fill(std::begin(t.slots), std::end(t.slots), reinterpret_cast<void*>(&nothing));
            t.slots[4] = reinterpret_cast<void*>(&receive);
            t.slots[5] = draws;
            t.slots[17] = draws2;
        };
        for (int i = 0; i < kWindows; ++i)
        {
            fill(g_tables[i], reinterpret_cast<void*>(&render), reinterpret_cast<void*>(&render2));
            window(static_cast<W>(i))->vtable = reinterpret_cast<const cUI_Control2::Vtable*>(g_tables[i].slots);
            g_managerAt->windows[i] = window(static_cast<W>(i));
        }
        g_tables[static_cast<int>(W::blacksmith)].locator = &g_smithLocator;
        for (const At& a : kAt)
        {
            cUI_Window2& w = *window(a.window);
            w.x = a.x;
            w.y = a.y;
            w.width = static_cast<int16_t>(a.w);
            w.height = static_cast<int16_t>(a.h);
        }
        fill(g_popupTable, reinterpret_cast<void*>(&renderPopup), reinterpret_cast<void*>(&nothing));
        g_popups[0]->vtable = reinterpret_cast<const cUI_Control2::Vtable*>(g_popupTable.slots);
        fill(g_tabTable, reinterpret_cast<void*>(&nothing), reinterpret_cast<void*>(&nothing));
        g_tabTable.locator = &g_tabLocator;
        g_packTabs.vtable = g_stallTabs.vtable = reinterpret_cast<const cUI_Control2::Vtable*>(g_tabTable.slots);
        g_managerAt->popups = {g_popups, g_popups + 1, g_popups + 1};
        fill(g_linesTable, reinterpret_cast<void*>(&nothing), reinterpret_cast<void*>(&nothing));
        fill(g_dialogTable, reinterpret_cast<void*>(&nothing), reinterpret_cast<void*>(&nothing));
        g_managerAt->textLines()->vtable = reinterpret_cast<const cUI_Control2::Vtable*>(g_linesTable.slots);
        g_managerAt->flags = cUI_Manager::inGame | cUI_Manager::windowsCreated | cUI_Manager::gameUiActive;

        // As high as the game has its buttons: 19, and the plates below their words go on (27 December, on the running game).
        constexpr int kTabAt[6][4] = {{0, 349, 128, 19}, {145, 349, 279, 19}, {441, 349, 126, 19}, {0, 13, 128, 19}, {144, 13, 128, 19}, {288, 13, 181, 19}};
        for (int i = 0; i < 6; ++i)
        {
            cUI_Control2& b = g_buttons[i];
            b.x = kTabAt[i][0];
            b.y = kTabAt[i][1];
            b.width = static_cast<int16_t>(kTabAt[i][2]);
            b.height = static_cast<int16_t>(kTabAt[i][3]);
            (i < 3 ? g_packPages[i] : g_stallPages[i - 3]).button = &b;
        }
        g_packTabs.pages = {g_packPages, g_packPages + 3, g_packPages + 3};
        g_stallTabs.pages = {g_stallPages, g_stallPages + 3, g_stallPages + 3};
        g_tabs.tabControl = &g_packTabs;
        static_cast<cUI_Inventory3*>(window(W::inventory))->tabs = &g_tabs;
        fill(g_panelTable, reinterpret_cast<void*>(&nothing), reinterpret_cast<void*>(&nothing));
        fill(g_pageTable, reinterpret_cast<void*>(&nothing), reinterpret_cast<void*>(&nothing));
        g_panelTable.locator = &g_panelLocator;
        g_pageTable.locator = &g_pageLocator;
        const auto member = [](void* object, size_t at, const void* value) { std::memcpy(static_cast<uint8_t*>(object) + at, &value, sizeof(value)); };
        member(&g_stallPanel, 0, g_panelTable.slots);
        for (int i = 0; i < 3; ++i)
        {
            member(&g_stallWindows[i], 0, g_pageTable.slots);
            member(&g_stallWindows[i], 0x154, Memoria::container(20 + i));
            g_stallPages[i].window = reinterpret_cast<cUI_Control2*>(&g_stallWindows[i]);
        }
        if (g_with.contains("linguette"))
        {
            window(W::merchant)->children = {g_merchantChildren, g_merchantChildren + 1, g_merchantChildren + 1};
        }
        else
        {
            member(window(W::merchant), 0x154, &g_stallPanel);
            member(&g_stallPanel, 0x78, &g_stallTabs);
        }
        for (const auto& [table, locator, object] : {std::tuple{&g_sheetTable, &g_sheetLocator, &g_masterSheet}, {&g_comboTable, &g_comboLocator, &g_masterCombo}, {&g_lottoTable, &g_lottoLocator, &g_masterLotto}})
        {
            fill(*table, reinterpret_cast<void*>(&nothing), reinterpret_cast<void*>(&nothing));
            table->locator = locator;
            member(object, 0, table->slots);
        }
        g_masterTabs.vtable = g_stallTabs.vtable;
        for (int i = 0; i < 2; ++i)
        {
            cUI_Control2& b = g_masterButtons[i];
            b.x = 2 + 144 * i;
            b.y = 5;
            b.width = static_cast<int16_t>(128 + 2 * i);
            b.height = 19;
            g_masterPages[i].button = &b;
            g_masterPages[i].window = reinterpret_cast<cUI_Control2*>(i ? &g_masterLotto : &g_masterCombo);
        }
        g_masterTabs.pages = {g_masterPages, g_masterPages + 2, g_masterPages + 2};
        member(window(W::master), 0x154, &g_masterSheet);
        member(&g_masterSheet, 0x78, &g_masterTabs);

        auto* const bar = static_cast<cUI_Taskbar2*>(window(W::taskbar));
        // Two weapons at 261 and 328, two arts at 640 and 705: more of them go on outwards.
        for (int i = 0; i < 10; ++i)
        {
            const int n = i % 5;
            g_slots[i].x = i < 5 ? 328 - 67 * n : 640 + 65 * n;
            g_slots[i].y = 688;
            g_slots[i].width = g_slots[i].height = 64;
            g_slots[i].flags = n < g_places ? cUI_Control2::visibleFlag : 0;
            (i < 5 ? bar->weaponSlots[n] : bar->artSlots[n]) = &g_slots[i];
        }
        auto* const diary = static_cast<cUI_Diary*>(window(W::questbook));
        diary->currentTab = 0;
        for (int i = 0; i < cUI_Diary::tabCount; ++i)
        {
            cUI_Control2& t = diary->tabs[i];
            t.x = 100 + 72 * i;
            t.y = 28;
            t.width = 62;
            t.height = 40;
            t.parent = diary;
        }
        for (int i = 0; i < 4; ++i)
        {
            cUI_Control2& t = g_books[1].tabs[i];
            t.x = 85;
            t.y = 184 + 80 * i;
            t.width = 56;
            t.height = 64;
            // The page of the blows and that of the spells are there for who knows any.
            const bool knows = std::ranges::any_of(g_hero.now.known, [&](const Panels::Hero::Known& k) { return Panels::isSpell(k.id) == (i == 3); });
            t.flags = i < 2 || knows ? cUI_Control2::visibleFlag : 0;
        }
        diary->books = {g_bookList, g_bookList + 4, g_bookList + 4};

        std::fill(std::begin(g_fontTable), std::end(g_fontTable), reinterpret_cast<void*>(&nothing));
        g_fontTable[6] = reinterpret_cast<void*>(&fontDraw);
        g_fonts = {g_fontList, g_fontList + 1, g_fontList + 1};

        WNDCLASSA c = {};
        c.lpfnWndProc = &messageProc;
        c.hInstance = GetModuleHandleA(nullptr);
        c.lpszClassName = "regia";
        RegisterClassA(&c);
        g_messages = CreateWindowA("regia", "", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, c.hInstance, nullptr);
        Inject::setWindow(g_messages);

        Addr::g_pUiManager.address = here(&g_managerAt);
        Addr::g_pFontManager.address = here(&g_fontsAt);
        Addr::cMouse_instance.address = here(&mouse);
        Addr::getClientCursorPos.address = here(&cursorPos);
        Addr::cUI_Control2_getAbsoluteRect.address = here(&rectOf);
        Addr::cUI_Popup_setText.address = here(&setText);
        Addr::cInventoryEntry_render.address = here(&drawEntry);
        Addr::cEngine_worldMouse.address = here(&worldMouse);
        Addr::cUI_Horse_show.address = here(&showHorse);
        Addr::horseClassText.address = here(&classText);
        Addr::cEventMouseDown_vtable = here(&g_downTable);
        Addr::cEventMouseUp_vtable = here(&g_upTable);
        Patch::begin();
        UiCanvas::install();
        UiWindows::install();
        UiAnchor::install();
        Panels::install();
        Beasts::install();
        Patch::commit();
        UiWindows::sync();
        return true;
    }

    // A thing of a container goes to another cell of it; column < 0: out of it.
    void carry(int container, uint32_t id, int column, int row)
    {
        std::vector<Held>& all = g_lying[container];
        std::erase_if(all, [&](const Held& h) { return h.id == id; });
        if (column >= 0)
        {
            all.push_back({id, column, row, g_hero.thing(id)->wide, g_hero.thing(id)->high});
        }
        Memoria::move(container, id, column, row);
    }

    // Draws until its pictures are there and nothing moves any more.
    void settle()
    {
        for (int i = 0; i < 200; ++i)
        {
            draw();
            if (i > 4 && Panels::painted(Panels::Pass::Under).whole && Panels::painted(Panels::Pass::Over).whole)
            {
                break;
            }
            Sleep(10);
        }
        draw(2);
    }
}

namespace
{
    // LANGUAGE,memoria=1: what they add to the game's 2 GB of addresses once every window, page and card was open, and for a moment while the pictures are read.
    void weighs()
    {
        struct Space { double used = 0.0, own = 0.0, largest = 0.0; };
        const auto space = [] {
            Space s;
            MEMORY_BASIC_INFORMATION m;
            for (uint8_t* p = nullptr; p < reinterpret_cast<uint8_t*>(0x7FFF0000) && VirtualQuery(p, &m, sizeof(m)); p = static_cast<uint8_t*>(m.BaseAddress) + m.RegionSize)
            {
                const double mb = static_cast<double>(m.RegionSize) / 1048576.0;
                s.used += m.State == MEM_FREE ? 0.0 : mb;
                s.own += m.State == MEM_COMMIT && m.Type == MEM_PRIVATE ? mb : 0.0;
                s.largest = m.State == MEM_FREE ? std::max(s.largest, mb) : s.largest;
            }
            return s;
        };
        double most = 0.0;
        const auto walk = [&](int n) {
            for (int i = 0; i < n; ++i)
            {
                show(W::inventory, i % 6 < 4);
                show(W::stats, i % 6 < 4);
                show(W::equipment, i % 6 < 4);
                show(W::merchant, i % 6 == 4);
                show(W::questbook, i % 6 == 5);
                g_packTabs.activePage = static_cast<uint16_t>(i / 6 % 3);
                g_books[1].selectedTab = 1 + i / 6 % 2;
                pointer(static_cast<float>(i * 37 % g_w), static_cast<float>(i * 53 % g_h));
                draw(2);
                most = std::max(most, space().used);
            }
        };
        Config::ui.panels = false;
        walk(600);
        const Space without = space();
        most = 0.0;
        Config::ui.panels = true;
        walk(300);
        settle();
        walk(900);
        const Space with = space();
        std::printf("regia: memoria: senza le finestre %.1f MB di indirizzi (%.1f propri), con %.1f (%.1f propri), al massimo %.1f; libero tutto insieme %.0f, prima %.0f\n", without.used,
            without.own, with.used, with.own, most, with.largest, without.largest);
        check(Panels::Draw::ready() && with.used - without.used < 64.0 && most - without.used < 96.0, "memoria: le finestre ne prendono %.1f MB, leggendo le immagini %.1f",
            with.used - without.used, most - without.used);
    }

    // LANGUAGE,frasi=1: do the explanations of all heroes have room, on the cards and in the book?
    void phrases(int language)
    {
        using namespace Panels;
        struct Room
        {
            const char* where;
            float size, wide;
            size_t lines;
            float least;        // the smallest letters that are used there before the end is cut off
        };
        constexpr Room kArt[] = {{"libro", 32.0f, 442.0f, 4, 26.0f}, {"scheda", 29.0f, 420.0f, 5, 29.0f}}, kTip = {"libro, quando", 28.0f, 580.0f, 3, 22.0f},
                       kSkill = {"libro", 33.0f, 580.0f, 4, 27.0f}, kWord = {"libro, consiglio", 28.0f, 580.0f, 4, 22.0f};
        int all = 0, smaller = 0;
        const auto fits = [&](const std::wstring& s, const Room& r, char kind, int id, int hero)
        {
            ++all;
            const auto lines = [&](float size) { return Draw::wrap(s, kText.at(size), r.wide).size(); };
            float size = r.size;
            for (; size > r.least && lines(size) > r.lines; size -= 1.0f)
            {
            }
            if (size < r.size)
            {
                ++smaller;
                std::printf("frasi: piu' piccola (%.0f invece di %.0f) %c%d.%d %s\n", size, r.size, kind, id, hero, r.where);
            }
            check(lines(size) <= r.lines && !s.empty(), "frasi: %c%d.%d nel posto «%s»: %d righe", kind, id, hero, r.where, static_cast<int>(lines(size)));
        };
        int without = 0;
        for (const int hero : {1, 2, 3, 4, 5, 6, 8, 9})
        {
            for (const auto& row : artRows(hero))
            {
                for (const int id : row)
                {
                    const Lore::Entry* e = Lore::art(language, id);
                    without += !e;
                    if (e)
                    {
                        fits(e->says, kArt[0], 'a', id, hero);
                        fits(e->says, kArt[1], 'a', id, hero);
                        fits(e->tip, kTip, 'a', id, hero);
                        check(!e->helped.empty(), "frasi: a%d senza le abilita' che la migliorano", id);
                    }
                }
            }
            for (int id = 1; id <= 33; ++id)
            {
                if (const Lore::Entry* e = Lore::skill(Live::source(), id, hero))
                {
                    fits(e->says, kSkill, 's', id, hero);
                    if (!e->tip.empty())
                    {
                        fits(e->tip, kWord, 's', id, hero);
                    }
                }
            }
        }
        check(!without && all > 500, "frasi: %d arti senza spiegazione, %d frasi", without, all);
        std::printf("frasi: %d misurate, %d con lettere piu' piccole nel libro\n", all, smaller);
    }
}

namespace
{
    // LANGUAGE,nomi=1: the names below the discs of the arts of all heroes: whole, in two lines at most, and clear of each other.
    void artsNamed()
    {
        using namespace Panels;
        // The names out of the hero's file: it has those of all classes. Of two arts with one disc, once with the first and once with the other.
        for (const bool other : {false, true})
        {
        const auto nameOf = [&](int art) { return g_hero.artName(other && otherArt(art) ? otherArt(art) : art); };
        int all = 0, smallest = 99;
        float closest = 999.0f;
        for (const int hero : {1, 2, 3, 4, 5, 6, 8, 9})
        {
            for (size_t r = 0; r < artRows(hero).size(); ++r)
            {
                float cell = 0.0f;
                const std::vector<Named> said = artNames(nameOf, hero, r, cell);
                for (size_t i = 0; i < said.size(); ++i)
                {
                    ++all;
                    const int art = artRows(hero)[r][i];
                    const Named& n = said[i];
                    check(!n.lines.empty() && n.lines.size() <= 2, "nomi: %d.%d su %d righe", hero, art, static_cast<int>(n.lines.size()));
                    smallest = std::min(smallest, static_cast<int>(n.style.size));
                    // The same in the book: its cells are narrower. (artsPage in book.cpp)
                    const int columns = hero == 3 ? 5 : 4;
                    Named book;
                    book.style = kSmall.at(columns == 4 ? 21.0f : 18.0f, 21.0f);
                    book.lines = named(nameOf(art), book.style, 576.0f / static_cast<float>(columns) - 6.0f, 2);
                    check(!book.lines.empty() && book.lines.size() <= 2 && book.style.size >= 15.0f, "nomi: %d.%d nel libro su %d righe, lettere da %.0f", hero, art, static_cast<int>(book.lines.size()), book.style.size);
                    const auto shortened = [&](const std::vector<std::wstring>& lines)
                    {
                        size_t letters = 0, whole = 0;
                        for (const std::wstring& s : lines)
                        {
                            letters += s.size() - static_cast<size_t>(std::count(s.begin(), s.end(), L' '));
                        }
                        const std::wstring name = nameOf(art);
                        whole = name.size() - static_cast<size_t>(std::count(name.begin(), name.end(), L' '));
                        return letters < whole;
                    };
                    if (n.style.size < 18.0f || shortened(n.lines) || shortened(book.lines))
                    {
                        char text[256] = {};
                        WideCharToMultiByte(CP_UTF8, 0, nameOf(art).c_str(), -1, text, 255, nullptr, nullptr);
                        std::printf("nomi: %d.%d «%s» lettere da %.0f%s%s\n", hero, art, text, n.style.size, shortened(n.lines) ? ", senza parentesi" : "", shortened(book.lines) ? ", nel libro senza parentesi" : "");
                    }
                    for (size_t k = 0; k < n.lines.size(); ++k)
                    {
                        const float wide = Draw::wide(n.lines[k], n.style);
                        check(wide <= cell + 2.0f, "nomi: %d.%d esce dal suo posto di %.0f", hero, art, wide - cell);
                        if (i && k < said[i - 1].lines.size())
                        {
                            const float between = cell - (wide + Draw::wide(said[i - 1].lines[k], said[i - 1].style)) * 0.5f;
                            closest = std::min(closest, between);
                            check(between >= 5.0f, "nomi: %d.%d a %.1f da quello di %d, riga %d", hero, art, between, artRows(hero)[r][i - 1], static_cast<int>(k) + 1);
                        }
                    }
                }
            }
        }
        std::printf("nomi: %d misurati, i due piu' vicini a %.1f, le lettere piu' piccole %d\n", all, closest, smallest);
        }
    }
}

int Regia::test(IDirectDraw7* ddraw, IDirectDrawSurface7* target, DeviceProxy* proxy, int w, int h, const std::string& language, const std::function<void(const char*)>& picture)
{
    g_proxy = proxy;
    g_target = target;
    g_w = w;
    g_h = h;
    if (!build(ddraw, language))
    {
        return 1;
    }
    const int pack = static_cast<int>(g_hero.now.id);
    if (g_with.contains("memoria"))
    {
        show(W::taskbar, true);
        weighs();
        std::printf(g_bad ? "regia: %d SBAGLIATI\n" : "regia: tutto a posto\n", g_bad);
        std::fflush(stdout);
        return g_bad ? 1 : 0;
    }

    // ---- Nothing open ----
    show(W::taskbar, true);
    pointer(10, 10);
    for (int i = 0; i < 400 && !Panels::Draw::ready(); ++i)
    {
        draw();
        Sleep(10);
    }
    draw(3);
    if (g_with.contains("frasi") || g_with.contains("nomi"))
    {
        if (g_with.contains("frasi"))
        {
            phrases(Panels::Live::source().language());
        }
        artsNamed();
        std::printf(g_bad ? "regia: %d SBAGLIATI\n" : "regia: tutto a posto\n", g_bad);
        std::fflush(stdout);
        return g_bad ? 1 : 0;
    }
    check(seen(kBar) > 1000 && seen(kGone) > 100, "chiuse: la barra del gioco c'e' tutta");
    g_world = 0;
    click(static_cast<float>(w) * 0.5f, static_cast<float>(h) * 0.4f);
    check(g_world == 2 && !Panels::covers(w / 2, h / 2), "chiuse: il clic arriva al mondo (%d)", g_world);

    // So many points of the game's windows are seen at least where they stand: fewer with a smaller interface.
    const float fits = std::min(static_cast<float>(w) / 1024.0f, static_cast<float>(h) / 768.0f), share = Config::ui.scale > 0.0f ? std::min(Config::ui.scale / fits, 1.0f) : 1.0f;
    const int plenty = static_cast<int>(100000.0f * share * share);

    // ---- The backpack and the hero's sheet ----
    show(W::inventory, true);
    show(W::stats, true);
    show(W::equipment, true);
    // The game's sheet is listened to while it is drawn, and labels come a few in a frame: the rest is there from the first one on.
    draw();
    picture("primo_fotogramma");
    check(seen(kGone) == 0 && Panels::painted(Panels::Pass::Under).whole && Panels::painted(Panels::Pass::Over).whole, "primo fotogramma: tutto nostro e intero (%d punti del gioco)", seen(kGone));
    settle();
    picture("zaino");
    check(seen(kGone) == 0, "zaino: del gioco restano %d punti da togliere", seen(kGone));
    check(seen(kStays) > 1000, "zaino: restano fori, segni e chiusura (%d punti)", seen(kStays));
    check(read().experience == L"2834" && read().hit == L"75%" && read().weapon == L"30-36" && read().arts == L"56-67" && read().attributePoints == 0,
        "scheda: sentiti «%ls» «%ls» «%ls» «%ls»", c(read().experience), c(read().hit), c(read().weapon), c(read().arts));
    check(Panels::Live::source().foe().texture != nullptr, "scheda: il ritratto dell'ultimo nemico");
    int right = 0;
    for (const Held& held : g_lying[pack])
    {
        const bool there = clickOn(Spot::Thing, static_cast<int>(held.id));
        const bool same = there && g_got.size() == 2 && g_got[0].window == W::inventory && g_got[0].x / 32 >= held.column && g_got[0].x / 32 < held.column + held.wide &&
            (g_got[0].y - 392) / 32 >= held.row && (g_got[0].y - 392) / 32 < held.row + held.high;
        right += same;
    }
    check(right == static_cast<int>(g_lying[pack].size()), "zaino: %d oggetti su %d prendono il clic nella loro casella", right, static_cast<int>(g_lying[pack].size()));
    clickOn(Spot::Filter, 1);
    draw(2);
    check(g_got.empty() && g_world == 0, "mensola: il filtro lo prendiamo noi");
    picture("filtro");
    clickOn(Spot::Filter, 1);
    clickOn(Spot::Sort);
    check(g_got.size() == 2 && g_got[0].window == W::inventory && g_got[0].down && !g_got[1].down && g_got[0].x == 15 && g_got[0].y == 659, "mensola: «ordina» preme la freccia del gioco (%d,%d)",
        g_got.empty() ? 0 : g_got[0].x, g_got.empty() ? 0 : g_got[0].y);
    clickOn(Spot::Search);
    draw();
    check(Panels::typing() && g_got.empty(), "ricerca: ha i tasti");
    for (const int k : {'R', 'U', 'N', 'A'})
    {
        key(k);
    }
    draw(2);
    picture("ricerca");
    key('L');
    check(!window(W::questbook)->visible(), "ricerca: la L non apre il libro");
    key(VK_ESCAPE);
    check(!Panels::typing() && window(W::inventory)->visible(), "ricerca: Esc la chiude, e lo zaino resta");
    key('L');
    check(window(W::questbook)->visible(), "ricerca chiusa: la L apre il libro");
    key('L');
    draw(2);
    key(VK_ESCAPE);
    check(!window(W::inventory)->visible(), "ricerca chiusa: Esc e' di nuovo del gioco");
    draw(2);
    key('I');
    settle();
    check(window(W::inventory)->visible() && seen(kGone) == 0, "riaperto lo zaino: del gioco restano %d punti", seen(kGone));

    // A weapon is held against the one he wields, whichever hand that goes to.
    {
        Panels::Source& source = Panels::Live::source();
        const uint32_t bow = source.wielded();
        int weapons = 0, against = 0, elsewhere = 0;
        for (const Held& held : g_lying[pack])
        {
            const Panels::Thing* const t = source.thing(held.id);
            if (t && t->kind == Panels::Kind::Weapon)
            {
                const Panels::Thing other = *t;
                const Panels::Thing* const rival = source.rival(other);
                ++weapons;
                against += rival && rival->id == bow;
                elsewhere += source.wornAt(source.placeOf(other)) == 0;
            }
        }
        check(bow && weapons && against == weapons, "armi: %d su %d paragonate con quella in mano (%d vanno nell'altra)", against, weapons, elsewhere);
    }

    // An attribute has a card of ours, and what the game writes below its list goes on being heard.
    {
        point(Spot::Attribute, 1);
        settle();
        picture("attributo");
        check(zone(Spot::Card) && seen(kLabel) == 0 && seen(kGone) == 0, "scheda: un attributo ha la sua scheda, senza l'etichetta del gioco");
        check(read().experience == L"2834" && read().hit == L"75%" && read().weapon == L"30-36" && read().arts == L"56-67", "scheda: ... e i numeri sotto l'elenco restano");
    }
    // The rows below it: what the game says of them.
    {
        using Panels::Detail;
        for (const auto& [detail, name] : {std::pair{Detail::Foe, "nemico"}, {Detail::Weapon, "arma"}, {Detail::Resistances, "resistenze"}})
        {
            point(Spot::Detail, static_cast<int>(detail));
            settle();
            picture(name);
            const std::vector<Panels::Line>* const there = g_hero.from->detail(detail);
            const std::vector<Panels::Line>* const said = Panels::Live::source().detail(detail);
            bool same = said && said->size() == there->size();
            for (size_t i = 0; same && i < there->size(); ++i)
            {
                same = (*said)[i].label == (*there)[i].label && (*said)[i].value == (*there)[i].value;
            }
            check(same && zone(Spot::Card) && seen(kLabel) == 0 && seen(kGone) == 0, "scheda: «%s», %d righe del gioco nella nostra scheda", name, said ? static_cast<int>(said->size()) : 0);
        }
        point(Spot::Detail, static_cast<int>(Detail::Arts));
        settle();
        check(!Panels::Live::source().detail(Detail::Arts) && !zone(Spot::Card) && seen(kGone) == 0, "scheda: dove il gioco non dice niente non c'e' nessuna scheda");
        check(read().experience == L"2834" && read().attributePoints == 0 && Panels::Live::source().foe().texture, "scheda: ... e l'elenco e' com'era");
        pointer(10, 10);
        draw(4);
        check(!zone(Spot::Card), "scheda: via il mouse, via la scheda");
    }
    // A question of the game's: nothing of ours takes a click.
    {
        g_dialog.flags |= cUI_Control2::visibleFlag;
        point(Spot::Filter, 2);
        draw(3);
        const uint64_t before = shown();
        clickOn(Spot::Filter, 2);
        draw(3);
        const bool same = shown() == before;
        g_dialog.flags &= ~cUI_Control2::visibleFlag;
        draw(3);
        clickOn(Spot::Filter, 2);
        draw(3);
        const bool then = shown() != before;
        clickOn(Spot::Filter, 2);
        draw(3);
        check(same && then && g_world == 0, "domanda del gioco aperta: il filtro non prende il clic (%d), poi si' (%d)", same, then);
    }

    // The game's menu over them, and a window that is alone on the screen.
    {
        show(W::escapeMenu, true);
        draw(3);
        const uint64_t before = shown();
        clickOn(Spot::Filter, 2);
        draw(3);
        check(shown() == before, "menu di Esc aperto: il filtro non prende il clic");
        show(W::escapeMenu, false);
        for (const W alone : {W::options, W::savegame, W::megamap})
        {
            show(alone, true);
            draw(3);
            const uint64_t with = shown();
            const bool covers = Panels::covers(static_cast<int>(w * 0.1), static_cast<int>(h * 0.7));
            Config::ui.panels = false;
            draw(3);
            check(with == shown() && seen(kGone) > 400000 * share * share && !covers, "finestra %d da sola sullo schermo: come senza le nostre, punto per punto (%d del gioco)", static_cast<int>(alone), seen(kGone));
            Config::ui.panels = true;
            show(alone, false);
        }
        draw(3);
        check(seen(kGone) == 0, "... e poi tornano");
    }

    // Between the windows and on their edges.
    g_got.clear();
    g_world = 0;
    click(static_cast<float>(w) * 0.55f, static_cast<float>(h) * 0.35f);
    check(g_world == 2 && g_got.empty(), "in mezzo: il clic arriva al mondo");
    if (const Zone* const shelf = zone(Spot::Search))
    {
        g_world = 0;
        click(shelf->x + shelf->w + 12.0f, shelf->y + shelf->h * 0.5f);
        check(g_world == 0 && g_got.empty(), "mensola: accanto alla ricerca il clic si ferma (%d, %d)", g_world, static_cast<int>(g_got.size()));
        // ... as far as the game's own window there (the bar) lets it.
        const float wx = shelf->x + shelf->w + 12.0f, wy = shelf->y + shelf->h * 0.5f;
        int walk[2] = {};
        for (int& n : walk)
        {
            Config::ui.panels = &n == walk;
            draw(3);
            g_world = 0;
            press(true, static_cast<float>(w) * 0.55f, static_cast<float>(h) * 0.35f);
            press(false, wx, wy);
            n = g_world;
        }
        Config::ui.panels = true;
        draw(3);
        check(walk[0] == walk[1], "un passo cominciato nel mondo finisce come senza le nostre, anche se il mouse si ferma da noi (%d, %d)", walk[0], walk[1]);
    }

    // ---- The label of a thing gives way to our card, and comes back where there is none ----
    if (!g_lying[pack].empty())
    {
        const Held& held = g_lying[pack].front();
        point(Spot::Thing, static_cast<int>(held.id));
        draw(4);
        picture("scheda_oggetto");
        check(seen(kLabel) == 0, "zaino: la scheda nostra al posto dell'etichetta del gioco (%d punti)", seen(kLabel));
        for (const Held& other : g_lying[pack])
        {
            point(Spot::Thing, static_cast<int>(other.id));
            draw(3);
        }
        check(Memoria::figures() > 0, "zaino: le schede hanno la figura dell'oggetto (%d)", Memoria::figures());
        // How many figures a frame has: one of what lies in the backpack, two if something is worn there, none for a rune of the hero's, whose card is his art's;
        // and none that no window has shown in this frame.
        const auto figures = [&](Spot spot, int id) {
            point(spot, id);
            draw(6);
            const int before = Memoria::figures();
            draw(2);
            return (Memoria::figures() - before) / 2;
        };
        int alone = 0, against = 0, wrong = 0;
        uint32_t held2 = 0;
        for (const Held& other : g_lying[pack])
        {
            const Panels::Thing* const t = Panels::Live::source().thing(other.id);
            const bool two = t && Panels::worn(t->kind) && t->usable && Panels::Live::source().rival(*t);
            const bool rune = t && t->kind == Panels::Kind::Rune && t->usable;
            const int n = figures(Spot::Thing, static_cast<int>(other.id));
            (two ? against : alone) += 1;
            wrong += n != (rune ? 0 : two ? 2 : 1);
            held2 = two ? other.id : held2;
        }
        check(!wrong, "schede: una figura per l'oggetto e una per quello che si ha addosso (%d da sole, %d a confronto, %d sbagliate)", alone, against, wrong);
        if (held2)
        {
            g_wornSeen = false;
            const int n = figures(Spot::Thing, static_cast<int>(held2));
            g_wornSeen = true;
            check(n == 1, "schede: se il gioco non disegna quello che si ha addosso, la sua figura manca e basta (%d)", n);
        }
        if (const uint32_t helmet = g_hero.wornAt(Panels::Place::Head))
        {
            const int n = figures(Spot::Worn, static_cast<int>(Panels::Place::Head));
            check(n == 1, "addosso: la scheda ha la figura di quello che si indossa (%d)", n);
            picture("scheda_addosso");
        }
    }
    {
        const auto [x, y] = onScreen(W::equipment, 784, 432);
        pointer(x, y);
        draw(4);
        check(g_hero.wornAt(Panels::Place::Head) ? seen(kLabel) == 0 : seen(kLabel) > 0, "addosso: l'etichetta del gioco %s", seen(kLabel) ? "c'e'" : "non c'e'");
    }

    // ---- What the hand holds ----
    {
        static int s_thing = 1;
        g_mouse.heldItem = reinterpret_cast<Sacred::cMouseItem*>(&s_thing);
        const auto [x, y] = onScreen(W::inventory, 400, 500);
        pointer(x, y);
        draw(3);
        const float k = UiCanvas::gameScale();
        check(seen(kStays, x - 20 * k, y - 20 * k, x + 20 * k, y + 20 * k) > static_cast<int>(1500 * k * k), "in mano: l'oggetto sta sopra le nostre finestre");
        const auto [sx, sy] = middle(zone(Spot::Search));
        pointer(sx, sy);
        draw(3);
        check(seen(kStays, sx - 20 * k, sy - 20 * k, sx + 20 * k, sy + 20 * k) > static_cast<int>(1500 * k * k), "in mano: ... anche sopra la mensola");
        const auto [cx, cy] = onScreen(W::inventory, 500, 420);
        pointer(cx, cy);
        draw(3);
        picture("in_mano");
        check(seen(0xFF00C0FF) > 10, "in mano: si vede dove puo' andare (%d punti)", seen(0xFF00C0FF));
        g_mouse.heldItem = nullptr;
        draw(4);
    }

    // ---- Points ----
    {
        // He rises a level, with the game's list on the skills: how many points there are for the attributes only the page of those says.
        Panels::Hero& hero = g_hero.now;
        const Panels::Hero before = hero;
        auto* const bar = static_cast<cUI_Taskbar2*>(window(W::taskbar));
        pointer(10, 10);
        g_skills = true;
        draw(3);
        ++hero.level;
        hero.attributePoints = 2;
        hero.skillPoints = 3;
        hero.newSkills = 1;
        g_hero.changed = true;
        bar->levelUpButton.flags |= 0x400000;
        draw(60);
        check(!g_skills && read().attributePoints == 2, "punti: l'elenco del gioco torna sugli attributi, sentiti %d", read().attributePoints);
        const int first = hero.skills.empty() ? 0 : hero.skills.back().id, level = hero.skill(first);
        const bool there = clickOn(Spot::SkillPoint, first);
        draw(60);
        check(there && hero.skill(first) == level + 1 && hero.skillPoints == 2, "punti: abilita' %d da %d a %d, ne restano %d", first, level, hero.skill(first), hero.skillPoints);
        clickOn(Spot::SkillPoint, first);
        draw(60);
        check(hero.skill(first) == level + 2, "punti: un altro, a %d", hero.skill(first));
        check(g_skills && !(bar->levelUpButton.flags & 0x400000) && read().attributePoints == 2 && zone(Spot::AttributePoint, 2), "punti: quelli degli attributi restano (%d)", read().attributePoints);
        // The mouse on an attribute: the card is ours, and the game's list stays as it is.
        point(Spot::Attribute, 1);
        draw(30);
        check(g_skills && zone(Spot::Card), "punti: col puntatore su un attributo c'e' la sua scheda, e l'elenco del gioco non si muove");
        // The game's sheet says what is left of them; so does ours.
        const int strength = hero.attributes[2];
        const bool plus = clickOn(Spot::AttributePoint, 2);
        draw(60);
        check(plus && hero.attributes[2] == strength + 1 && hero.attributePoints == 1, "punti: attributo da %d a %d, ne resta %d", strength, hero.attributes[2], hero.attributePoints);
        picture("punti");
        const size_t skills = hero.skills.size();
        clickOn(Spot::NewSkill);
        draw(60);
        check(seen(kGone) > 5000 && g_skills && g_picking, "abilita' nuova: la finestra del gioco e' tornata, con l'elenco dei nomi, e resta");
        {
            const auto [x, y] = onScreen(W::stats, 784, 58);
            click(x, y);
            draw(30);
            check(!g_picking && seen(kGone) == 0 && zone(Spot::NewSkill), "abilita' nuova: un clic sul titolo la chiude, e torna la nostra");
        }
        // The game's list was left open, and ours is asked for a point.
        g_picking = true;
        const int points = hero.skillPoints = 1;
        g_hero.changed = true;
        draw(3);
        clickOn(Spot::SkillPoint, first);
        draw(60);
        check(!g_picking && hero.skill(first) == level + 3 && hero.skillPoints == points - 1, "punti: anche con l'elenco del gioco rimasto aperto (%d)", hero.skill(first));
        clickOn(Spot::NewSkill);
        draw(60);
        const std::vector<int> picks = pickable();
        const size_t one = picks.size() / 2;
        check(std::all_of(picks.begin(), picks.end(), [](int id) { return zone(Spot::Pick, id) != nullptr; }), "abilita' nuova: i %d nomi sono riconosciuti", static_cast<int>(picks.size()));
        point(Spot::Pick, picks[one]);
        draw(4);
        picture("abilita_nuova");
        check(seen(kLabel) == 0 && seen(kChosen) > 100, "abilita' nuova: la scheda nostra al posto dell'etichetta del gioco (%d, %d)", seen(kLabel), seen(kChosen));
        const auto [x, y] = onScreen(W::stats, 896, 80.0f + 19.0f * static_cast<float>(one));
        click(x, y);
        draw(4);
        check(hero.skills.size() == skills + 1 && hero.skills.back().id == picks[one] && seen(kGone) == 0, "abilita' nuova: scelta quella (%d), e torna la nostra", hero.skills.back().id);
        // As he was: the game's labels of his arts count these in, and those of the test are written down.
        hero.attributePoints = 0;
        hero.level = before.level;
        hero.attributes = before.attributes;
        hero.skills = before.skills;
        g_hero.changed = true;
        pointer(10, 10);
        draw(30);
        check(read().attributePoints == 0, "punti: finiti");
    }

    // ---- The arts ----
    g_bad += Memoria::compareArts();
    clickOn(Spot::Tab, 1);
    check(g_packTabs.activePage == 1, "linguetta delle arti");
    pointer(10, 10);
    settle();
    draw(140);
    picture("arti");
    check(seen(kGone) == 0, "arti: del gioco restano %d punti da togliere", seen(kGone));
    check(blue() > 0.02 * h * h, "arti: l'albero resta, sotto un velo (%d punti)", blue());
    right = 0;
    int moved = 0;
    for (const Disc& disc : g_discs)
    {
        const Zone* const z = zone(Spot::Art, Panels::pageArt(disc.art));
        const auto [x, y] = middle(z);
        g_got.clear();
        g_world = 0;
        press(true, x, y);
        right += z && g_got.size() == 1 && g_got[0].window == W::inventory && std::abs(g_got[0].x - disc.x - 32) <= 1 && std::abs(g_got[0].y - disc.y - 32) <= 1 && g_hand == disc.art;
        // Carried away and let go in the world, as far as the engine shows what is in the hand: 1024 by 768 points of the window's.
        draw(3);
        const float tx = std::min(static_cast<float>(w) * 0.55f, Config::ui.scale > 0.0f ? 900.0f * Config::ui.scale : 1e6f), ty = std::max(static_cast<float>(h) * 0.35f, Config::ui.scale > 0.0f ? static_cast<float>(h) - 700.0f * Config::ui.scale : 0.0f);
        pointer(tx, ty);
        draw(2);
        moved += seen(kStays, tx - 20, ty - 20, tx + 20, ty + 20) > 1200;
        if (&disc == &g_discs[3])
        {
            picture("arte_in_mano");
        }
        press(false, tx, ty);
        draw(4);
    }
    check(right == static_cast<int>(g_discs.size()), "arti: %d dischi su %d si prendono dove li ha il gioco", right, static_cast<int>(g_discs.size()));
    check(moved == static_cast<int>(g_discs.size()), "arti: %d in mano seguono il mouse", moved);
    if (!g_discs.empty())
    {
        const Disc& disc = g_discs[3];
        point(Spot::Art, Panels::pageArt(disc.art));
        draw(6);
        picture("scheda_arte");
        check(Panels::Live::heardArt(disc.art) && seen(kLabel) == 0, "arti: i numeri del gioco sentiti, la sua etichetta no");
        // Let go on the page: it goes back.
        const auto [x, y] = middle(zone(Spot::Art, Panels::pageArt(disc.art)));
        press(true, x, y);
        draw(3);
        g_got.clear();
        const auto [px, py] = onScreen(W::inventory, 320, 632);
        press(false, px, py);
        check(!g_hand && !g_got.empty() && g_got[0].window == W::inventory, "arti: lasciata sulla pagina");
        draw(4);
    }

    // ---- The combos ----
    clickOn(Spot::Tab, 2);
    pointer(10, 10);
    settle();
    picture("combo");
    check(g_packTabs.activePage == 2 && seen(kGone) == 0, "combo: del gioco restano %d punti da togliere", seen(kGone));
    right = 0;
    for (int i = 0; i < 4; ++i)
    {
        const int cx = i % 2 ? 320 : 32, cy = i / 2 ? 528 : 420;
        const bool there = clickOn(Spot::Combo, i);
        right += there && g_got.size() == 2 && g_got[0].window == W::inventory && g_got[0].x >= cx && g_got[0].x < cx + 64 && g_got[0].y >= cy && g_got[0].y < cy + 64;
    }
    check(right == 4, "combo: %d segni su 4 si prendono dove li ha il gioco", right);
    // How long it takes, and what of that is still to come.
    if (Panels::Hero::Combo& first = g_hero.now.combos[0]; !first.steps.empty())
    {
        const float before = std::exchange(first.left, 4.5f);
        Memoria::write(g_hero.now);
        settle();
        picture("combo_si_ricarica");
        const Panels::Hero* const read = Panels::Live::source().hero();
        float needs = 1.0f;
        for (const auto& step : first.steps)
        {
            needs += g_hero.from->artRecharge(step.art, step.level, nullptr);
        }
        const float whole = read ? read->combos[0].recharge : 0.0f, left = read ? read->combos[0].left : 0.0f;
        check(read && std::abs(whole - needs / read->artPace) < 0.05f && left == 5.0f, "combo: si ricarica in %.1f secondi, ne mancano %.0f", whole, left);
        first.left = 0.0f;
        Memoria::write(g_hero.now);
        settle();
        const Panels::Hero* const again = Panels::Live::source().hero();
        check(again && again->combos[0].left == 0.0f && again->combos[0].recharge > 0.0f, "combo: poi e' pronta");
        first.left = before;
        Memoria::write(g_hero.now);
        settle();
    }
    // An art of a combo has its card, which leads into the book.
    if (const auto& steps = g_hero.now.combos[0].steps; !steps.empty())
    {
        point(Spot::Art, steps[0].art | 1 << 16);
        draw(4);
        picture("combo_scheda");
        check(zone(Spot::BookArt, steps[0].art) != nullptr, "combo: la scheda di un'arte porta al libro");
    }
    clickOn(Spot::Tab, 0);
    settle();

    // ---- Out of a card into the book, and in it ----
    {
        const int skill = g_hero.now.skills.front().id;
        point(Spot::Skill, skill);
        draw(4);
        picture("scheda_abilita");
        const bool link = clickOn(Spot::BookSkill, skill);
        for (int i = 0; i < 120; ++i)
        {
            draw();
            pump();
        }
        auto* const diary = static_cast<cUI_Diary*>(window(W::questbook));
        check(link && diary->visible() && diary->currentTab == 1 && g_books[1].selectedTab == 1, "libro: aperto dalla scheda (%d %d %d %d)", link, diary->visible(), diary->currentTab,
            g_books[1].selectedTab);
        pointer(10, 10);
        settle();
        picture("libro");
        check(seen(kGone) == 0 && seen(kStays) > 100, "libro: del gioco restano %d punti da togliere", seen(kGone));
        // The binding is seen around our pages and between them, not on them.
        const auto [bx, by] = onScreen(W::questbook, 128, 128);
        const auto [ex, ey] = onScreen(W::questbook, 896, 640);
        const float binding = static_cast<float>(seen(kBinding)) / ((ex - bx) * (ey - by));
        check(binding > 0.05f && binding < 0.35f, "libro: la copertina del gioco sta sotto le pagine (%.0f%% del libro)", binding * 100.0f);
        const Zone* const next = zone(Spot::BookNext);
        check(clickOn(Spot::BookNext) && g_got.empty() && g_world == 0, "libro: la pagina la giriamo noi (%s)", next ? "c'e'" : "manca");
        draw(2);
        // The tabs above and the bookmarks are the game's own, as many as he has.
        const auto left = [&](float x0, float y0, float x1, float y1) {
            const auto [ax, ay] = onScreen(W::questbook, x0, y0);
            const auto [zx, zy] = onScreen(W::questbook, x1, y1);
            return static_cast<float>(seen(kMark, ax, ay, zx, zy)) / ((zx - ax) * (zy - ay));
        };
        int marks = 0, tabs = 0;
        for (int i = 0; i < 4; ++i)
        {
            const float y = 184.0f + 80.0f * static_cast<float>(i), mark = left(88, y + 3, 122, y + 61), x = 164.0f + 72.0f * static_cast<float>(i);
            marks += g_books[1].tabs[i].visible() ? mark > 0.95f : mark < 0.01f;
            tabs += left(x + 3, 75, x + 61, 124) > 0.95f;
        }
        check(marks == 4 && tabs == 4, "libro: del gioco restano le linguette (%d su 4) e i suoi segnalibri (%d posti giusti su 4)", tabs, marks);
        // A page for the blows and one for the spells; the arts of a kind he knows none of stand with the others.
        const bool both = g_books[1].tabs[2].visible() && g_books[1].tabs[3].visible();
        for (const int mark : {2, 3})
        {
            if (!g_books[1].tabs[mark].visible())
            {
                continue;
            }
            const auto [mx, my] = onScreen(W::questbook, 113, 184.0f + 80.0f * static_cast<float>(mark) + 32.0f);
            click(mx, my);
            settle();
            picture(mark == 2 ? "libro_arti" : "libro_magia");
            check(g_books[1].selectedTab == mark && seen(kGone) == 0, "libro: il segnalibro lo prende il gioco (%d)", g_books[1].selectedTab);
            int shown = 0, wrong = 0, last = 0;
            for (const auto& row : Panels::artRows(g_hero.now.kind))
            {
                for (const int art : row)
                {
                    const bool there = zone(Spot::Art, art) != nullptr;
                    shown += there;
                    wrong += there != (!both || Panels::isSpell(art) == (mark == 3));
                    last = there ? art : last;
                }
            }
            check(shown && !wrong, "libro: segnalibro %d, %d arti sulla pagina, %d fuori posto", mark, shown, wrong);
            clickOn(Spot::Art, last);
            draw(2);
            check(g_got.empty() && !g_hand, "libro: un'arte vi si apre, non si prende in mano");
            for (int i = 0; i < shown; ++i)
            {
                clickOn(Spot::BookNext);
                draw(2);
            }
            check(g_books[1].selectedTab == mark && g_got.empty() && zone(Spot::BookNext), "libro: girate tutte le arti della pagina, il segnalibro resta (%d)", g_books[1].selectedTab);
        }
        const auto [tx, ty] = onScreen(W::questbook, 64 + 100 + 31, 64 + 28 + 20);
        click(tx, ty);
        draw(3);
        check(static_cast<cUI_Diary*>(window(W::questbook))->currentTab == 0 && seen(kGone) > 1000, "libro: gli altri capitoli restano del gioco");
        key('L');
        settle();
        check(!window(W::questbook)->visible() && seen(kGone) == 0, "libro: chiuso");
        // With our page open last, and the other windows still there: what was under it has its clicks again, in the frame after.
        key('L');
        diary->currentTab = 1;
        g_books[1].selectedTab = 1;
        settle();
        const auto [cx, cy] = onScreen(W::questbook, 640, 250);
        const bool covered = Panels::covers(static_cast<int>(cx), static_cast<int>(cy));
        key('L');
        draw();
        const bool gone = !zone(Spot::BookNext) && !Panels::covers(static_cast<int>(cx), static_cast<int>(cy));
        g_world = 0;
        click(cx, cy);
        check(covered && gone && g_world == 2, "libro: chiuso lui, dov'era si clicca quello che c'e' sotto (%d %d %d)", covered, gone, g_world);

        // Out of the card of an art onto its page, whichever that is on.
        clickOn(Spot::Tab, 1);
        settle();
        for (const bool spell : {false, true})
        {
            const auto disc = std::ranges::find_if(g_discs, [&](const Disc& d) { return Panels::isSpell(d.art) == spell; });
            if (disc == g_discs.end())
            {
                continue;
            }
            const int art = Panels::pageArt(disc->art), mark = g_books[1].tabs[spell ? 3 : 2].visible() ? (spell ? 3 : 2) : spell ? 2 : 3;
            point(Spot::Art, art);
            draw(6);
            picture(spell ? "scheda_incantesimo" : "scheda_colpo");
            const bool led = clickOn(Spot::BookArt, art);
            for (int i = 0; i < 150; ++i)
            {
                draw();
                pump();
            }
            check(led && diary->visible() && diary->currentTab == 1 && g_books[1].selectedTab == mark && zone(Spot::Art, art), "libro: la scheda di %d porta alla sua pagina (%d, segnalibro %d e non %d)", art,
                led, g_books[1].selectedTab, mark);
            pointer(10, 10);
            key('L');
            settle();
        }
        clickOn(Spot::Tab, 0);
        settle();
    }

    // ---- A new game: the hero's name has the number that the one before had ----
    {
        const std::wstring before = std::exchange(g_hero.now.name, L"Chi viene dopo");
        Memoria::write(g_hero.now);
        settle();
        picture("altro_nome");
        const Panels::Hero* const now = Panels::Live::source().hero();
        check(now && now->name == g_hero.now.name, "scheda: il nome e' quello di chi c'e' adesso (%ls)", now ? now->name.c_str() : L"");
        g_hero.now.name = before;
        Memoria::write(g_hero.now);
        settle();
    }

    // ---- The book before the backpack: the game has no models of the runes in it yet ----
    {
        std::vector<uint32_t> runes, types;
        const bool both = g_books[1].tabs[2].visible() && g_books[1].tabs[3].visible();
        for (const Held& held : g_lying[pack])
        {
            // Those of the bench are the Wood Elf's: for another class only what is on its page counts, the one of the blows.
            if (const Panels::Thing* const t = g_hero.thing(held.id); t->kind == Panels::Kind::Rune && t->usable && !(both && Panels::isSpell(t->art)) && std::ranges::any_of(Panels::artRows(g_hero.now.kind),
                [&](const auto& row) { return std::find(row.begin(), row.end(), Panels::pageArt(t->art)) != row.end(); }))
            {
                runes.push_back(held.id);
                if (std::find(types.begin(), types.end(), t->type) == types.end())
                {
                    types.push_back(t->type);
                }
            }
        }
        const auto windows = [](bool on) {
            for (const W one : {W::inventory, W::stats, W::equipment})
            {
                show(one, on);
            }
        };
        windows(false);
        draw(4);
        for (const uint32_t id : runes)
        {
            Memoria::undraw(id, true);
        }
        check(Memoria::modelsGot() == 0, "rune: dove il gioco ha le figure non se ne caricano altre (%d)", Memoria::modelsGot());
        const int kinds = static_cast<int>(types.size());
        const auto opened = [&](bool on) {
            key('L');
            if (on)
            {
                static_cast<cUI_Diary*>(window(W::questbook))->currentTab = 1;
                g_books[1].selectedTab = 2;
            }
            settle();
            draw(on ? kinds : 1);
        };
        const int drawn = Memoria::figures();
        opened(true);
        check(Memoria::modelsGot() == kinds && Memoria::modelsOut() == kinds && (runes.empty() || Memoria::figures() > drawn), "rune: col libro aperto prima dello zaino %d figure per %d tipi, %d disegnate",
            Memoria::modelsGot(), kinds, Memoria::figures() - drawn);
        opened(false);
        check(Memoria::modelsOut() == 0, "rune: chiuso il libro, le figure sono tornate al gioco (%d no)", Memoria::modelsOut());
        // As long as this no frame of a game takes: it may be another one by now, and what was got in the last isn't touched any more.
        opened(true);
        Sleep(400);
        draw(2 + kinds);
        check(Memoria::modelsGot() == kinds * 3 && Memoria::modelsOut() == kinds * 2, "rune: dopo una pausa lunga le figure si chiedono da capo (%d, fuori %d)", Memoria::modelsGot(), Memoria::modelsOut());
        opened(false);
        check(Memoria::modelsOut() == kinds, "rune: ... e tornano solo quelle nuove (%d no)", Memoria::modelsOut());
        opened(true);
        picture("libro_rune");
        opened(false);
        for (const uint32_t id : runes)
        {
            Memoria::undraw(id, false);
        }
        windows(true);
        settle();
    }

    // ---- The merchant and the chest ----
    for (const auto& [one, container, top] : {std::tuple{W::merchant, 20, 52}, {W::chest, 17, 20}})
    {
        const char* const name = one == W::merchant ? "mercante" : "baule";
        show(one, true);
        pointer(10, static_cast<float>(h) * 0.6f);
        settle();
        picture(name);
        check(seen(kGone) == 0, "%s: del gioco restano %d punti da togliere", name, seen(kGone));
        right = 0;
        for (const Held& held : g_lying[container])
        {
            const bool there = clickOn(Spot::Thing, static_cast<int>(held.id));
            right += there && g_got.size() == 2 && g_got[0].window == one && g_got[0].x / 32 >= held.column && g_got[0].x / 32 < held.column + held.wide &&
                (g_got[0].y - top) / 32 >= held.row && (g_got[0].y - top) / 32 < held.row + held.high;
        }
        check(right == static_cast<int>(g_lying[container].size()), "%s: %d oggetti su %d prendono il clic nella loro casella", name, right, static_cast<int>(g_lying[container].size()));
        if (one == W::merchant)
        {
            // The whole plate of a tab takes the click, its first line and its last: at the merchant's and of the backpack below him.
            for (const bool below : {false, true})
            {
                cUI_TabControl& tabs = below ? g_packTabs : g_stallTabs;
                int good = 0, asked = 0;
                for (const float part : {0.04f, 0.5f, 0.96f})
                {
                    for (const int i : {1, 2, 0})
                    {
                        std::vector<Zone> all;
                        Panels::zones(all, true);
                        const auto z = std::find_if(all.begin(), all.end(), [&](const Zone& a) { return a.spot == Spot::Tab && a.id == i && (a.top > 600.0f) == below; });
                        ++asked;
                        if (z != all.end())
                        {
                            click(z->x + z->w * (0.1f + part * 0.8f), z->y + z->h * part);
                            pump();
                            good += tabs.activePage == i;
                            draw(3);
                        }
                    }
                }
                check(good == asked, "%s: %d clic su %d prendono la linguetta, dal primo all'ultimo rigo della sua placca", below ? "zaino" : "mercante", good, asked);
            }
            // With a thing in the hand: where it may go is seen here too, and still nothing of the game's own cells.
            static int s_thing = 1;
            g_mouse.heldItem = reinterpret_cast<Sacred::cMouseItem*>(&s_thing);
            const auto [x, y] = onScreen(W::merchant, 400, 318);
            pointer(x, y);
            draw(4);
            check(seen(0xFF00C0FF) > 10 && seen(kGone) == 0, "mercante: con una cosa in mano si vede dove va (%d punti), e del gioco ne restano %d da togliere", seen(0xFF00C0FF), seen(kGone));
            g_mouse.heldItem = nullptr;
            draw(3);
        }
        show(one, false);
        draw(3);
    }

    // ---- The smith ----
    {
        using Sorts = Panels::Sort;
        struct Found
        {
            int container = 0;
            Held held;
        };
        // The one with the most sockets, in the backpack or in the chest.
        const auto of = [&](Sorts sort) {
            Found best;
            for (const int container : {pack, 17})
            {
                for (const Held& t : g_lying[container])
                {
                    if (Panels::sortOf(g_hero.thing(t.id)->kind) == sort && (!best.held.id || g_hero.thing(t.id)->socketCount() > g_hero.thing(best.held.id)->socketCount()))
                    {
                        best = {container, t};
                    }
                }
            }
            return best;
        };
        // In English its text goes on: "Improve Weapon: Level 1".
        const auto nameOf = [](uint32_t type) {
            const std::wstring& name = g_hero.from->word(type);
            return name.substr(0, name.find(L':'));
        };
        show(W::blacksmith, true);
        pointer(10, static_cast<float>(h) * 0.6f);
        int labelled = 0;
        for (int i = 0; i < 12; ++i)
        {
            draw();
            labelled += seen(kLabel);
        }
        settle();
        picture("fabbro");
        check(labelled == 0 && Panels::Live::source().work(0) && Panels::Live::source().work(1) && Panels::Live::source().work(2) && Panels::Live::source().workDisc(0).texture,
            "fabbro: appena aperto si sa che cosa fanno i tre bottoni, e nessuna etichetta compare (%d punti)", labelled);
        const Panels::Thing* const first = Panels::Live::source().work(0);
        check(first && first->lines.size() == 2 && first->lines[0].value == L"6, +12%" && first->lines[1].value == L"+5%" && !first->sort.empty(), "fabbro: quello che un'arte aggiunge, col «+12%% a Attacco» del gioco («%ls %ls», «%ls»)",
            first && !first->lines.empty() ? c(first->lines[0].label) : L"", first && !first->lines.empty() ? c(first->lines[0].value) : L"", first ? c(first->sort) : L"");
        check(seen(kGone) == 0, "fabbro: del gioco restano %d punti da togliere", seen(kGone));
        check(first && first->name == nameOf(8000) && Panels::Live::source().work(2), "fabbro: i tre bottoni hanno il loro nome («%ls»)", first ? c(first->name) : L"");
        point(Spot::Bay, 0);
        draw(4);
        check(seen(kLabel) == 0, "fabbro: sul posto vuoto parla solo la nostra finestra");
        // Armour he has on, if none lies in the backpack.
        int from = -1;
        for (int i = 0; i < 16 && !of(Sorts::Armor).held.id && from < 0; ++i)
        {
            const uint32_t worn = g_hero.wornAt(static_cast<Panels::Place>(i));
            from = worn && Panels::sortOf(g_hero.thing(worn)->kind) == Sorts::Armor ? i : -1;
        }
        for (const auto& [container, held] : {of(Sorts::Weapons), from < 0 ? of(Sorts::Armor) : Found{0, Held{g_hero.wornAt(static_cast<Panels::Place>(from))}}})
        {
            check(held.id != 0, "fabbro: c'e' un oggetto da dargli");
            if (!held.id)
            {
                continue;
            }
            const bool armour = Panels::sortOf(g_hero.thing(held.id)->kind) == Sorts::Armor, worn = armour && from >= 0;
            const char* const name = armour ? "fabbro_armatura" : "fabbro_arma";
            worn ? Memoria::wear(static_cast<Panels::Place>(from), 0) : carry(container, held.id, -1, 0);
            carry(Memoria::kBench, held.id, 0, 0);
            pointer(10, static_cast<float>(h) * 0.6f);
            settle();
            picture(name);
            const int sockets = g_hero.thing(held.id)->socketCount();
            const auto [sx, sy] = onScreen(W::blacksmith, 16, 232);
            const auto [ex, ey] = onScreen(W::blacksmith, static_cast<float>(16 + 88 * std::max(sockets, 1)), 296);
            check(sockets > 0 && seen(kGone) == 0 && seen(kStays, sx, sy, ex, ey) > 500, "%s: del gioco restano gli anelli dei suoi %d fori (%d punti), e niente di quello che va tolto (%d)", name, sockets,
                seen(kStays, sx, sy, ex, ey), seen(kGone));
            const Panels::Thing* const work = Panels::Live::source().work(0);
            check(work && work->name == nameOf(armour ? 8010 : 8000), "%s: i bottoni fanno quello che serve a lui («%ls»)", name, work ? c(work->name) : L"");
            check(zone(Spot::Bay, sockets) && !zone(Spot::Bay, sockets + 1) && std::abs(zone(Spot::Bay, 1)->x - sx) < 3.0f && std::abs(zone(Spot::Bay, 1)->y - sy) < 3.0f, "%s: ogni foro ha il suo posto", name);
            point(Spot::Bay, 1);
            draw(4);
            check(seen(kLabel) == 0 && !zone(Spot::Card), "%s: su un foro vuoto parla la riga in fondo alla nostra finestra", name);
            point(Spot::Make);
            draw(4);
            check(seen(kLabel) == 0 && zone(Spot::Card), "%s: sul martello la nostra scheda, ancora senza prezzo", name);
            // Two arts and a rune in the sockets, as far as there are any: our list and his price, what the game writes about them is gone.
            const auto rows = [](int id) { return Panels::Zones::all(Spot::Bay, id).size(); };
            const auto runes = std::find_if(g_lying[pack].begin(), g_lying[pack].end(), [](const Held& t) { return g_hero.thing(t.id)->kind == Panels::Kind::Rune; });
            const Held spare = runes == g_lying[pack].end() ? Held{} : *runes;
            const int before = sockets < 3 || !spare.id ? std::min(sockets, 2) : 3;
            for (int i = 0; i < before; ++i)
            {
                i < 2 ? forge(i, Memoria::kForged + 1 + i, Memoria::kForgedTypes[1 + i]) : forge(i, spare.id, g_hero.thing(spare.id)->type);
            }
            if (before == 3)
            {
                carry(pack, spare.id, -1, 0);
            }
            g_asks = 3220;
            pointer(10, static_cast<float>(h) * 0.6f);
            settle();
            picture((std::string(name) + "_arti").c_str());
            const auto [ax, ay] = onScreen(W::blacksmith, 424, 292);
            const auto [bx, by] = onScreen(W::blacksmith, 500, 316);
            check(seen(kGone) == 0 && rows(1) == 2 && rows(before) == 2 && (before == sockets || rows(before + 1) == 1), "%s: quello che sta nei %d fori lo dice il nostro elenco, e le righe del gioco non si vedono (%d punti)", name,
                before, seen(kGone));
            check(seen(kStays, ax, ay, bx, by) > 50, "%s: il prezzo del gioco resta sotto il martello", name);
            point(Spot::Bay, 1);
            settle();
            picture((std::string(name) + "_nel_foro").c_str());
            check(seen(kLabel) == 0 && !zone(Spot::Card), "%s: su un foro con un'arte e' segnata la sua riga, senza etichetta", name);
            if (before == 3)
            {
                point(Spot::Bay, 3);
                settle();
                picture((std::string(name) + "_runa").c_str());
                check(seen(kLabel) == 0 && zone(Spot::Card), "%s: su un foro con una runa c'e' la sua scheda", name);
            }
            point(Spot::Make);
            settle();
            picture((std::string(name) + "_martello").c_str());
            check(seen(kLabel) == 0 && zone(Spot::Card), "%s: sul martello la nostra scheda, col prezzo", name);
            // One of them isn't known: all the game has to say of them stays.
            g_unknown = true;
            forge(0, 0, 5774);
            pointer(10, static_cast<float>(h) * 0.6f);
            draw(4);
            const auto [ux, uy] = onScreen(W::blacksmith, 124, 58);
            const auto [vx, vy] = onScreen(W::blacksmith, 330, 180);
            check(seen(kStays, ux, uy, vx, vy) > 2000 && rows(1) == 1, "%s: se una cosa nei fori non si conosce, restano le righe del gioco (%d punti)", name, seen(kStays, ux, uy, vx, vy));
            point(Spot::Bay, 1);
            draw(4);
            check(seen(kLabel) > 0, "%s: ... e la sua etichetta", name);
            g_unknown = false;
            g_asks = -1;
            for (int i = 0; i < 4; ++i)
            {
                forge(i);
            }
            if (before == 3)
            {
                carry(pack, spare.id, spare.column, spare.row);
            }
            point(Spot::Bay, 0);
            settle();
            picture((std::string(name) + "_scheda").c_str());
            check(Panels::Live::source().thing(held.id) && seen(kLabel) == 0 && zone(Spot::Card), "%s: la sua scheda, al posto dell'etichetta", name);
            point(Spot::Work, 1);
            settle();
            picture((std::string(name) + "_opera").c_str());
            check(seen(kLabel) == 0 && zone(Spot::Card), "%s: la scheda di un bottone, al posto dell'etichetta", name);
            const auto lands = [&](Spot spot, int id, float x, float y) {
                return clickOn(spot, id) && g_got.size() == 2 && g_got[0].window == W::blacksmith && std::abs(static_cast<float>(g_got[0].x) - x) < 3.0f && std::abs(static_cast<float>(g_got[0].y) - y) < 3.0f && !g_world;
            };
            check(lands(Spot::Bay, 0, 64, 144) && lands(Spot::Work, 0, 542, 222) && lands(Spot::Work, 1, 606, 222) && lands(Spot::Work, 2, 574, 286), "%s: i clic arrivano al posto e ai bottoni", name);
            carry(Memoria::kBench, held.id, -1, 0);
            worn ? Memoria::wear(static_cast<Panels::Place>(from), held.id) : carry(container, held.id, held.column, held.row);
        }
        // Without the place that is his alone, his window stays the game's.
        show(W::blacksmith, false);
        draw(3);
        uint16_t kept[2][2];
        for (int i = 0; i < 2; ++i)
        {
            uint8_t* const at = static_cast<uint8_t*>(Memoria::container(Memoria::kBench + i)) + 0x115C;
            std::memcpy(kept[i], at, sizeof(kept[i]));
            std::memset(at, 0, sizeof(kept[i]));
        }
        show(W::blacksmith, true);
        draw(4);
        check(seen(kGone) > plenty / 2, "fabbro: se il suo posto non si trova, resta la finestra del gioco (%d punti)", seen(kGone));
        show(W::blacksmith, false);
        for (int i = 0; i < 2; ++i)
        {
            std::memcpy(static_cast<uint8_t*>(Memoria::container(Memoria::kBench + i)) + 0x115C, kept[i], sizeof(kept[i]));
        }
        draw(3);
    }

    // ---- The combo master ----
    {
        show(W::master, true);
        pointer(10, static_cast<float>(h) * 0.6f);
        settle();
        picture("maestro");
        check(seen(kGone) == 0 && zone(Spot::Bay, 0) && !zone(Spot::Bay, 1), "maestro: tutto nostro, col posto del simbolo e il nome su due righe (%d punti del gioco)", seen(kGone));
        point(Spot::Bay, 0);
        draw(4);
        check(seen(kLabel) == 0, "maestro: sul posto vuoto parlano i nostri tre passi");
        g_symbol = true;
        draw(4);
        g_combined = 2;
        g_asks = 400;
        const std::vector<Panels::Hero::Known>& his = g_hero.now.known;
        for (int i = 0; i < g_combined && static_cast<size_t>(i) < his.size(); ++i)
        {
            combine(i, static_cast<uint32_t>(his[static_cast<size_t>(i)].id));
        }
        pointer(10, static_cast<float>(h) * 0.6f);
        draw(4);
        picture("maestro_due_arti");
        const auto [rx, ry] = onScreen(W::master, 16, 212);
        const auto [qx, qy] = onScreen(W::master, 344, 276);
        const auto [px, py] = onScreen(W::master, 432, 212);
        const auto [ox, oy] = onScreen(W::master, 496, 304);
        check(seen(kGone) == 0 && zone(Spot::Bay, 4) && zone(Spot::Make) && seen(kStays, rx, ry, qx, qy) > 1000 && seen(kStays, px, py, ox, oy) > 500, "maestro: arti, frecce, bottone e prezzo del gioco si vedono");
        check(clickOn(Spot::Make) && g_got.size() == 2 && g_got[0].window == W::master && std::abs(g_got[0].x - 462) < 3 && std::abs(g_got[0].y - 242) < 3, "maestro: il clic arriva al bottone");
        settle();
        picture("maestro_bottone");
        check(seen(kLabel) == 0 && zone(Spot::Card), "maestro: sul bottone la nostra scheda, col prezzo e l'oro che resta");
        point(Spot::Bay, 1);
        settle();
        picture("maestro_arte");
        check(his.empty() || (seen(kLabel) == 0 && zone(Spot::Card)), "maestro: su un anello con un'arte c'e' la sua scheda");
        point(Spot::Bay, 3);
        draw(4);
        check(seen(kLabel) == 0 && !zone(Spot::Card), "maestro: su un anello vuoto parlano i nostri tre passi");
        combine(0, 0x7FFF);
        point(Spot::Bay, 1);
        draw(4);
        check(seen(kLabel) > 0 && !zone(Spot::Card), "maestro: di un'arte che non si conosce parla il gioco");
        for (int i = 0; i < 4; ++i)
        {
            combine(i, 0);
        }
        g_symbol = false;
        g_combined = 0;
        g_asks = -1;
        const auto [tx, ty] = onScreen(W::master, 214, 20);
        g_got.clear();
        click(tx, ty);
        settle();
        picture("scambio");
        check(g_masterTabs.activePage == 1 && seen(kGone) == 0 && zone(Spot::Bay, 4), "scambio: un clic sulla linguetta la apre, coi suoi cinque posti (%d punti del gioco)", seen(kGone));
        int laid = 0;
        for (const Held& held : g_lying[pack])
        {
            if (g_hero.thing(held.id)->kind == Panels::Kind::Rune && laid < 4)
            {
                rune(laid++, held.id);
            }
        }
        g_asks = laid > 1 ? 2000 : -1;
        settle();
        picture("scambio_rune");
        if (laid > 1)
        {
            point(Spot::Make);
            settle();
            picture("scambio_bottone");
            check(seen(kLabel) == 0 && zone(Spot::Card), "scambio: sul bottone la nostra scheda, col prezzo");
            point(Spot::Bay, 4);
            draw(4);
            check(seen(kLabel) > 0, "scambio: di quello che ne verra' parla il gioco");
        }
        if (laid)
        {
            point(Spot::Bay, 0);
            settle();
            picture("scambio_scheda");
            check(seen(kLabel) == 0 && zone(Spot::Card), "scambio: la scheda di una runa posata, al posto dell'etichetta");
        }
        g_asks = -1;
        for (int i = 0; i < 4; ++i)
        {
            rune(i, 0);
        }
        g_masterTabs.activePage = 0;
        // What isn't built as his window is stays the game's.
        g_masterSheet.bytes[0x78] ^= 0x40;
        pointer(10, static_cast<float>(h) * 0.6f);
        draw(4);
        check(seen(kGone) > plenty / 2, "maestro: se le linguette non si trovano, resta la finestra del gioco (%d punti)", seen(kGone));
        g_masterSheet.bytes[0x78] ^= 0x40;
        show(W::master, false);
        draw(3);
        check(seen(kGone) == 0, "maestro: chiuso, niente resta appeso");
    }

    // ---- What was read is what is there ----
    g_bad += Memoria::compare(g_hero.now);
    {
        // A thing goes to another place, and is called something else.
        const Held thing = g_lying[pack].front();
        const auto [column, row] = std::pair{13, 6};
        carry(pack, thing.id, column, row);
        Memoria::change(thing.id, L"\\cFFFFFFFFUn altro nome\\r\nLivello: 3\n");
        draw(4);
        clickOn(Spot::Thing, static_cast<int>(thing.id));
        check(!g_got.empty() && g_got[0].x / 32 == column && (g_got[0].y - 392) / 32 == row, "memoria: un oggetto spostato si trova nel posto nuovo");
        check(Panels::Live::source().thing(thing.id)->name == L"Un altro nome", "memoria: un oggetto cambiato ha il nome nuovo: «%ls»", c(Panels::Live::source().thing(thing.id)->name));
        // It is destroyed.
        carry(pack, thing.id, -1, 0);
        Memoria::destroy(thing.id);
        draw(4);
        check(!zone(Spot::Thing, static_cast<int>(thing.id)), "memoria: un oggetto distrutto non c'e' piu'");
        // The one he wears comes off, and goes back on.
        const auto head = Panels::Place::Head;
        const uint32_t helmet = g_hero.wornAt(head);
        Memoria::wear(head, 0);
        carry(pack, helmet, 11, 0);
        draw(4);
        const Panels::Thing* const off = Panels::Live::source().thing(helmet);
        check(helmet && !Panels::Live::source().wornAt(head) && zone(Spot::Thing, static_cast<int>(helmet)) && off && Panels::Live::source().placeOf(*off) == head,
            "memoria: un elmo tolto sta nello zaino, e andrebbe in testa");
        // The mouse on the empty place: the helmet in the backpack is framed, and nothing else.
        const int before = seen(kChosen), drawn = Memoria::inLabels();
        point(Spot::Worn, static_cast<int>(head));
        draw(4);
        picture("posto_vuoto");
        check(seen(kLabel) > 0 && Memoria::inLabels() >= drawn + 4, "posto vuoto: dove non c'e' una scheda nostra l'etichetta del gioco c'e' tutta, con quello che ha nei fori (%d)",
            Memoria::inLabels() - drawn);
        const Zone* const at = zone(Spot::Thing, static_cast<int>(helmet));
        const int framed = at ? seen(kChosen, at->x - 1.0f, at->y - 1.0f, at->x + at->w + 1.0f, at->y + at->h + 1.0f) : 0;
        check(before == 0 && framed > 50 && framed == seen(kChosen), "posto vuoto: l'elmo che ci va e' segnato nello zaino (%d punti su %d)", framed, seen(kChosen));
        // A ring goes on any finger.
        const auto finger = Panels::Place::Ring1;
        const uint32_t ring = g_hero.wornAt(finger);
        const auto bare = std::find_if(std::begin(kFingers), std::end(kFingers), [&](Panels::Place p) { return p != finger && !g_hero.wornAt(p); });
        if (ring && bare != std::end(kFingers))
        {
            Memoria::wear(finger, 0);
            carry(pack, ring, 13, 0);
            draw(4);
            point(Spot::Worn, static_cast<int>(*bare));
            draw(4);
            const Zone* const lies = zone(Spot::Thing, static_cast<int>(ring));
            check(lies && seen(kChosen, lies->x - 1.0f, lies->y - 1.0f, lies->x + lies->w + 1.0f, lies->y + lies->h + 1.0f) > 50, "posto vuoto: un anello va a ogni dito");
            carry(pack, ring, -1, 0);
            Memoria::wear(finger, ring);
        }
        pointer(10, 10);
        draw(4);
        check(seen(kChosen) == 0, "posto vuoto: via il mouse, via i segni");
        carry(pack, helmet, -1, 0);
        Memoria::wear(head, helmet);
        // What is in the sockets of a thing the game draws in its label: with our card there neither is seen.
        settle();
        point(Spot::Worn, static_cast<int>(head));
        settle();
        const int through = Memoria::inLabels();
        draw(4);
        picture("elmo_addosso");
        check(zone(Spot::Card) && seen(kLabel) == 0 && Memoria::inLabels() == through, "addosso: con la nostra scheda l'etichetta del gioco non c'e', e niente di quello che ha nei fori (%d)",
            Memoria::inLabels() - through);
        pointer(10, 10);
        draw(4);
        check(Panels::Live::source().wornAt(head) == helmet && !zone(Spot::Thing, static_cast<int>(helmet)), "memoria: ... e rimesso");
    }
    check(!Memoria::lent() && !Memoria::wrongSizes(), "memoria: %d testi non restituiti al gioco, %d con la misura sbagliata", Memoria::lent(), Memoria::wrongSizes());

    // ---- What it costs ----
    const auto cost = [&](int frames) {
        std::vector<double> all;
        for (int i = 0; i < frames; ++i)
        {
            draw();
            all.push_back(g_took);
        }
        std::sort(all.begin(), all.end());
        return all[all.size() / 2];
    };

    // ---- The stable, over nothing and over the backpack ----
    {
        const auto word = [](uint32_t id) { return Panels::Live::source().word(id); };
        const std::wstring exit = word(Panels::Game::Leave), buy = word(Panels::Game::Buy), sell = word(Panels::Game::Sell), heal = word(Panels::Game::Heal);
        const auto open = [](uint32_t horse, const wchar_t* owner, int price, int healing, std::vector<std::pair<int, std::wstring>> words) {
            g_owner = owner;
            g_costs = price;
            g_heals = healing;
            g_offers = std::move(words);
            g_another = false;
            Addr::cUI_Horse_show(window(W::horse), horse);
        };
        const auto middleOf = [](int i) { return g_offers[static_cast<size_t>(i)].first + static_cast<int>(g_offers[static_cast<size_t>(i)].second.size()) * 3; };
        // On the edge of its plate, outside the word: it comes to the word's middle all the same, as does the pointer.
        const auto lands = [&](int id, int offer) {
            const Zone* const z = zone(Spot::Horse, id);
            if (!z)
            {
                return false;
            }
            const float x = z->x + 4.0f, y = z->y + 4.0f;
            pointer(x, y);
            draw(3);
            const bool points = std::abs(g_stableX - middleOf(offer)) <= 2 && std::abs(g_stableY - 555) <= 2;
            g_got.clear();
            click(x, y);
            pump();
            return points && g_got.size() == 2 && g_got[0].window == W::horse && std::abs(g_got[0].x - middleOf(offer)) <= 2 && std::abs(g_got[0].y - 555) <= 2;
        };
        for (const bool alone : {true, false})
        {
            for (const W one : {W::inventory, W::stats, W::equipment})
            {
                show(one, !alone);
            }
            const char* const with = alone ? "stalliere" : "stalliere sullo zaino";
            pointer(10, static_cast<float>(h) * 0.6f);
            settle();
            const uint64_t closed = shown();
            const int bar = seen(kGone);        // the cross in the corner stays while the hero's sheet isn't open
            open(Memoria::kOtherHorse, L"", 40072, -1, {{676, exit}});
            int gone = 0, ours = 0;
            for (int i = 0; i < 8; ++i)
            {
                draw();
                gone = std::max(gone, seen(kGone) - bar);
                ours += zone(Spot::Horse, 2) ? 1 : 0;
            }
            settle();
            picture(alone ? "stalliere" : "stalliere_sullo_zaino");
            const auto [ax, ay] = onScreen(W::horse, 272, 268);
            const auto [bx, by] = onScreen(W::horse, 368, 396);
            check(!gone && ours >= 6 && seen(kStays, ax, ay, bx, by) > 1000, "%s: tutto nostro dal secondo fotogramma, col ritratto (%d punti del gioco, nostra in %d su 8)", with, gone, ours);
            check(zone(Spot::Horse, 2) && !zone(Spot::Horse, 1) && !zone(Spot::Horse, 0), "%s: senza oro c'e' solo «Esci»", with);
            check(lands(2, 0), "%s: il clic sul bordo di «Esci» arriva in mezzo alla parola (%d,%d; clic %d)", with, g_stableX, g_stableY, static_cast<int>(g_got.size()));
            check(Panels::Zones::all(Spot::Card, 0).size() == 1, "%s: nessun'altra scheda sopra", with);
            {
                const auto [x, y] = onScreen(W::horse, 300, 420);
                g_got.clear();
                click(x, y);
                check(g_got.size() == 2 && g_got[0].window == W::horse && std::abs(g_got[0].x - 300) <= 1 && std::abs(g_got[0].y - 420) <= 1, "%s: fuori dalle parole il clic resta com'e'", with);
            }
            if (alone)
            {
                // On foot his own is compared all the same; a horse of which nothing says that it is his is none.
                const auto his = [] { return Panels::Live::source().horse(0); };
                Memoria::dismount(true);
                settle();
                picture("stalliere_a_piedi");
                const uint64_t both = shown();
                check(his() && his()->id == Memoria::kOwnHorse && both != closed && seen(kGone) == bar, "%s: a piedi si confronta col suo cavallo", with);
                Memoria::dismount(false);
                settle();
                picture("stalliere_senza_cavallo");
                check(!his() && zone(Spot::Horse, 2) && shown() != both && seen(kGone) == bar, "%s: senza un cavallo suo c'e' solo quello in vendita", with);
                Memoria::wear(Panels::Place::Mount, Memoria::kOwnHorse);
                settle();
                check(his() && his()->id == Memoria::kOwnHorse && shown() == both, "%s: in sella e' quello che cavalca", with);
            }
            // Its price goes down; then his own, wounded, with the third word where nobody expects it.
            open(Memoria::kOtherHorse, L"", 500, -1, {{486, buy}, {676, exit}});
            draw(3);
            check(lands(1, 0) && lands(2, 1) && !zone(Spot::Horse, 0), "%s: «Acquista» si preme", with);
            open(Memoria::kOwnHorse, L"Elfa silvana", 727, 35, {{300, heal}, {494, sell}, {676, exit}});
            draw(3);
            check(lands(0, 0) && lands(1, 1) && lands(2, 2) && seen(kGone) == bar, "%s: «Guarisci», «Vendi» ed «Esci», ognuno dove il gioco l'ha scritto", with);
            pointer(10, static_cast<float>(h) * 0.6f);
            settle();
            picture(alone ? "stalliere_suo" : "stalliere_suo_sullo_zaino");
            if (alone)
            {
                std::printf("regia: processore a fotogramma: lo stalliere %.3f ms\n", cost(120));
            }
            // What isn't understood stays the game's: a word nobody knows, the figures of another horse. Then all is well again without closing it.
            show(W::horse, false);
            draw(3);
            check(shown() == closed, "%s: chiusa, non resta niente", with);
            open(Memoria::kOwnHorse, L"Elfa silvana", 727, 35, {{494, L"Barattalo"}, {676, exit}});
            draw(6);
            check(seen(kGone) > plenty / 2 && !zone(Spot::Horse, 2), "%s: con una parola sconosciuta resta la finestra del gioco (%d punti)", with, seen(kGone));
            g_offers[0].second = sell;
            g_another = true;
            draw(6);
            check(seen(kGone) > plenty / 2 && !zone(Spot::Horse, 2), "%s: ... e coi numeri di un altro cavallo (%d punti)", with, seen(kGone));
            g_another = false;
            draw(3);
            check(seen(kGone) == bar && zone(Spot::Horse, 1) && zone(Spot::Horse, 2), "%s: ... e torna la nostra appena si capisce (%d punti del gioco in piu')", with, seen(kGone) - bar);
            show(W::horse, false);
            draw(3);
        }
    }

    pointer(static_cast<float>(w) * 0.55f, static_cast<float>(h) * 0.35f);
    const double ours = cost(300);
    Config::ui.panels = false;
    draw(2);
    const double theirs = cost(300);

    // ---- Switched off: as ever ----
    picture("di_sempre");
    check(seen(kGone) > plenty && !Panels::covers(static_cast<int>(w * 0.1), static_cast<int>(h * 0.7)), "spente: le finestre del gioco ci sono tutte");
    g_got.clear();
    {
        const auto [x, y] = onScreen(W::inventory, 100, 600);
        click(x, y);
        check(g_got.size() == 2 && std::abs(g_got[0].x - 100) <= 1 && std::abs(g_got[0].y - 600) <= 1, "spente: il clic arriva com'e'");
    }
    show(W::inventory, false);
    show(W::stats, false);
    show(W::equipment, false);
    draw(2);
    const double closedOff = cost(300);
    Config::ui.panels = true;
    draw(2);
    const double closedOn = cost(300);
    std::printf("regia: processore a fotogramma: aperte %.3f ms (quelle del gioco finto %.3f), chiuse %.4f (%.4f senza)\n", ours, theirs, closedOn, closedOff);
    check(ours - theirs < 0.2 && closedOn - closedOff < 0.01, "il tempo sta sotto i limiti");

    // ---- Opened and closed again and again; and with the mouse and the keys in a thread of their own ----
    const auto memory = [] {
        PROCESS_MEMORY_COUNTERS_EX m{};
        m.cb = sizeof(m);
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
        return static_cast<double>(m.PrivateUsage) / 1048576.0;
    };
    const auto turns = [&](int n) {
        for (int i = 0; i < n; ++i)
        {
            const bool on = i % 2 == 0;
            show(W::inventory, on);
            show(W::stats, on);
            show(W::equipment, on);
            show(W::merchant, on && i % 4 == 0);
            show(W::questbook, on && i % 8 == 0);
            g_packTabs.activePage = static_cast<uint16_t>(i / 2 % 3);
            pointer(static_cast<float>(i * 37 % w), static_cast<float>(i * 53 % h));
            draw(2);
        }
    };
    turns(800);                     // all its letters are there now
    const double before = memory();
    turns(600);
    const double after = memory();
    check(after - before < 4.0, "aperte e chiuse 300 volte: la memoria va da %.1f a %.1f MB", before, after);
    show(W::merchant, false);
    show(W::questbook, false);
    g_packTabs.activePage = 0;
    std::atomic<bool> ends{false}, ended{false};
    std::atomic<int> done{0};
    std::thread guard([&] {
        for (int i = 0; i < 600 && !ended; ++i)
        {
            Sleep(100);
        }
        if (!ended)
        {
            std::printf("regia: FERMA: i due thread si aspettano a vicenda   <-- SBAGLIATO\n");
            std::fflush(stdout);
            ExitProcess(2);
        }
    });
    HWND first = g_messages;
    std::thread player([&] {
        HWND own = CreateWindowA("regia", "", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleA(nullptr), nullptr);
        Inject::setWindow(own);
        std::mt19937 dice(7);
        const auto any = [&](int n) { return static_cast<int>(dice() % static_cast<uint32_t>(n)); };
        const auto rest = [&](int microseconds) {
            LARGE_INTEGER a, b, f;
            QueryPerformanceFrequency(&f);
            QueryPerformanceCounter(&a);
            for (b = a; (b.QuadPart - a.QuadPart) * 1000000 < f.QuadPart * microseconds; QueryPerformanceCounter(&b))
            {
                std::this_thread::yield();
            }
        };
        const auto place = [&] {
            // Mostly on the windows: the left half, the sheet.
            const int where = any(10);
            return std::pair{static_cast<float>(where < 6 ? any(w / 2) : where < 9 ? w * 72 / 100 + any(w * 20 / 100) : any(w)), static_cast<float>(any(h))};
        };
        static int s_thing = 1;
        while (!ends)
        {
            MSG m;
            while (PeekMessageA(&m, own, 0, 0, PM_REMOVE))
            {
                DispatchMessageA(&m);
            }
            const auto [x, y] = place();
            switch (any(12))
            {
            case 0: case 1: case 2: case 3: case 4: press(true, x, y, any(8) == 0); rest(any(2000)); press(false, x, y); break;
            case 5: { press(true, x, y); const auto [tx, ty] = place(); pointer(tx, ty); rest(any(4000)); press(false, tx, ty); break; }
            case 6: case 7: pointer(x, y); rest(any(3000)); break;
            case 8: { const int vk = "LIMB"[any(4)]; SendMessageA(own, WM_KEYDOWN, vk, 1); SendMessageA(own, WM_CHAR, std::tolower(vk), 1); SendMessageA(own, WM_KEYUP, vk, 1 | 0xC0000000); break; }
            case 9: { const int vk = any(5) == 0 ? VK_ESCAPE : any(4) == 0 ? VK_BACK : 'A' + any(26); if (!std::strchr("LIMB", vk)) { SendMessageA(own, WM_KEYDOWN, vk, 1); if (vk != VK_ESCAPE || Panels::typing(vk)) { SendMessageA(own, WM_CHAR, std::tolower(vk), 1); } SendMessageA(own, WM_KEYUP, vk, 1 | 0xC0000000); } break; }
            case 10: g_mouse.heldItem = any(4) == 0 ? reinterpret_cast<Sacred::cMouseItem*>(&s_thing) : nullptr; break;
            case 11: later([n = any(4)] { Panels::Hero& hero = g_hero.now; hero.skillPoints = n; hero.newSkills = n == 3; g_hero.changed = true; }); break;
            }
            g_got.clear();
            ++done;
        }
        g_mouse.heldItem = nullptr;
        DestroyWindow(own);
    });
    const ULONGLONG since = GetTickCount64();
    int frames = 0;
    while (GetTickCount64() - since < 4000)
    {
        draw();
        // Nothing is presented here: reading the screen lets the graphics card catch up.
        if (++frames % 8 == 0)
        {
            seen(0, 0, 0, 1, 1);
        }
        if (frames % 200 == 0)
        {
            Config::ui.panels = !Config::ui.panels || frames % 1000;
        }
    }
    ends = true;
    player.join();
    ended = true;
    guard.join();
    Config::ui.panels = true;
    g_messages = first;
    Inject::setWindow(first);
    for (const At& a : kAt)
    {
        show(a.window, a.window == W::taskbar);
    }
    g_packTabs.activePage = 0;
    g_hand = 0;
    pointer(10, 10);
    draw(5);
    check(done > 100, "due thread insieme: %d gesti a caso su %d fotogrammi", done.load(), frames);

    // ---- He can't be read; and then something breaks ----
    show(W::inventory, true);
    show(W::stats, true);
    show(W::equipment, true);
    settle();
    check(seen(kGone) == 0, "riaperte: del gioco restano %d punti da togliere", seen(kGone));
    Memoria::hide(true);
    draw(2);
    check(seen(kGone) > plenty, "eroe illeggibile: restano quelle del gioco");
    Memoria::hide(false);
    draw(3);
    check(seen(kGone) == 0, "... e poi tornano le nostre");
    // Texts that can't be read stay empty; a window that isn't where it was is more than that.
    Memoria::breakTexts(true);
    draw(2);
    check(seen(kGone) == 0 && read().name.empty(), "testi illeggibili: le nostre restano, il nome dell'eroe e' vuoto");
    Memoria::breakTexts(false);
    draw(2);
    // A label of the game's that has other numbers for his level than we know of: it is believed, and from then on the others are, not our tables.
    if (const auto known = std::find_if(g_hero.now.known.begin(), g_hero.now.known.end(), [](const auto& k) { return !Finestre::artNumbers(k.id, 1, false).empty(); }); known != g_hero.now.known.end())
    {
        const auto numbersOf = [](int art, int level) {
            std::wstring s;
            for (const Panels::Line& l : Panels::Live::source().artNumbers(art, level))
            {
                s += l.value + L";";
            }
            return s;
        };
        const auto numbers = [&](int level) { return numbersOf(known->id, level); };
        const auto rest = [&] {
            std::wstring s;
            for (const auto& row : Panels::artRows(g_hero.now.kind))
            {
                for (const int art : row)
                {
                    s += Panels::Live::source().artNow(art) == known->id ? L"" : numbersOf(art, 7) + L"|";
                }
            }
            return s;
        };
        const int level = known->whole();
        const std::wstring own = numbers(level), other = numbers(level + 9), all = rest();
        Panels::Live::hearArt(known->id, Memoria::artLabel(known->id, level + 9, level));
        const std::wstring now = numbers(level), later = numbers(level + 9);
        check(!own.empty() && now == other && now != own && later != other, "arti: se l'etichetta dice altro vale lei, e solo per i suoi livelli: «%ls», poi «%ls»", c(now), c(later));
        ++g_hero.now.attributes[1];     // the one that no art counts
        Memoria::write(g_hero.now);
        draw(2);
        check(numbers(level + 9) != other, "arti: ... e gli altri aspettano la loro: «%ls»", c(numbers(level + 9)));
        check(all.find_first_of(L"0123456789") != std::wstring::npos && rest() == all, "arti: ... ma le altre arti tengono i loro numeri");
    }
    static_cast<cUI_Inventory3*>(window(W::inventory))->tabs = reinterpret_cast<cUI_Inventory3::Tabs*>(uintptr_t{0x10});
    draw(2);
    static_cast<cUI_Inventory3*>(window(W::inventory))->tabs = &g_tabs;
    draw(3);
    check(seen(kGone) > plenty && !Panels::covers(static_cast<int>(w * 0.1), static_cast<int>(h * 0.7)), "guasto: tornano quelle del gioco, e restano");
    std::printf(g_bad ? "regia: %d SBAGLIATI\n" : "regia: tutto a posto\n", g_bad);
    std::fflush(stdout);
    return g_bad ? 1 : 0;
}
