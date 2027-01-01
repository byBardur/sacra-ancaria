// The choice of the hero on one page (heroes_page.h).
#include "ui/heroes_page.h"
#include "game/files.h"
#include "ui/page_kit.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "game/language.h"
#include "game/savegames.h"
#include "log.h"
#include "render/device_proxy.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"
#include "ui/panels/brush.h"

#include <imgui.h>

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace PageKit;
    using HeroesPage::Answer;

    enum Text { Choose, Melee, Range, Magic, Toughness, Begin, BackTo, NameOf, Yours, LevelOf, TooLow, EraseIt, CancelIt, EraseSure, NoneYet, Bronze, Silver, Gold, Platinum, Niob, ImportOne, ExportOne, Texts };
    constexpr int kLanguages = 11, kKinds = HeroesPage::kHeroes;
#include "ui/heroes_texts.inc"

    // How the game calls them (the names it gives a new hero), and what it gives each at level 1: strength, dexterity, mental regeneration, health, defence.
    struct Class
    {
        const char *key, *english;
        float strength, dexterity, mind, health, defence;
    };
    constexpr Class kClasses[kKinds] = {
        {"UI_DEFAULT_SERAPHIM", "Seraphim", 22, 25, 22, 119, 26}, {"UI_DEFAULT_GLADIATOR", "Gladiator", 33, 20, 0, 147, 22},
        {"UI_DEFAULT_KAMPFMAGIER", "Battle Mage", 16, 20, 30, 79, 21}, {"UI_DEFAULT_DUNKELELF", "Dark Elf", 26, 26, 0, 124, 29},
        {"UI_DEFAULT_WALDELFIN", "Wood Elf", 13, 29, 24, 92, 29}, {"UI_DEFAULT_VAMPIRIN", "Vampiress", 26, 21, 0, 129, 33},
        {"UI_DEFAULT_ZWERG", "Dwarf", 26, 25, 0, 138, 25}, {"UI_DEFAULT_DAEMONIN", "Daemon", 35, 22, 28, 139, 26},
    };

    // The page: the hero on the left, everything about him in a column on the right.
    constexpr float kFrom = 520.0f, kTo = 1000.0f, kColumn = kTo - kFrom;
    constexpr float kName = 46.0f, kByname = 21.0f;
    constexpr float kDiamond = 80.0f, kDiamondX = 760.0f, kDiamondY = 416.0f;
    constexpr float kFields = 556.0f, kFaces = 632.0f, kFace = 52.0f;
    constexpr int kIdFace = 0, kIdField = 10, kIdDifficulty = 12, kIdPlace = 20, kIdButton = 60;       // of the mouse's glow
    constexpr int kDifficulties = 5;
    constexpr size_t kLongest = 24;                                                     // letters of a name

    enum Picture { Room, Mist, Pictures };

    struct
    {
        int language = 0;
        uint32_t there = 0xFF;
        int hero = 0, wanted = 0, difficulties = 2, difficulty = 0;
        bool import = false;
        std::array<std::string, kKinds> classes;
        std::array<std::string, Texts - Bronze> game;       // from Bronze on, as the game says them
        std::string typed;                      // UTF-8; the player's own name, empty: the hero's
        bool writing = false;
        size_t caret = 0;
        double blink = 0.0, time = 0.0;
        float turned = 0.0f;                    // seconds since the hero changed
        bool pulled = false;                    // he is being turned round, the mouse was at `from`
        float from = 0.0f;
        std::array<float, kKinds> faced{};      // how much of each face there is
        std::array<float, 4> values{};          // the diamond's, on their way to the hero's
        bool saved = false;                     // the heroes saved
        HeroesPage::SavedOnes ones;
        int place = -1, asked = -1;             // whom the game has chosen, whom the player wants
        bool sure = false;                      // he is asked whether this one may go
    } g;

    // Only the presenting thread's.
    std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
    std::array<nvrhi::TextureHandle, Pictures> g_pictures;
    // For the game's thread (behind): the room and the mist once they are there, the page's clock; and what it says back: how many frames ago it last drew them.
    std::array<std::atomic<nvrhi::ITexture*>, Pictures> g_shared{};
    std::atomic<float> g_clock{0.0f};
    std::atomic<int> g_behind{0};
    std::atomic<float> g_round{0.0f};

    // The faces side by side, of the new ones and of those saved: made and filled on the game's thread, shown on the other.
    struct Strip
    {
        nvrhi::TextureHandle texture;
        std::atomic<nvrhi::ITexture*> shown{nullptr};
        std::atomic<uint32_t> there{0};         // a bit for each
        int side = 0;                           // pixels; twice what it is shown at
    };
    std::array<Strip, 2> g_strips;
    std::vector<nvrhi::TextureHandle> g_strippedOff;    // of another size: the last frame may still show them

    const char* text(Text t) { return t >= Bronze && !g.game[static_cast<size_t>(t - Bronze)].empty() ? g.game[static_cast<size_t>(t - Bronze)].c_str() : kTexts[t][g.language]; }

    std::string narrow(const std::wstring& w, unsigned page = CP_UTF8)
    {
        std::string s(static_cast<size_t>(std::max(WideCharToMultiByte(page, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), 0)), '\0');
        WideCharToMultiByte(page, 0, w.c_str(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
        return s;
    }

    std::wstring widen(const std::string& s, unsigned page = CP_UTF8)
    {
        std::wstring w(static_cast<size_t>(std::max(MultiByteToWideChar(page, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0), 0)), L'\0');
        MultiByteToWideChar(page, 0, s.c_str(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
        return w;
    }

    std::string trimmed(std::string s)
    {
        const size_t from = s.find_first_not_of(' ');
        return from == std::string::npos ? std::string() : s.substr(from, s.find_last_not_of(' ') + 1 - from);
    }

    std::string words(const char* key) { return trimmed(narrow(Language::text(key))); }

    bool pressed(ImGuiKey key, ImGuiKey pad = ImGuiKey_None, bool again = false)
    {
        return ImGui::IsKeyPressed(key, again) || (pad != ImGuiKey_None && ImGui::IsKeyPressed(pad, again));
    }

    std::wstring file() { return DDrawRhi::Anc::path(L"eroi.anc", L"ANCARIA_EROI"); }

    // On a thread of its own.
    void readPictures()
    {
        const uint32_t high = static_cast<uint32_t>(std::max(ImGui::GetCurrentContext() ? ImGui::GetIO().DisplaySize.y : 0.0f, 0.0f));
        if (!g_reading)
        {
            g_reading = DDrawRhi::Anc::read("Heroes' page", file(), {"stanza", "nebbia"}, high);
        }
    }

    // What has been read goes to the card, a picture a frame.
    void load()
    {
        for (int i = 0; i < Pictures; ++i)
        {
            const size_t which = static_cast<size_t>(i);
            if (!g_pictures[which] && g_reading && g_reading->state > 0 && which < g_reading->pictures.size())
            {
                g_pictures[which] = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), g_reading->pictures[which], "heroes " + std::to_string(i));
                g_shared[which] = g_pictures[which].Get();
                return;
            }
        }
    }

    void picture(int i, float x, float y, float w, float h, ImU32 colour)
    {
        if (nvrhi::ITexture* const t = g_pictures[static_cast<size_t>(i)].Get())
        {
            kit.list->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(t))), at(x, y), at(x + w, y + h), {0, 0}, {1, 1}, colour);
        }
    }

    // One of the eight in his ring, around `cx`; he comes when he has been taken.
    void face(int which, float cx, float light)
    {
        const Strip& s = g_strips[g.saved ? 1 : 0];
        float& much = g.faced[static_cast<size_t>(which)];
        much += ((s.there.load() >> which & 1 ? 1.0f : 0.0f) - much) * (1.0f - std::exp(-kit.step * 9.0f));
        nvrhi::ITexture* const t = s.shown.load();
        if (t && much > 0.004f)
        {
            const float u = static_cast<float>(which) / static_cast<float>(kKinds), r = kFace * 0.5f;
            kit.list->AddImageRounded(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(t))), at(cx - r, kFaces - r), at(cx + r, kFaces + r), {u, 0.0f},
                {u + 1.0f / static_cast<float>(kKinds), 1.0f}, color(light, light, light, much), r * kit.scale);
        }
    }

    // One layer of it: from `y` on, how fast, where it begins, how thick.
    struct Layer
    {
        float y, w, h, speed, phase, alpha;
        bool turnedOver;
    };
    constexpr Layer kBehindHim{250.0f, 1500.0f, 520.0f, 9.0f, 0.0f, 0.22f, false};

    // The mist drifts: the same picture, which goes on where it ends, side by side. The next begins on the very pixel where the last one ended, or a line would show.
    void mist(float y, float w, float h, float speed, float phase, float alpha, bool turnedOver)
    {
        nvrhi::ITexture* const t = g_pictures[Mist].Get();
        if (!t)
        {
            return;
        }
        const ImTextureRef texture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(t)));
        const ImU32 colour = color(0.80f, 0.86f, 0.94f, alpha);
        const float wide = std::max(std::round(w * kit.scale), 1.0f), across = ImGui::GetIO().DisplaySize.x, top = at(0.0f, y).y, bottom = at(0.0f, y + h).y;
        const float along = std::round(static_cast<float>(std::fmod(g.time * speed + phase * w, w)) * kit.scale);
        for (float x = (along < 0.0f ? along + wide : along) - wide; x < across; x += wide)
        {
            kit.list->AddImage(texture, {x, top}, {x + wide, bottom}, {turnedOver ? 1.0f : 0.0f, 0.0f}, {turnedOver ? 0.0f : 1.0f, 1.0f}, colour);
        }
    }

    void line(float x, float to, float y, float a)
    {
        const ImU32 full = color(0.80f, 0.66f, 0.42f, a), none = color(0.80f, 0.66f, 0.42f, 0.0f);
        const float thick = std::max(1.0f / kit.scale, 0.8f), middle = std::round(at((x + to) * 0.5f, y).x);        // the halves meet on a whole pixel
        kit.list->AddRectFilledMultiColor(at(x, y), {middle, at(x, y + thick).y}, none, full, full, none);
        kit.list->AddRectFilledMultiColor({middle, at(x, y).y}, at(to, y + thick), full, none, none, full);
    }

    // 0 to 1, later the further down the page.
    float come(float after)
    {
        const float t = std::clamp((g.turned - after) / 0.35f, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // From what the game gives him at level 1: strength, dexterity, mental regeneration, health and defence, between the least and the most of the eight.
    std::array<float, 4> strengths(int hero)
    {
        const auto part = [hero](float Class::* of) {
            float least = kClasses[0].*of, most = least;
            for (const Class& c : kClasses)
            {
                least = std::min(least, c.*of);
                most = std::max(most, c.*of);
            }
            return (kClasses[hero].*of - least) / (most - least);
        };
        const auto shown = [](float v) { return 0.16f + 0.84f * v; };
        return {shown(part(&Class::strength)), shown(part(&Class::mind)), shown(part(&Class::dexterity)), shown(0.65f * part(&Class::health) + 0.35f * part(&Class::defence))};
    }

    // Melee on the left, magic on top, range on the right, toughness below.
    void diamond(float alpha)
    {
        constexpr float x = kDiamondX, y = kDiamondY, r = kDiamond;
        const auto corner = [&](int i, float reach) { return at(x + (i == 0 ? -reach : i == 2 ? reach : 0.0f), y + (i == 1 ? -reach : i == 3 ? reach : 0.0f)); };
        const float thin = std::max(1.0f, 0.8f * kit.scale);
        {
            const ImVec2 all[4] = {corner(0, r), corner(1, r), corner(2, r), corner(3, r)};
            kit.list->AddConvexPolyFilled(all, 4, color(0.01f, 0.02f, 0.03f, 0.42f * alpha));
        }
        for (int ring = 1; ring <= 4; ++ring)
        {
            const float reach = r * static_cast<float>(ring) / 4.0f;
            const ImVec2 p[4] = {corner(0, reach), corner(1, reach), corner(2, reach), corner(3, reach)};
            kit.list->AddPolyline(p, 4, color(0.78f, 0.68f, 0.50f, (ring == 4 ? 0.62f : 0.20f) * alpha), ImDrawFlags_Closed, ring == 4 ? thin * 1.3f : thin);
        }
        kit.list->AddLine(corner(0, r), corner(2, r), color(0.78f, 0.68f, 0.50f, 0.20f * alpha), thin);
        kit.list->AddLine(corner(1, r), corner(3, r), color(0.78f, 0.68f, 0.50f, 0.20f * alpha), thin);
        ImVec2 p[4];
        for (int i = 0; i < 4; ++i)
        {
            p[i] = corner(i, r * g.values[static_cast<size_t>(i)] * alpha);
        }
        // Four triangles from the middle: with a weak side between two strong ones the shape isn't convex.
        for (int i = 0; i < 4; ++i)
        {
            kit.list->AddTriangleFilled(at(x, y), p[i], p[(i + 1) % 4], color(0.93f, 0.72f, 0.34f, 0.34f * alpha));
        }
        kit.list->AddPolyline(p, 4, color(1.0f, 0.84f, 0.50f, 0.95f * alpha), ImDrawFlags_Closed, thin * 1.8f);
        for (const ImVec2& at : p)
        {
            kit.list->AddCircleFilled(at, 2.6f * kit.scale, color(1.0f, 0.92f, 0.70f, alpha));
        }
        write(text(Melee), x - r - 12.0f, y, kValue, 0.0f, 1.0f, 150.0f, alpha);
        write(text(Range), x + r + 12.0f, y, kValue, 0.0f, 0.0f, 150.0f, alpha);
        write(text(Magic), x, y - r - 13.0f, kValue, 0.0f, 0.5f, 200.0f, alpha);
        write(text(Toughness), x, y + r + 14.0f, kValue, 0.0f, 0.5f, 200.0f, alpha);
    }

    bool there(int hero) { return hero >= 0 && hero < kKinds && (g.there >> hero & 1) != 0; }

    void choose(int hero)
    {
        if (hero != g.hero && there(hero))
        {
            g.hero = hero;
            g.turned = 0.0f;
        }
        g.wanted = g.hero;
    }

    void turn(int by)
    {
        int hero = g.hero;
        for (int i = 0; i < kKinds; ++i)
        {
            hero = (hero + by + kKinds) % kKinds;
            if (there(hero))
            {
                break;
            }
        }
        choose(hero);
    }

    // Whom the player chose last, if he is there; else the next one who is, until he comes back.
    void settle()
    {
        const int wanted = g.wanted;
        if (there(wanted))
        {
            choose(wanted);
        }
        else if (!there(g.hero))
        {
            turn(1);
        }
        g.wanted = wanted;
    }

    // True: clicked twice.
    void faces()
    {
        constexpr float each = kColumn / static_cast<float>(kKinds);
        for (int k = 0; k < kKinds; ++k)
        {
            const float cx = kFrom + each * (static_cast<float>(k) + 0.5f), y = kFaces - kFace * 0.5f;
            const bool can = there(k), hot = can && over(cx - each * 0.5f, y - 3.0f, each, kFace + 6.0f), chosen = k == g.hero;
            const float warm = std::max(warmth(kIdFace + k, hot) * 0.6f, chosen ? 1.0f : 0.0f), light = can ? 0.62f + 0.38f * warm : 0.22f;
            if (chosen)
            {
                glow(cx, kFaces, kFace * 0.92f, 1.0f, 0.80f, 0.46f, 0.34f);
            }
            kit.list->AddCircleFilled(at(cx, kFaces), kFace * 0.5f * kit.scale, color(0.01f, 0.02f, 0.03f, 0.85f));
            face(k, cx, light);
            kit.list->AddCircle(at(cx, kFaces), (kFace * 0.5f + 0.5f) * kit.scale, color(0.52f + 0.44f * warm, 0.42f + 0.38f * warm, 0.30f + 0.20f * warm, 0.55f + 0.45f * warm), 0,
                std::max(1.0f, (1.1f + 0.9f * (chosen ? 1.0f : 0.0f)) * kit.scale));
            if (hot && kit.click)
            {
                choose(k);
            }
        }
    }

    // ---- His name ----

    size_t before(size_t i)
    {
        while (i > 0 && (static_cast<uint8_t>(g.typed[--i]) & 0xC0) == 0x80)
        {
        }
        return i;
    }

    size_t after(size_t i)
    {
        if (i < g.typed.size())
        {
            for (++i; i < g.typed.size() && (static_cast<uint8_t>(g.typed[i]) & 0xC0) == 0x80; ++i)
            {
            }
        }
        return i;
    }

    void type()
    {
        const ImGuiIO& io = ImGui::GetIO();
        const size_t was = g.caret, size = g.typed.size();
        if (!io.KeyCtrl)
        {
            const unsigned page = Savegames::codePage(g.language);
            for (const ImWchar c : io.InputQueueCharacters)
            {
                const std::wstring letter(1, static_cast<wchar_t>(c));
                if (c >= 32 && c != 127 && widen(g.typed).size() < kLongest && widen(narrow(letter, page), page) == letter)       // one the game can write
                {
                    const std::string s = narrow(letter);
                    g.typed.insert(g.caret, s);
                    g.caret += s.size();
                }
            }
        }
        if (pressed(ImGuiKey_Backspace, ImGuiKey_None, true) && g.caret)
        {
            const size_t from = io.KeyCtrl ? 0 : before(g.caret);
            g.typed.erase(from, g.caret - from);
            g.caret = from;
        }
        if (pressed(ImGuiKey_Delete, ImGuiKey_None, true))
        {
            g.typed.erase(g.caret, after(g.caret) - g.caret);
        }
        g.caret = pressed(ImGuiKey_LeftArrow, ImGuiKey_None, true) ? before(g.caret) : pressed(ImGuiKey_RightArrow, ImGuiKey_None, true) ? after(g.caret)
            : pressed(ImGuiKey_Home) ? 0 : pressed(ImGuiKey_End) ? g.typed.size() : g.caret;
        if (g.caret != was || g.typed.size() != size)
        {
            g.blink = 0.0;
        }
    }

    void field(float x, float y, float w)
    {
        const std::string label = text(NameOf);
        write(label, x, y, kTip, 0.0f, 0.0f, 90.0f, 0.85f);
        const float l = x + std::min(textWide(label, kTip), 90.0f) + 12.0f, r = x + w, room = r - l - 20.0f;
        const bool hot = over(l, y - 15.0f, r - l, 30.0f);
        if (kit.click)
        {
            g.writing = hot;
            g.caret = g.typed.size();
            g.blink = 0.0;
        }
        if (g.writing)
        {
            type();
        }
        const float warm = std::max(warmth(kIdField, hot) * 0.5f, g.writing ? 1.0f : 0.0f);
        kit.list->AddRectFilled(at(l, y - 15), at(r, y + 15), color(0, 0, 0, 0.50f), 3.0f * kit.scale);
        kit.list->AddRect(at(l, y - 15), at(r, y + 15), color(0.62f + 0.3f * warm, 0.50f + 0.3f * warm, 0.34f + 0.2f * warm, 0.55f + 0.4f * warm), 3.0f * kit.scale, 0, std::max(1.0f, kit.scale));
        const bool own = !g.typed.empty();
        const std::string& s = own || g.writing ? g.typed : g.classes[static_cast<size_t>(g.hero)];
        const float whole = std::max(textWide(s, kValue), 1.0f), size = kValue * std::min(room / whole, 1.0f);
        write(s, l + 10.0f, y, size, own ? 1.0f : 0.0f, 0.0f, room + 1.0f, own ? 1.0f : 0.7f);
        g.blink += kit.step;
        if (g.writing && std::fmod(g.blink, 1.0) < 0.55)
        {
            const float c = l + 10.0f + textWide(g.typed.substr(0, g.caret), size);
            kit.list->AddRectFilled(at(c + 0.5f, y - 10), at(c + 2.0f, y + 10), color(1.0f, 0.90f, 0.62f, 0.95f));
        }
    }

    // The heroes saved, each with his level. True: clicked twice.
    void places()
    {
        constexpr float each = kColumn / static_cast<float>(HeroesPage::kPlaces);
        for (int k = 0; k < HeroesPage::kPlaces; ++k)
        {
            const HeroesPage::Saved& one = g.ones[static_cast<size_t>(k)];
            const float cx = kFrom + each * (static_cast<float>(k) + 0.5f), y = kFaces - kFace * 0.5f;
            const bool there = one.hero >= 0, hot = there && over(cx - each * 0.5f, y - 3.0f, each, kFace + 22.0f), chosen = there && k == g.asked;
            const float warm = std::max(warmth(kIdPlace + k, hot) * 0.6f, chosen ? 1.0f : 0.0f), light = one.can ? 0.62f + 0.38f * warm : 0.34f;
            if (chosen)
            {
                glow(cx, kFaces, kFace * 0.92f, 1.0f, 0.80f, 0.46f, 0.34f);
            }
            kit.list->AddCircleFilled(at(cx, kFaces), kFace * 0.5f * kit.scale, color(0.01f, 0.02f, 0.03f, there ? 0.85f : 0.40f));
            if (there)
            {
                face(k, cx, light);
                write(std::to_string(one.level), cx, kFaces + kFace * 0.5f + 11.0f, kTip, chosen ? 0.75f : 0.0f, 0.5f, each, one.can ? 0.70f + 0.30f * warm : 0.45f);
            }
            kit.list->AddCircle(at(cx, kFaces), (kFace * 0.5f + 0.5f) * kit.scale, color(0.52f + 0.44f * warm, 0.42f + 0.38f * warm, 0.30f + 0.20f * warm, there ? 0.55f + 0.45f * warm : 0.22f), 0,
                std::max(1.0f, (1.1f + 0.9f * (chosen ? 1.0f : 0.0f)) * kit.scale));
            if (hot && kit.click)
            {
                g.asked = k;
            }
        }
    }

    // None was saved, and the new ones may not go there (Underworld): who may, and how he gets onto this page. True: back.
    bool nobody()
    {
        write(text(Yours), kFrom, 62.0f, kName, 1.0f, 0.0f, kColumn, come(0.0f));
        line(kFrom, kTo, 119.0f, 0.75f * come(0.1f));
        const float last = paragraph(text(TooLow), kFrom, 143.0f, kColumn, 0.75f, come(0.16f));
        std::string how = text(NoneYet);
        how.replace(how.find('%'), 1, text(ExportOne));
        paragraph(how, kFrom, last + 30.0f, kColumn, 0.0f, come(0.26f));
        places();
        const float w = kColumn / 3.0f;
        return button(kIdButton, kFrom + w * 0.5f, kButtons, w - 6.0f, text(BackTo)) || pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight);
    }

    // The next place with somebody on it.
    void walk(int by)
    {
        for (int i = 0, k = g.asked; i < HeroesPage::kPlaces; ++i)
        {
            k = (std::max(k, 0) + by + HeroesPage::kPlaces) % HeroesPage::kPlaces;
            if (g.ones[static_cast<size_t>(k)].hero >= 0)
            {
                g.asked = k;
                return;
            }
        }
    }

    // Bronze or silver, the one that counts in gold; one that was saved may have come further.
    void difficulty(float x, float y, float w)
    {
        const float each = w / static_cast<float>(g.difficulties);
        for (int d = 0; d < g.difficulties; ++d)
        {
            const float l = x + each * static_cast<float>(d);
            const bool hot = over(l, y - 15.0f, each, 30.0f), chosen = d == g.difficulty;
            const float warm = std::max(warmth(kIdDifficulty + d, hot) * 0.6f, chosen ? 1.0f : 0.0f);
            kit.list->AddRectFilled(at(l + 1.5f, y - 15), at(l + each - 1.5f, y + 15), color(0.30f * warm, 0.21f * warm, 0.08f * warm, 0.50f), 3.0f * kit.scale);
            kit.list->AddRect(at(l + 1.5f, y - 15), at(l + each - 1.5f, y + 15), color(0.62f + 0.3f * warm, 0.50f + 0.3f * warm, 0.34f + 0.2f * warm, 0.30f + 0.6f * warm), 3.0f * kit.scale, 0,
                std::max(1.0f, kit.scale));
            write(text(static_cast<Text>(Bronze + d)), l + each * 0.5f, y, kValue, warm, 0.5f, each - 12.0f, 0.65f + 0.35f * warm);
            if (hot && kit.click)
            {
                g.difficulty = d;
            }
        }
    }
}

