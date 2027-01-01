#include "world_labels.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/names.h"
#include "device_proxy.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "font_shadow.h"
#include "fvf.h"
#include "log.h"
#include "patch.h"
#include "render/crowd.h"
#include "sacred/mouse.h"
#include "sacred/render.h"
#include "sacred/ui.h"
#include "sacred/world.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"
#include "sig.h"
#include "ui/panels/facts_game.h"
#include "ui/panels/signs.h"
#include "ui/ui_canvas.h"
#include "ui/voices.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <mutex>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;

    decltype(Addr::cWorldView_drawOverheadLabels)::Ptr g_orig = nullptr;

    // One of the lines that rise and fade over a place, gold, experience, what a quest wants (RE_NOTES.md "Rising lines"): self +8 bit 0, there is one.
    Thiscall<void(uint8_t* self, IDirect3DDevice7* device, void* driver, int32_t x, int32_t y, float zoom, void* taken)> g_risingAt{};
    decltype(g_risingAt)::Ptr g_origRising = nullptr;
    // What a frame does to one of them: +0x2C its age in seconds, +0x28 its colour with the alpha that goes, +0x24 how much of it goes in a second (60).
    Thiscall<void(uint8_t* self, float seconds)> g_fadeAt{};
    decltype(g_fadeAt)::Ptr g_origFade = nullptr;
    // Where one goes: the first place, going up, down and to the sides from the wanted one, that no line of this frame has yet.
    struct Cell
    {
        int32_t x, y;
        int16_t w, h;
    };
    Thiscall<bool(void* self, const Cell* wanted, int32_t, int32_t, Cell* got)> g_roomAt{};
    decltype(g_roomAt)::Ptr g_origRoom = nullptr;
    // The colour of a thing's name. Its object's +0x14 bit 11: the scripts' QuestItem or MainQuestItem.
    Thiscall<uint32_t(const uint8_t* thing, const void* values)> g_colourAt{};
    decltype(g_colourAt)::Ptr g_origColour = nullptr;
    constexpr uint32_t kOfQuest = 0xFFFF80FF;           // the game's own for the line that rises where one falls
    // For whom a thing is, in the second number of its values: all eight or none, for everybody. How rare it is, 0 to 15, stands in the same number.
    constexpr size_t kValues = 0x118;
    constexpr uint32_t kClasses = 0xC0003F, kOfSet = 0xFF15FF25, kPlain = 0xFFEFEFEF, kMagic = 0xFFA0A0FF, kRare = 0xFFF0E040, kUnique = 0xFFC19A33;
    // What the pointer is over. Called twice a frame, the second time with `writes`: then the name of the thing, or what a sign says, goes beside the pointer, 24 to
    // the right of it and 16 below whatever the size of the screen, and after it the pointer's own picture.
    Thiscall<uint32_t(void* self, IDirect3DDevice7* device, uint32_t writes)> g_pointedAt{};
    decltype(g_pointedAt)::Ptr g_origPointed = nullptr;

    // The name of a thing that lies there: the band behind it is as wide as its old narrow letters would be, and what is written on it is the wide one. The two
    // differ for everything of Ancaria's own, and for some of the game's in its translations.
    Thiscall<const char*(const uint8_t* thing)> g_narrowAt{};
    decltype(g_narrowAt)::Ptr g_origNarrow = nullptr;
    Thiscall<const wchar_t*(const uint8_t* thing)> g_wideAt{};
    Thiscall<int16_t(void* font, const char* text)> g_measureAt{};
    decltype(g_measureAt)::Ptr g_origMeasure = nullptr;

    // The game's pictures by their names: all that have one; the number of one of them, 0: there is none.
    Cdecl<void*()> g_picturesAt{};
    Thiscall<uint32_t(void* pictures, const char* name)> g_pictureAt{};

    const Sig::Entry kSigs[] = {
        {"rising line", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 1C 53 55 56 8B F1 57 F6 46 08 01", 0, Sig::Take::Match, &g_risingAt},   // 0041E590
        {"rising line, a frame older", "83 EC 08 53 56 8B F1 66 8B 5E 08 F6 C3 01 74 ?? D9 44 24 14 D8 46 2C 57", 0, Sig::Take::Match, &g_fadeAt},                      // 0041E520
        {"room for a line", "83 EC 3C 53 8B 5C 24 44 55 56 66 8B 43 08 66 8B 53 0A 8B 33 57 8B 7B 04 66 89 44 24 2C", 0, Sig::Take::Match, &g_roomAt},                  // 006620F0
        {"what the pointer is over", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC F0 00 00 00 53 55 8B E9 56 8B 0D ?? ?? ?? ?? 33 DB 57", 0, Sig::Take::Match,
         &g_pointedAt},     // 00611E70
        {"colour of a thing", "53 55 8B 6C 24 0C 56 57 8B F9 85 ED 75 06 8D AF 18 01 00 00 B9", 0, Sig::Take::Match, &g_colourAt},                                   // 005C13C0
        {"narrow name of a thing", "56 8B F1 8B 46 3C 85 C0 75 31 8B 46 10 8B 0D ?? ?? ?? ?? 50 E8", 0, Sig::Take::Match, &g_narrowAt},                                 // 0044A200
        {"name of a thing", "56 8B F1 8B 46 3C 85 C0 75 33 8B 46 10 8B 0D ?? ?? ?? ?? 50 E8", 0, Sig::Take::Match, &g_wideAt},                                          // 0044A250
        {"width of narrow letters", "53 56 8B 74 24 0C 57 8B 3D ?? ?? ?? ?? 6A 00 6A 00 6A FF 56 6A 01 8B D9 68 E4 04 00 00 FF D7 85 C0 74 12 50 68 ?? ?? ?? ?? 6A FF 56 6A 01 68 E4 04 00 00 FF D7 8B 03 68",
         0, Sig::Take::Match, &g_measureAt},        // 006512B0
        {"the pictures", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 ?? 68 B4 14 00 00", 0, Sig::Take::Match, &g_picturesAt},     // 006569C0
        {"a picture by its name", "8A 87 ?? ?? ?? ?? FF 24 85 ?? ?? ?? ?? 39 1D ?? ?? ?? ?? 75 ?? 68 ?? ?? ?? ?? 8B CD E8", 29, Sig::Take::Rel32, &g_pictureAt},                    // 00657360, from 0040918E
    };

    thread_local bool t_active = false;
    thread_local bool t_keeps = false;
    thread_local bool t_anchored = false;
    thread_local float t_anchorX = 0.0f, t_anchorY = 0.0f;
    thread_local std::vector<uint8_t> t_buffer;
    float g_besideX = 0.0f, g_besideY = 0.0f;
    thread_local bool t_names = false;                  // the game is at the names
    thread_local const uint8_t* t_named = nullptr;      // the thing whose narrow name it has just asked for, and that name
    thread_local const char* t_narrow = nullptr;
    thread_local bool t_rising = false;                 // at a line that rises
    thread_local bool t_pointed = false;                // at what the pointer is over
    bool g_begun = false;                               // between begin() and draw()
    std::vector<DDrawRhi::Names::Quad> g_kept;          // in the game's order: a name's band, then its letters

    float factor()
    {
        if (Config::ui.labelScale > 0.0f)
        {
            return std::clamp(Config::ui.labelScale, 1.0f, 8.0f);
        }
        return std::clamp(static_cast<float>(Resolution::height()) / 1080.0f, 1.0f, 8.0f);
    }

    // The lines that rise: as large beside the screen as on 1024x768. That is how sharp the pages of the letters are (font_shadow.h), too.
    float risingFactor()
    {
        return Config::ui.labelScale > 0.0f ? factor() : std::clamp(static_cast<float>(Resolution::height()) / 768.0f, 1.0f, 8.0f);
    }

    // Larger, from the point (x, y) of the game's screen.
    void place(DDrawRhi::Names::Quad& q, float x, float y, float s, float besideX = g_besideX, float besideY = g_besideY)
    {
        const float high = q.y1 - q.y0;
        q.x0 = x + (q.x0 - x) * s + besideX;
        q.x1 = x + (q.x1 - x) * s + besideX;
        q.y0 = y + (q.y0 - y) * s + besideY;
        q.y1 = y + (q.y1 - y) * s + besideY;
        FontShadow::showTail(q.page, q.y0, q.y1, q.v0, q.v1, high);
    }

    void show(DeviceProxy* proxy, float s)
    {
        proxy->syncBatch();
        DDrawRhi::Names::draw(proxy->real(), g_kept, {s, static_cast<float>(Config::ui.labelBand) * 0.01f, static_cast<float>(Config::ui.labelShadow) * 0.01f});
        g_kept.clear();
    }

    // The sign of what somebody does (004090D0), from its number on.
    IDirectDrawSurface7* signOf(uint16_t number)
    {
        struct Sign
        {
            uint16_t number;
            const char* name;
            uint32_t picture = 0;
            bool asked = false;
        };
        static Sign s_signs[] = {{64, "sim_talk.tga"}, {65, "sim_talk_romance.tga"}, {66, "sim_talk_music.tga"}, {67, "sim_talk_weather.tga"}, {68, "sim_talk_politics.tga"},
            {69, "sim_talk_money.tga"}, {70, "sim_talk_war.tga"}, {71, "sim_talk_gamble.tga"}, {72, "sim_listen.tga"}, {73, "sim_fight.tga"}, {74, "sim_guard.tga"},
            {77, "sim_panic.tga"}, {80, "sim_walk.tga"}, {85, "sim_going_home.tga"}, {89, "sim_farm.tga"}};
        const auto it = std::ranges::find(s_signs, number, &Sign::number);
        cTextureManager* const all = cTextureManager::instance();
        if (it == std::end(s_signs) || !all || !g_picturesAt.address || !g_pictureAt.address)
        {
            return nullptr;
        }
        if (!std::exchange(it->asked, true))
        {
            void* const pictures = g_picturesAt();
            it->picture = pictures ? g_pictureAt(pictures, it->name) : 0;
        }
        const cTexture* const texture = it->picture ? all->get(it->picture) : nullptr;
        return texture ? texture->surface : nullptr;
    }

    struct Rect
    {
        float x0, y0, x1, y1;
        bool meets(const Rect& r) const { return x0 < r.x1 && r.x0 < x1 && y0 < r.y1 && r.y0 < y1; }
    };

    // The people of the towns who are ours have a name, too, written as the game writes its own, and over it the sign of what they are at. Whatever the game named
    // keeps its place: theirs go above it, or are left out.
    void people(IDirect3DDevice7* device)
    {
        static std::vector<Crowd::Named> s_there;
        static std::vector<Rect> s_taken;
        static std::vector<DDrawRhi::Names::Quad> s_signs;
        Crowd::named(s_there);
        cFontManager* const fonts = cFontManager::instance();
        cFont* const font = fonts && fonts->fonts.size() > 1 ? fonts->fonts[1] : nullptr;
        if (s_there.empty() || !font)
        {
            return;
        }
        Voices::names();
        const float s = factor();
        s_taken.clear();
        s_signs.clear();
        for (const DDrawRhi::Names::Quad& q : g_kept)
        {
            if (!q.page)
            {
                const float middle = (q.x0 + q.x1) * 0.5f, half = (q.x1 - q.x0) * 0.5f * s;
                s_taken.push_back({middle - half, q.y1 - (q.y1 - q.y0) * s, middle + half, q.y1});
            }
        }
        bool ours = false;
        {
            std::scoped_lock lock(DDrawRhi::Context::lock());
            ours = Panels::Signs::ready();
        }
        const int16_t high = font->lineHeight(L'A');
        // The nearest first.
        for (auto it = s_there.rbegin(); it != s_there.rend(); ++it)
        {
            const Crowd::Named& who = *it;
            DDrawRhi::Names::Quad sign{0, 0, 0, 0, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu, nullptr, true};
            if (who.sign >= Crowd::kOurs)
            {
                float uv[4];
                sign.sheet = ours ? Panels::Signs::sheet(static_cast<Panels::Signs::Of>(who.sign - Crowd::kOurs), true, uv) : nullptr;
                std::tie(sign.u0, sign.v0, sign.u1, sign.v1) = std::tie(uv[0], uv[1], uv[2], uv[3]);
            }
            else if (who.sign)
            {
                sign.page = signOf(who.sign);
            }
            // As the game's: twenty of the models' units.
            const float side = sign.sheet || sign.page ? std::max(36.5f * who.size, 19.0f * s) : 0.0f, wide = static_cast<float>(font->textWidth(who.name) + 6);
            Rect at{who.x - wide * 0.5f * s, who.y - static_cast<float>(high) * s - side, who.x + wide * 0.5f * s, who.y};
            at.x0 = std::min(at.x0, who.x - side * 0.5f);
            at.x1 = std::max(at.x1, who.x + side * 0.5f);
            bool free = false;
            for (int tries = 0; tries < 4 && !free; ++tries)
            {
                free = true;
                for (const Rect& r : s_taken)
                {
                    if (at.meets(r))
                    {
                        const float up = at.y1 - r.y0 + 1.0f;
                        at.y0 -= up;
                        at.y1 -= up;
                        free = false;
                        break;
                    }
                }
            }
            if (!free || who.y - at.y1 > 2.5f * static_cast<float>(high) * s)
            {
                continue;
            }
            s_taken.push_back(at);
            const float low = std::floor(at.y1), left = std::floor(who.x - wide * 0.5f);
            g_kept.push_back({left, low - static_cast<float>(high), left + wide, low, 0.0f, 0.0f, 1.0f, 1.0f, 0xCF303030u, nullptr});
            const Cell cell{static_cast<int32_t>(left) + 2, static_cast<int32_t>(low) - high - 2, static_cast<int16_t>(wide), high};
            using Write = void(__fastcall*)(cFont*, void*, IDirect3DDevice7*, const Cell*, const wchar_t*, uint32_t, uint32_t);
            reinterpret_cast<Write>(font->vtable->_00[0x18 / sizeof(void*)])(font, nullptr, device, &cell, who.name, 0xFFFFFFFFu, 0);
            if (side > 0.0f)
            {
                sign.x0 = std::floor(who.x - side * 0.5f);
                sign.y0 = std::floor(at.y1 - static_cast<float>(high) * s - side);
                sign.x1 = sign.x0 + side;
                sign.y1 = sign.y0 + side;
                s_signs.push_back(sign);
            }
        }
        g_kept.insert(g_kept.end(), s_signs.begin(), s_signs.end());
    }

    void __fastcall hookLabels(cWorldView* self, void* edx, IDirect3DDevice7* device)
    {
        const bool outer = !t_active;
        if (outer)
        {
            t_keeps = g_begun && Config::ddraw.nvrhi && device && device == DeviceProxy::instance() && DDrawRhi::Names::ready();
            t_active = t_keeps || factor() > 1.001f || g_besideX != 0.0f || g_besideY != 0.0f;
        }
        t_anchored = false;
        t_names = true;
        g_orig(self, edx, device);
        t_names = false;
        t_named = nullptr;
        constexpr uint32_t kShowsNames = 0x4000;        // of +0x10: Alt is down
        if (uint32_t state; outer && t_keeps && (std::memcpy(&state, reinterpret_cast<const uint8_t*>(self) + 0x10, sizeof(state)), state & kShowsNames))
        {
            people(device);
        }
        if (outer)
        {
            t_active = t_keeps = false;
        }
    }

    const char* __fastcall hookNarrow(const uint8_t* thing, void* edx)
    {
        const char* const text = g_origNarrow(thing, edx);
        if (t_names)
        {
            t_named = thing;
            t_narrow = text;
        }
        return text;
    }

    int16_t __fastcall hookMeasure(void* font, void* edx, const char* text)
    {
        const uint8_t* const thing = std::exchange(t_named, nullptr);
        if (const wchar_t* const name = thing && text == t_narrow ? g_wideAt(thing) : nullptr)
        {
            using Measure = int16_t(__fastcall*)(void*, void*, const wchar_t*);
            return (*static_cast<Measure* const*>(font))[0x2C / sizeof(void*)](font, edx, name);
        }
        return g_origMeasure(font, edx, text);
    }

    // The game gives the name of what is for one class the colour of that class, however rare it is, unless its UNIQUE_COLOR is on: a sword worth stopping for looks
    // like any other one. With our windows a name says how good the thing is, on the ground as on its card, and the line below for whom. A rune is only for
    // somebody and keeps that colour.
    uint32_t __fastcall hookColour(const uint8_t* thing, void* edx, const void* values)
    {
        if (t_names && (thing[0x15] & 8))
        {
            return kOfQuest;
        }
        const uint32_t color = g_origColour(thing, edx, values);
        const uint32_t flags = reinterpret_cast<const uint32_t*>(values ? static_cast<const uint8_t*>(values) : thing + kValues)[1];
        if (!Config::ui.panels || !(flags & kClasses) || (flags & kClasses) == kClasses || color == kOfSet || Panels::Live::isRune(*reinterpret_cast<const uint32_t*>(thing + 0x10)))
        {
            return color;
        }
        const uint32_t rare = flags >> 16 & 15;
        return rare < 5 ? kPlain : rare < 12 ? kMagic : rare < 15 ? kRare : kUnique;
    }

    // The game takes a frame's part off a whole number and drops what is left over: at 60 frames a second a line was gone after four seconds or after two, at
    // 165 after one and a half, and with no limit before it could be read. Here it lasts as long as it is meant to, 255 / 60 seconds, however many
    // frames that is.
    void __fastcall hookFade(uint8_t* self, void*, float seconds)
    {
        if (!(self[8] & 1))
        {
            return;
        }
        float& age = *reinterpret_cast<float*>(self + 0x2C);
        uint32_t& colour = *reinterpret_cast<uint32_t*>(self + 0x28);
        // What the whole number of the alpha leaves out of the time before this frame is known from the age: both only ever grow together.
        const float each = *reinterpret_cast<const float*>(self + 0x24);
        const int gone = static_cast<int>(age * each);
        age += seconds;
        const int left = static_cast<int>(colour >> 24) - (static_cast<int>(age * each) - gone);
        if (left < 0)
        {
            self[8] &= ~1;
            return;
        }
        colour = (colour & 0xFFFFFF) | static_cast<uint32_t>(left) << 24;
    }

    // The game keeps the room they had on 1024x768 between them. They grow from the middle of their lower edge (hookRising).
    bool __fastcall hookRoom(void* self, void* edx, const Cell* wanted, int32_t a, int32_t b, Cell* got)
    {
        if (!t_rising || !wanted || !got)
        {
            return g_origRoom(self, edx, wanted, a, b, got);
        }
        const float more = risingFactor() - 1.0f;
        const Cell was = *wanted;
        const int side = static_cast<int>(std::ceil(static_cast<float>(was.w) * more * 0.5f)), up = static_cast<int>(std::ceil(static_cast<float>(was.h) * more));
        const Cell larger{was.x - side, was.y - up, static_cast<int16_t>(was.w + 2 * side), static_cast<int16_t>(was.h + up)};
        Cell found = larger;
        if (!g_origRoom(self, edx, &larger, a, b, &found))
        {
            return false;
        }
        *got = {found.x + side, found.y + up, was.w, was.h};
        return true;
    }

    // The game draws them over the lit world by itself, but as small as on 1024x768 and with nothing round their letters.
    void __fastcall hookRising(uint8_t* self, void* edx, IDirect3DDevice7* device, void* driver, int32_t x, int32_t y, float zoom, void* taken)
    {
        DeviceProxy* const proxy = DeviceProxy::instance();
        const bool ours = (self[8] & 1) && !t_active && Config::ddraw.nvrhi && device && device == proxy && DDrawRhi::Names::ready();
        if (ours)
        {
            g_kept.clear();
            t_active = t_keeps = t_rising = true;
        }
        float& rise = *reinterpret_cast<float*>(self + 0x20);       // pixels a second: as far beside the screen as on 1024x768
        const float was = rise, s = risingFactor();
        if (ours)
        {
            rise = was * s;
        }
        g_origRising(self, edx, device, driver, x, y, zoom, taken);
        if (!ours)
        {
            return;
        }
        rise = was;
        t_active = t_keeps = t_rising = false;
        if (g_kept.empty())
        {
            return;
        }
        float x0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (const DDrawRhi::Names::Quad& q : g_kept)
        {
            x0 = std::min(x0, q.x0);
            x1 = std::max(x1, q.x1);
            y1 = std::max(y1, q.y1);
        }
        for (DDrawRhi::Names::Quad& q : g_kept)
        {
            place(q, std::floor((x0 + x1) * 0.5f), y1, s);
        }
        show(proxy, s);
    }

    // The pointer is as large as the interface, and so lay over the first letters of the name; on a large screen it hid most of it. Here the name begins where the picture
    // of the hand ends (32 pixels of the game's; its own 24 were still under the wrist, a player's report of 1/1/2027), and stays on the screen. It is one alone, and so
    // somewhat larger than those over the things: halfway to the size of the interface it belongs to.
    uint32_t __fastcall hookPointed(void* self, void* edx, IDirect3DDevice7* device, uint32_t writes)
    {
        DeviceProxy* const proxy = DeviceProxy::instance();
        const bool ours = (writes & 0xFF) && !t_active && Config::ddraw.nvrhi && device && device == proxy && DDrawRhi::Names::ready();
        if (ours)
        {
            g_kept.clear();
            t_active = t_keeps = t_pointed = true;
        }
        const uint32_t result = g_origPointed(self, edx, device, writes);
        if (!ours)
        {
            return result;
        }
        t_active = t_keeps = t_pointed = false;
        const cMouse* const mouse = cMouse::instance();
        if (g_kept.empty() || !mouse)
        {
            return result;
        }
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (const DDrawRhi::Names::Quad& q : g_kept)
        {
            x0 = std::min(x0, q.x0);
            y0 = std::min(y0, q.y0);
            x1 = std::max(x1, q.x1);
            y1 = std::max(y1, q.y1);
        }
        constexpr float kEdge = 4.0f, kHand = 34.0f;
        const float away = UiCanvas::gameScale(), s = Config::ui.labelScale > 0.0f ? factor() : std::max(factor(), std::sqrt(factor() * away));
        const float mx = static_cast<float>(UiCanvas::toPhysicalX(mouse->x)), my = static_cast<float>(UiCanvas::toPhysicalY(mouse->y));       // as the game has just read it
        const float wide = (x1 - x0) * s, high = (y1 - y0) * s;
        float left = mx + std::max(x0 - mx, kHand) * away, top = my + (y0 - my) * away;
        if (left + wide > static_cast<float>(Resolution::width()) - kEdge)
        {
            left = std::max(mx - 2.0f * kEdge * s - wide, kEdge);       // to its left, where the hand is not
        }
        top = std::min(top, static_cast<float>(Resolution::height()) - kEdge - high);
        left = std::floor(left);
        top = std::floor(top);
        for (DDrawRhi::Names::Quad& q : g_kept)
        {
            q.x0 += left - x0;
            q.x1 += left - x0;
            q.y0 += top - y0;
            q.y1 += top - y0;
            place(q, left, top, s, 0.0f, 0.0f);
        }
        show(proxy, s);
        return result;
    }
}

void WorldLabels::install()
{
    if (!Addr::cWorldView_drawOverheadLabels)
    {
        return;
    }
    Patch::hook(g_orig, Addr::cWorldView_drawOverheadLabels, &hookLabels, "cWorldView::drawOverheadLabels");
    Sig::resolve(kSigs);
    if (g_risingAt.address)
    {
        Patch::hook(g_origRising, g_risingAt, &hookRising, "a rising line");
    }
    if (g_fadeAt.address)
    {
        Patch::hook(g_origFade, g_fadeAt, &hookFade, "a rising line, a frame older");
    }
    if (g_roomAt.address)
    {
        Patch::hook(g_origRoom, g_roomAt, &hookRoom, "room for a line");
    }
    if (g_pointedAt.address)
    {
        Patch::hook(g_origPointed, g_pointedAt, &hookPointed, "what the pointer is over");
    }
    if (g_colourAt.address)
    {
        Patch::hook(g_origColour, g_colourAt, &hookColour, "the colour of a thing");
    }
    if (g_narrowAt.address && g_wideAt.address && g_measureAt.address)
    {
        Patch::hook(g_origNarrow, g_narrowAt, &hookNarrow, "the narrow name of a thing");
        Patch::hook(g_origMeasure, g_measureAt, &hookMeasure, "the width of narrow letters");
    }
    LOG("WorldLabels: scale {:.2f}", factor());
}

bool WorldLabels::active()
{
    // Between the name and the end of its function the game draws the pointer.
    return t_active && !(t_pointed && DeviceProxy::instance() && DeviceProxy::instance()->uiMode());
}

void WorldLabels::begin()
{
    g_begun = true;
    g_kept.clear();
}

bool WorldLabels::keep(D3DPRIMITIVETYPE type, DWORD fvf, const void* verts, DWORD count, IDirectDrawSurface7* texture)
{
    if (!t_keeps || type != D3DPT_TRIANGLESTRIP || count != 4 || !verts || !Fvf::pretransformed(fvf) || !(fvf & D3DFVF_DIFFUSE) || (texture && !Fvf::texCount(fvf)))
    {
        return false;
    }
    const auto* const bytes = static_cast<const uint8_t*>(verts);
    const UINT stride = Fvf::stride(fvf), uv = texture ? Fvf::texCoordOffset(fvf, 0) : 0;
    const auto corner = [&](DWORD i, UINT offset) { return reinterpret_cast<const float*>(bytes + size_t(i) * stride + offset); };
    // Two corners across from each other are all there is to an upright one.
    for (DWORD i = 0; i < 4; ++i)
    {
        const float *const a = corner(i, 0), *const b = corner(3 - i, 0);
        if (a[0] < b[0] && a[1] < b[1])
        {
            const DWORD other = i ^ 1;
            const float *const c = corner(other, 0), *const d = corner(3 - other, 0);
            if (!((c[0] == a[0] && c[1] == b[1] && d[0] == b[0] && d[1] == a[1]) || (c[0] == b[0] && c[1] == a[1] && d[0] == a[0] && d[1] == b[1])))
            {
                return false;
            }
            const float *const s = texture ? corner(i, uv) : nullptr, *const t = texture ? corner(3 - i, uv) : nullptr;
            g_kept.push_back({a[0], a[1], b[0], b[1], s ? s[0] : 0.0f, s ? s[1] : 0.0f, t ? t[0] : 0.0f, t ? t[1] : 0.0f,
                *reinterpret_cast<const uint32_t*>(corner(i, 16)), texture});
            return true;
        }
    }
    return true;        // nothing of it is to be seen
}

void WorldLabels::draw()
{
    DeviceProxy* const proxy = DeviceProxy::instance();
    g_begun = false;
    if (g_kept.empty() || !proxy)
    {
        return;
    }
    // As scale() has them.
    float x = 0.0f, y = 0.0f;
    bool anchored = false;
    for (DDrawRhi::Names::Quad& q : g_kept)
    {
        if (q.whole)
        {
            continue;           // it is as large as it is to be
        }
        if (!q.page || !anchored)
        {
            x = (q.x0 + q.x1) * 0.5f;
            y = q.y1;
            anchored = true;
        }
        place(q, x, y, factor());
    }
    show(proxy, factor());
}

void WorldLabels::beside(float x, float y)
{
    g_besideX = x;
    g_besideY = y;
}

const void* WorldLabels::scale(const void* verts, DWORD count, DWORD stride, bool textured)
{
    if (!t_active || !verts || count == 0 || stride < 8)
    {
        return verts;
    }
    t_buffer.resize(size_t(stride) * count);
    std::memcpy(t_buffer.data(), verts, t_buffer.size());
    float minX = 1e30f, maxX = -1e30f, maxY = -1e30f;
    for (DWORD i = 0; i < count; ++i)
    {
        const auto* p = reinterpret_cast<const float*>(t_buffer.data() + size_t(i) * stride);
        minX = std::min(minX, p[0]);
        maxX = std::max(maxX, p[0]);
        maxY = std::max(maxY, p[1]);
    }
    if (!textured || !t_anchored)
    {
        t_anchorX = (minX + maxX) * 0.5f;
        t_anchorY = maxY;
        t_anchored = true;
    }
    const float s = factor();
    for (DWORD i = 0; i < count; ++i)
    {
        auto* p = reinterpret_cast<float*>(t_buffer.data() + size_t(i) * stride);
        p[0] = t_anchorX + (p[0] - t_anchorX) * s + g_besideX;
        p[1] = t_anchorY + (p[1] - t_anchorY) * s + g_besideY;
    }
    return t_buffer.data();
}