bool HeroesPage::available()
{
    static const bool s_there = GetFileAttributesW(file().c_str()) != INVALID_FILE_ATTRIBUTES;
    return s_there && GameFiles::adds(Config::ui.heroesPage) && Config::ddraw.nvrhi && !Config::ddraw.vulkan && Config::ui.menuPages && PageKit::available() &&
        (!g_reading || g_reading->state >= 0);
}

int HeroesPage::hero() { return g.hero; }

void HeroesPage::open(const Given& given)
{
    const std::string name = g.typed;       // whoever comes back from the heroes he could have brought in finds it again
    g = {};
    g.typed = name;
    g.language = std::clamp(Language::ofOurs(given.language), 0, kLanguages - 1);
    g.there = given.there;
    g.difficulties = std::clamp(given.difficulties, 1, 2);
    g.import = given.import;
    g.game = {words("UI_DIFFICULTY_BRONZE"), words("UI_DIFFICULTY_SILVER"), words("UI_DIFFICULTY_GOLD"), words("UI_DIFFICULTY_PLATINUM"), words("UI_DIFFICULTY_NIOB"), words("UI_IMPORT"), words("UI_ESC_EXPORT")};
    for (int k = 0; k < kKinds; ++k)
    {
        const std::string own = words(kClasses[k].key);
        g.classes[static_cast<size_t>(k)] = own.empty() ? kClasses[k].english : own;
    }
    g.hero = g.wanted = std::clamp(given.hero, 0, kKinds - 1);
    settle();
    PageKit::open(g.language == 10);
    readPictures();
}

void HeroesPage::offer(uint32_t heroes)
{
    if (g.saved)
    {
        g.saved = false;
        g.turned = 0.0f;
        g.faced = {};
        g.difficulties = 2;
        g.difficulty = std::min(g.difficulty, 1);
    }
    if (heroes && heroes != g.there)
    {
        g.there = heroes;
        settle();
    }
}

void HeroesPage::saved(const SavedOnes& ones, int chosen, int difficulties)
{
    if (!g.saved)
    {
        g.faced = {};
    }
    if (!g.saved || chosen != g.place)
    {
        g.turned = 0.0f;
        g.asked = chosen;
        g.difficulty = 0;
        g.sure = false;
    }
    g.saved = true;
    g.writing = false;
    g.ones = ones;
    g.place = chosen;
    g.difficulties = std::clamp(difficulties, 1, kDifficulties);
    g.difficulty = std::min(g.difficulty, g.difficulties - 1);
}

bool HeroesPage::behind(int wide, int high, bool someone)
{
    using namespace Panels;
    nvrhi::ITexture* const room = g_shared[Room].load();
    nvrhi::ITexture* const mist = g_shared[Mist].load();
    DeviceProxy* const proxy = DeviceProxy::instance();
    if (!room || !mist || !proxy || high < 1)
    {
        return false;
    }
    static Recording s_drawn;
    const float scale = static_cast<float>(high) / 768.0f, left = (static_cast<float>(wide) - 1024.0f * scale) * 0.5f;
    Draw::start(s_drawn);
    Draw::place(left, 0.0f, scale);
    Draw::picture(room, 512.0f - 1368.0f, 0.0f, 2736.0f, 768.0f, 0.0f, 0.0f, 1.0f, 1.0f);
    const float along = static_cast<float>(std::fmod(g_clock.load() * kBehindHim.speed + kBehindHim.phase * kBehindHim.w, kBehindHim.w)), from = -left / scale;
    for (float x = along - kBehindHim.w * std::ceil((along - from) / kBehindHim.w); x < from + static_cast<float>(wide) / scale; x += kBehindHim.w)
    {
        Draw::picture(mist, x, kBehindHim.y, kBehindHim.w, kBehindHim.h, 0.0f, 0.0f, 1.0f, 1.0f, (static_cast<Color>(std::lround(255.0f * kBehindHim.alpha)) << 24) | 0x00CCDBF0u);
    }
    if (someone)
    {
        // The floor is dark under him, most of all between his feet.
        constexpr int kRings = 14, kCorners = 48;
        for (int r = 0; r < kRings; ++r)
        {
            const float size = 1.0f - static_cast<float>(r) / kRings;
            std::vector<Draw::Point> ring;
            for (int c = 0; c < kCorners; ++c)
            {
                const float turn = 6.2831853f * static_cast<float>(c) / kCorners;
                ring.push_back({kStandsX + 8.0f + std::cos(turn) * 128.0f * size, kStandsY - 3.0f + std::sin(turn) * 20.0f * size});
            }
            Draw::shape(ring, 0x10080C12u);
        }
    }
    Draw::finish();
    proxy->syncBatch();
    if (!DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { Draw::play(s_drawn, target); }))
    {
        return false;
    }
    g_behind = 3;
    return true;
}

float HeroesPage::round()
{
    return g_round;
}

uint32_t HeroesPage::faceless(bool saved, uint32_t wanted, int high)
{
    Strip& s = g_strips[saved ? 1 : 0];
    if (const int side = static_cast<int>(std::lround(2.0f * kFace * static_cast<float>(high) / 768.0f)); side != s.side)
    {
        s.there = 0;
        s.side = side;
        s.shown = nullptr;
        if (s.texture)
        {
            g_strippedOff.push_back(std::exchange(s.texture, nullptr));
        }
    }
    return wanted & ~s.there.load();
}

void HeroesPage::forgetFaces()
{
    g_strips[1].there = 0;
}

// What is behind a head in its ring: the room, where it gets dark.
bool HeroesPage::behindFace(int wide, int high)
{
    using namespace Panels;
    nvrhi::ITexture* const room = g_shared[Room].load();
    DeviceProxy* const proxy = DeviceProxy::instance();
    if (!room || !proxy || high < 1)
    {
        return false;
    }
    static Recording s_drawn;
    const float scale = static_cast<float>(high) / 768.0f;
    Draw::start(s_drawn);
    Draw::place((static_cast<float>(wide) - 1024.0f * scale) * 0.5f, 0.0f, scale);
    Draw::picture(room, -4.0f, -4.0f, kFaceSide + 8.0f, kFaceSide + 8.0f, 0.38f, 0.05f, 0.46f, 0.33f, 0xFF7C7670u);
    Draw::finish();
    proxy->syncBatch();
    return DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { Draw::play(s_drawn, target); });
}

void HeroesPage::takeFace(bool saved, int which, int wide, int high)
{
    DeviceProxy* const proxy = DeviceProxy::instance();
    Strip& s = g_strips[saved ? 1 : 0];
    if (!proxy || which < 0 || which >= kKinds || s.side < 1)
    {
        return;
    }
    static struct
    {
        Strip* to;
        RECT from, there;
    } s_taken;
    const float scale = static_cast<float>(high) / 768.0f, left = (static_cast<float>(wide) - 1024.0f * scale) * 0.5f;
    const LONG x = std::lround(left), side = std::lround(kFaceSide * scale);
    s_taken = {&s, {x, 0, x + side, side}, {which * s.side, 0, (which + 1) * s.side, s.side}};
    proxy->syncBatch();
    const bool done = DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) {
        Strip& strip = *s_taken.to;
        if (!strip.texture)
        {
            strip.texture = DDrawRhi::Context::device()->createTexture(nvrhi::TextureDesc().setWidth(static_cast<uint32_t>(strip.side * kKinds)).setHeight(static_cast<uint32_t>(strip.side))
                .setFormat(target->getDesc().format).setIsRenderTarget(true).setDebugName("heroes' faces").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            strip.shown = strip.texture.Get();
        }
        if (strip.texture)
        {
            DDrawRhi::Context::copy(target, s_taken.from, strip.texture, s_taken.there, true);
        }
    });
    if (done)
    {
        s.there |= 1u << which;
    }
}

HeroesPage::Answer HeroesPage::draw()
{
    Answer answer;
    readPictures();
    const int ready = PageKit::begin();
    if (ready < 0 || g_reading->state < 0)
    {
        answer.what = Answer::Back;
        return answer;
    }
    if (ready > 0)
    {
        load();
    }
    if (!ready || !g_pictures[Room])
    {
        answer.what = ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? Answer::Back : Answer::None;
        return answer;
    }
    g.time += kit.step;
    g.turned += kit.step;
    g_clock = static_cast<float>(g.time);
    // The room, as wide as a screen can be, and the mist behind him; as a rule the game has drawn all that, and him.
    const bool his = g_behind.load() > 0;
    g_behind = std::max(g_behind.load() - 1, 0);
    if (!his)
    {
        picture(Room, 512.0f - 1368.0f, 0.0f, 2736.0f, 768.0f, color(1, 1, 1));
        mist(kBehindHim.y, kBehindHim.w, kBehindHim.h, kBehindHim.speed, kBehindHim.phase, kBehindHim.alpha, kBehindHim.turnedOver);
    }
    {
        // Pulled with the mouse, or by the right stick, he turns round.
        const bool on = kit.mouse.x > kStandsX - 200.0f && kit.mouse.x < kStandsX + 180.0f && kit.mouse.y > kStandsY - kStandsHigh && kit.mouse.y < kStandsY + 40.0f;
        g.pulled = kit.down && (g.pulled || (kit.click && on && !g.sure));
        const float stick = (ImGui::IsKeyDown(ImGuiKey_GamepadRStickRight) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_GamepadRStickLeft) ? 1.0f : 0.0f);
        const float round = g.turned <= kit.step ? 0.0f : g_round.load();
        g_round = std::remainder(round + (g.pulled ? (kit.mouse.x - g.from) * 0.7f : 0.0f) + stick * kit.step * 140.0f, 360.0f);
        g.from = kit.mouse.x;
        // One goes and the next one comes in the thick of it.
        const float thick = std::exp(-g.turned * 4.0f);
        mist(-60.0f, 1300.0f, 480.0f, 26.0f, 0.15f, 0.85f * thick, false);
        mist(240.0f, 1500.0f, 520.0f, -18.0f, 0.55f, 0.85f * thick, true);
    }
    mist(560.0f, 1240.0f, 250.0f, -14.0f, 0.35f, 0.30f + 0.30f * std::exp(-g.turned * 3.0f), true);
    mist(610.0f, 1700.0f, 230.0f, 21.0f, 0.7f, 0.20f, false);
    // Dark behind the words.
    {
        const float right = (ImGui::GetIO().DisplaySize.x - kit.x) / kit.scale;
        const ImU32 none = color(0.012f, 0.020f, 0.028f, 0.0f), full = color(0.012f, 0.020f, 0.028f, 0.66f);
        const ImVec2 from = at(400.0f, 0.0f), meet = at(620.0f, 768.0f), to = at(right + 1.0f, 768.0f);
        const float edge = std::round(meet.x);                                          // on a whole pixel: within one, neither of the two would cover it and a line would shine through
        kit.list->AddRectFilledMultiColor(from, {edge, meet.y}, none, full, full, none);
        kit.list->AddRectFilledMultiColor({edge, from.y}, to, full, full, full, full);
    }
    if (g.saved && std::none_of(g.ones.begin(), g.ones.end(), [](const Saved& s) { return s.hero >= 0; }))
    {
        answer.what = nobody() ? Answer::Back : Answer::None;
        return answer;
    }
    const Saved* const one = g.saved && g.place >= 0 ? &g.ones[static_cast<size_t>(g.place)] : nullptr;
    if (g.saved && (!one || one->hero < 0))     // the game is still at it
    {
        answer.what = pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight) ? Answer::Back : Answer::None;
        return answer;
    }
    const int hero = one ? one->hero : g.hero;
    const Tale& tale = kTales[hero][g.language];
    const std::string& kind = g.classes[static_cast<size_t>(hero)];
    write(text(one ? Yours : Choose), kTo, 26.0f, kTip, 0.0f, 1.0f, kColumn, 0.6f);
    write(one && !one->name.empty() ? narrow(one->name) : kind, kFrom, 62.0f, kName, 1.0f, 0.0f, kColumn, come(0.0f));
    write(one ? kind + "  \xC2\xB7  " + text(LevelOf) + " " + std::to_string(one->level) : tale.byname, kFrom + 2.0f, 99.0f, kByname, 0.35f, 0.0f, kColumn, 0.92f * come(0.08f));
    line(kFrom, kTo, 119.0f, 0.75f * come(0.1f));
    const float last = paragraph(tale.story, kFrom, 143.0f, kColumn, 0.0f, come(0.16f));
    paragraph(tale.fights, kFrom, last + 30.0f, kColumn, 0.75f, come(0.26f));
    const std::array<float, 4> own = strengths(hero);
    for (size_t i = 0; i < own.size(); ++i)
    {
        g.values[i] += (own[i] - g.values[i]) * (1.0f - std::exp(-kit.step * 6.0f));
    }
    diamond(1.0f);
    const float each = kColumn / 3.0f;
    const bool escape = pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight), enter = pressed(ImGuiKey_Enter, ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_KeypadEnter);
    if (one)
    {
        if (g.sure)
        {
            write(text(EraseSure), kFrom + kColumn * 0.5f, kFields, kValue, 0.35f, 0.5f, kColumn);
        }
        else if (!one->can)
        {
            write(text(TooLow), kFrom + kColumn * 0.5f, kFields, kValue, 0.35f, 0.5f, kColumn, 0.9f);
        }
        else if (g.difficulties > 1)
        {
            const float w = kColumn * std::min(static_cast<float>(g.difficulties) / 4.0f, 1.0f);
            difficulty(kFrom + (kColumn - w) * 0.5f, kFields, w);
        }
        places();
        if (g.sure)
        {
            const bool no = button(kIdButton, kFrom + each * 0.5f, kButtons, each - 6.0f, text(CancelIt)) || escape;
            const bool yes = button(kIdButton + 2, kFrom + each * 2.5f, kButtons, each - 6.0f, text(EraseIt));
            g.sure = !no && !yes && g.asked == g.place;
            answer.what = yes ? Answer::Erase : g.asked != g.place ? Answer::Pick : Answer::None;
            answer.place = yes ? g.place : g.asked;
            return answer;
        }
        const int step = pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, true) || pressed(ImGuiKey_Tab, ImGuiKey_GamepadR1) || pressed(ImGuiKey_GamepadLStickRight) ? 1
            : pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, true) || pressed(ImGuiKey_GamepadL1) || pressed(ImGuiKey_GamepadLStickLeft) ? -1 : -kit.wheel;
        if (step)
        {
            walk(step > 0 ? 1 : -1);
        }
        const int harder = pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown) ? 1 : pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp) ? -1 : 0;
        g.difficulty = (g.difficulty + harder + g.difficulties) % g.difficulties;
        const bool back = button(kIdButton, kFrom + each * 0.5f, kButtons, each - 6.0f, text(BackTo)) || escape;
        g.sure = button(kIdButton + 1, kFrom + each * 1.5f, kButtons, each - 6.0f, text(EraseIt)) || pressed(ImGuiKey_Delete, ImGuiKey_GamepadFaceLeft);
        const bool start = button(kIdButton + 2, kFrom + each * 2.5f, kButtons, each - 6.0f, text(Begin), one->can) || (enter && one->can);
        answer.what = back ? Answer::Back : start ? Answer::Start : g.asked != g.place ? Answer::Pick : Answer::None;
        answer.hero = hero;
        answer.place = g.asked;
        answer.difficulty = g.difficulty;
        return answer;
    }
    const bool wrote = g.writing;
    field(kFrom, kFields, 262.0f);
    if (g.difficulties > 1)
    {
        difficulty(kFrom + 276.0f, kFields, kColumn - 276.0f);
    }
    faces();
    const bool back = button(kIdButton, kFrom + each * 0.5f, kButtons, each - 6.0f, text(BackTo)) || (escape && !wrote);
    const bool import = button(kIdButton + 1, kFrom + each * 1.5f, kButtons, each - 6.0f, text(ImportOne), g.import);
    const bool start = button(kIdButton + 2, kFrom + each * 2.5f, kButtons, each - 6.0f, text(Begin)) || (enter && !wrote);
    if (wrote && (escape || enter))
    {
        g.writing = false;
    }
    if (!g.writing)
    {
        const int step = pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, true) || pressed(ImGuiKey_Tab, ImGuiKey_GamepadR1) || pressed(ImGuiKey_GamepadLStickRight) ? 1
            : pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, true) || pressed(ImGuiKey_GamepadL1) || pressed(ImGuiKey_GamepadLStickLeft) ? -1 : 0;
        if (step)
        {
            turn(step);
        }
        if (g.difficulties > 1 && (pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp) || pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown)))
        {
            g.difficulty = 1 - g.difficulty;
        }
        if (kit.wheel)
        {
            turn(-kit.wheel);
        }
    }
    answer.what = back ? Answer::Back : start ? Answer::Start : import ? Answer::Import : Answer::None;
    answer.hero = g.hero;
    answer.difficulty = g.difficulty;
    answer.name = widen(trimmed(g.typed));
    return answer;
}
