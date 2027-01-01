// The book of beasts (codex.h).
#include "ui/panels/codex.h"
#include "controller/keys.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "game/bestiary.h"
#include "game/caravan.h"
#include "game/language.h"
#include "game/script.h"
#include "game/treasures.h"
#include "log.h"
#include "render/device_proxy.h"
#include "render/sounds.h"
#include "sacred/object.h"
#include "settings/config/ui.h"
#include "ui/letters.h"
#include "ui/panels/arrange.h"
#include "ui/panels/brush.h"
#include "ui/panels/quests.h"
#include "ui/panels/steed.h"
#include "ui/panels/words.h"
#include "ui/sheets.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace Panels::Codex
{
    namespace
    {
        using W = Sacred::cUI_Manager::Window;

        // The book in lines of a screen of 1440, from its own corner; its picture is 2560x1524.
        constexpr float kWide = 2080.0f, kHigh = 1238.0f, kTop = 34.0f, kTabOut = 118.0f, kTabIn = 100.0f;
        constexpr float kLeft = 266.0f, kLeftWide = 744.0f, kRight = 1096.0f, kRightWide = 788.0f;
        constexpr float kGridTop = 196.0f, kCellHigh = 176.0f, kFoot = 1112.0f;
        constexpr Color kInk = 0xFF2A1B10, kSepia = 0xFF5F472B, kFaint = 0x995F472B, kRed = 0xFF8E1410, kChosen = 0x33784614, kUnder = 0x1C784614, kBronze = 0xFFC09468;
        constexpr Style paper(float size, float line, Color color, Letters::Face face = Letters::Face::Plain) { return {size, line, color, face, false}; }
        constexpr Style kHead = paper(50.0f, 56.0f, kRed, Letters::Face::Fancy), kBody = paper(25.0f, 30.0f, kInk);

        constexpr float kMini = 192.0f, kBlot = 96.0f;      // of a kin's picture: six of these in a row, and below them twelve of those
        constexpr int kMinis = 6, kBlots = 12, kInksAcross = 6;

        struct Zone
        {
            float x, y, w, h;
            int id;
        };
        std::mutex g_lock;
        std::vector<Zone> g_zones;                  // of what is on the screen
        std::atomic<int> g_clicked{kNothing}, g_turned{0}, g_stepped{0};
        std::atomic<bool> g_open{false}, g_wish{false}, g_leave{false}, g_disc{false};

        // --- The pictures

        struct Slot
        {
            std::vector<std::string> names;
            std::shared_ptr<DDrawRhi::Anc::Reading> reading;
            std::vector<nvrhi::TextureHandle> textures;
        };
        Slot g_book, g_world, g_kin, g_plate;
        struct Inks                                 // of the drawings, put together by another thread
        {
            int number = -2, side = 0;              // -1: all of them, kInksAcross in a row
            std::shared_ptr<::Letters::Picture> comes;
            std::shared_ptr<std::atomic<bool>> done;
            nvrhi::TextureHandle texture;
        };
        Inks g_allInks, g_oneInk;
        bool g_complete = false;

        void drop(nvrhi::TextureHandle& texture)
        {
            if (texture)
            {
                DDrawRhi::Context::forget(texture);
                texture = nullptr;
            }
        }

        void drop(Slot& slot)
        {
            for (nvrhi::TextureHandle& t : slot.textures)
            {
                drop(t);
            }
            slot = {};
        }

        void drop(Inks& inks)
        {
            drop(inks.texture);
            inks = {};
        }

        // One of these pictures, null until it is there. The names of others take the place of the last.
        nvrhi::ITexture* get(Slot& slot, std::vector<std::string> names, size_t which = 0)
        {
            if (slot.names != names)
            {
                drop(slot);
                slot.names = names;
                static const std::wstring s_file = DDrawRhi::Anc::path(L"bestiario.anc", L"ANCARIA_BESTIARIO");
                slot.reading = DDrawRhi::Anc::read("Book of beasts", s_file, names, 0);
            }
            if (slot.reading && slot.reading->state > 0)
            {
                for (size_t i = 0; i < slot.reading->pictures.size(); ++i)
                {
                    slot.textures.push_back(DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), slot.reading->pictures[i], "book of beasts"));
                }
                slot.reading = nullptr;
            }
            nvrhi::ITexture* const t = which < slot.textures.size() ? slot.textures[which].Get() : nullptr;
            g_complete = g_complete && (t || (slot.reading && slot.reading->state < 0));
            return t;
        }

        nvrhi::ITexture* get(Inks& inks, int number, int side)
        {
            if (inks.done && inks.done->load())
            {
                drop(inks.texture);
                inks.texture = ::Letters::texture(*inks.comes, "drawings");
                inks.comes = nullptr;
                inks.done = nullptr;
            }
            if (!inks.done && (inks.number != number || inks.side != side) && side >= 16)
            {
                drop(inks.texture);
                inks.number = number;
                inks.side = side;
                inks.comes = std::make_shared<::Letters::Picture>();
                inks.done = std::make_shared<std::atomic<bool>>(false);
                try
                {
                    std::thread([picture = inks.comes, done = inks.done, number, side] {
                        try
                        {
                            *picture = Sheets::ink(number, side, kInksAcross);
                        }
                        catch (const std::bad_alloc&)
                        {
                            *picture = {};
                        }
                        done->store(true);
                    }).detach();
                }
                catch (const std::system_error&)
                {
                    inks.done->store(true);
                }
            }
            g_complete = g_complete && !inks.done;
            return inks.done ? nullptr : inks.texture.Get();
        }

        // --- The pages

        int firstOf(int kin)
        {
            const std::span<const Bestiary::Beast> all = Bestiary::all();
            return static_cast<int>(std::ranges::find(all, static_cast<Bestiary::Kin>(kin), &Bestiary::Beast::kin) - all.begin());
        }
        int countOf(int kin) { return static_cast<int>(std::ranges::count(Bestiary::all(), static_cast<Bestiary::Kin>(kin), &Bestiary::Beast::kin)); }

        std::wstring percent(float value)
        {
            const int tenths = static_cast<int>(std::lround(value * 10.0f));
            const bool point = Words::used() == 0 || Words::used() == 10;       // English and Japanese
            return std::to_wstring(tenths / 10) + (tenths % 10 ? (point ? L"." : L",") + std::to_wstring(tenths % 10) : std::wstring());
        }

        std::wstring roman(int n)
        {
            constexpr std::pair<int, const wchar_t*> kSigns[] = {{10, L"X"}, {9, L"IX"}, {5, L"V"}, {4, L"IV"}, {1, L"I"}};
            std::wstring out;
            for (const auto& [value, sign] : kSigns)
            {
                for (; n >= value; n -= value)
                {
                    out += sign;
                }
            }
            return out;
        }

        Color faded(Color c, int of16) { return (c & 0x00FFFFFFu) | static_cast<Color>(static_cast<int>(c >> 24) * std::clamp(of16, 0, 16) / 16) << 24; }

        struct Drawer
        {
            const Shown& what;
            std::vector<Zone> zones;

            void zone(float x, float y, float w, float h, int id)
            {
                const std::array<float, 4> b = Draw::onScreen(x, y, w, h);
                zones.push_back({b[0], b[1], b[2], b[3], id});
            }

            // As large as fits into the box, on its lower edge or in its middle.
            void within(nvrhi::ITexture* t, float x, float y, float w, float h, Color tint, bool stands)
            {
                const nvrhi::TextureDesc& d = t->getDesc();
                const float k = std::min(w / static_cast<float>(d.width), h / static_cast<float>(d.height)), pw = k * static_cast<float>(d.width), ph = k * static_cast<float>(d.height);
                Draw::picture(t, x + 0.5f * (w - pw), y + (stands ? h - ph - 0.40f * std::max(0.0f, h - ph) : 0.5f * (h - ph)), pw, ph, 0.0f, 0.0f, 1.0f, 1.0f, tint);
            }

            void paragraph(std::wstring_view s, float x, float y, float w, const Style& style)
            {
                for (const std::wstring& line : Draw::wrap(s, style, w))
                {
                    Draw::textCenter(line, x, y, w, style);
                    y += style.line;
                }
            }

            // As the one on the disc that opens the book: here is something he hasn't looked at.
            void fresh(float x, float y)
            {
                Draw::layer();
                Draw::disc(x, y, 10.0f, 0xFF15130F);
                Draw::disc(x, y, 8.0f, 0xFFE9B04A);
            }

            // Leather, each with a ribbon of its own; the open one is of the paper of the pages.
            void tabs(nvrhi::ITexture* book)
            {
                constexpr Color kRibbons[kChapters] = {0xFFB08C4E, 0xFF9C5F3A, 0xFF8E9440, 0xFF5F7F3C, 0xFF8C8A84, 0xFF7FA6B4, 0xFFB4743C, 0xFF6478A0, 0xFF4F8C5C, 0xFFB04630, 0xFF962A2C, 0xFFD0A83C};
                constexpr float kFrom = 66.0f, kStep = 91.5f, kTabHigh = 80.0f;
                for (int i = 0; i < kChapters; ++i)
                {
                    const bool here = i == what.chapter, over = what.over == kChapter + i;
                    const float out = here ? kTabOut + 14.0f : over ? kTabOut + 6.0f : kTabOut, x = -out, y = kFrom + kStep * static_cast<float>(i), w = out + kTabIn;
                    Draw::fill(x + 4.0f, y + 6.0f, w - 4.0f, kTabHigh, 0x73000000);
                    if (here)
                    {
                        const float u = 0.17f, v = 0.14f + 0.055f * static_cast<float>(i);
                        Draw::picture(book, x, y, w, kTabHigh, u, v, u + w / kWide, v + kTabHigh / kHigh, 0xFFE8D2A8);
                        Draw::shade(x, y, w, kTabHigh, 0x20FFF2D0, 0x20FFF2D0, 0x40402008, 0x40402008);
                    }
                    else
                    {
                        Draw::leather(x, y, w, kTabHigh);
                        Draw::shade(x, y, w, kTabHigh, 0x1CFFE0B0, 0x1CFFE0B0, 0x48000000, 0x48000000);
                    }
                    const Color edge = here ? 0xFF6E4A26 : over ? 0xFFB48A54 : 0xFF7A5A36;
                    Draw::fill(x + 5.0f, y + 5.0f, 7.0f, kTabHigh - 10.0f, kRibbons[i]);
                    Draw::shade(x + 5.0f, y + 5.0f, 7.0f, kTabHigh - 10.0f, 0x30FFFFFF, 0x60000000, 0x90000000, 0x50000000);
                    Draw::rule(x, y, w, edge, 2.0f);
                    Draw::rule(x, y + kTabHigh - 2.0f, w, edge, 2.0f);
                    Draw::fill(x, y, 2.0f, kTabHigh, edge);
                    // Under the pages.
                    Draw::shade(x + w - 30.0f, y, 30.0f, kTabHigh, 0x00000000, 0xB0100804, 0xB0100804, 0x00000000);
                    const wchar_t* const name = Words::of(static_cast<Word>(static_cast<int>(Word::KinAnimals) + i));
                    const float room = w - 40.0f;
                    Style style = here ? paper(24.0f, 27.0f, kRed) : Style{24.0f, 27.0f, over ? Ink::White : Color(0xFFDCC8A0)};
                    std::vector<std::wstring> lines = Draw::wrap(name, style, room);
                    if (lines.size() > 2)
                    {
                        style = style.at(20.0f, 23.0f);
                        lines = Draw::wrap(name, style, room);
                    }
                    float at = y + 0.5f * (kTabHigh - style.line * static_cast<float>(lines.size()));
                    for (const std::wstring& line : lines)
                    {
                        Draw::text(line, x + 21.0f, at, Draw::fit(line, style, room));
                        at += style.line;
                    }
                    if (what.fresh >> i & 1u)
                    {
                        fresh(x + 4.0f, y + 6.0f);
                    }
                    zone(x, y, w, kTabHigh, kChapter + i);
                }
            }

            void arrow(float x, float y, bool forward, bool over)
            {
                const float s = forward ? 1.0f : -1.0f;
                Draw::shape({{x - 9.0f * s, y - 17.0f}, {x - 3.5f * s, y - 20.0f}, {x + 14.0f * s, y}, {x - 3.5f * s, y + 20.0f}, {x - 9.0f * s, y + 17.0f}, {x + 4.5f * s, y}}, over ? kRed : kSepia);
            }

            // One below the other: beside the picture, however wide it is.
            void rankMarks(float x, float y, int rank)
            {
                for (int i = 0; i < Bestiary::kRanks; ++i)
                {
                    const float cy = y + 13.0f * static_cast<float>(Bestiary::kRanks - 1 - i);
                    Draw::shape({{x, cy - 5.6f}, {x + 5.6f, cy}, {x, cy + 5.6f}, {x - 5.6f, cy}}, i < rank ? kRed : 0x4D5F472B);
                }
            }

            void leftPage()
            {
                const bool drawings = what.chapter == kDrawings;
                Draw::textCenter(Words::of(static_cast<Word>(static_cast<int>(Word::KinAnimals) + what.chapter)), kLeft, 80.0f, kLeftWide, kHead);
                Draw::piece(Piece::BookFlourish, kLeft + 0.5f * (kLeftWide - 566.0f), 138.0f, 0.0f, 0.0f, kBronze);
                const int across = drawings ? kDrawingsAcross : kAcross;
                const float wide = kLeftWide / static_cast<float>(across), high = drawings ? kCellHigh * kDown / kDrawingsDown : kCellHigh;
                nvrhi::ITexture* const t = drawings ? get(g_allInks, -1, std::clamp(static_cast<int>(150.0f * Draw::scale()), 96, 220)) : get(g_kin, {"fam" + std::to_string(what.chapter)});
                const int first = drawings ? 0 : firstOf(what.chapter);
                for (size_t i = 0; i < what.cells.size(); ++i)
                {
                    const Cell& c = what.cells[i];
                    const float x = kLeft + wide * static_cast<float>(i % static_cast<size_t>(across)), y = kGridTop + high * static_cast<float>(i / static_cast<size_t>(across));
                    if (c.id == what.chosen.id || c.id == what.over)
                    {
                        Draw::fill(x + 3.0f, y + 1.0f, wide - 6.0f, high - 4.0f, c.id == what.chosen.id ? kChosen : kUnder);
                    }
                    zone(x + 2.0f, y, wide - 4.0f, high - 2.0f, c.id);
                    const Style small = paper(20.5f, 21.5f, c.boss ? kRed : kInk);
                    const float middle = x + 0.5f * wide;
                    if (drawings)
                    {
                        const float side = high - 28.0f;
                        if (t && c.rank)
                        {
                            const nvrhi::TextureDesc& d = t->getDesc();
                            const float cell = static_cast<float>(d.width) / kInksAcross, u = cell * static_cast<float>(c.id % kInksAcross), v = cell * static_cast<float>(c.id / kInksAcross);
                            Draw::picture(t, middle - 0.5f * side, y + 2.0f, side, side, u / static_cast<float>(d.width), v / static_cast<float>(d.height),
                                (u + cell) / static_cast<float>(d.width), (v + cell) / static_cast<float>(d.height), c.rank > 1 ? 0xB0FFFFFF : 0xFFFFFFFF);
                        }
                        else if (!c.rank)
                        {
                            Draw::textCenter(L"?", x, y + 0.5f * side - 32.0f, wide, paper(56.0f, 64.0f, 0x66402C18, Letters::Face::Fancy));
                        }
                        if (c.rank > 1)
                        {
                            tick(middle + 0.5f * side - 6.0f, y + side - 10.0f, 1.3f);
                        }
                        Draw::textCenter(roman(c.id + 1), x, y + side + 1.0f, wide, small.in(c.rank ? kInk : kFaint));
                        continue;
                    }
                    const float side = 126.0f;
                    const int k = c.id - first;
                    if (t)
                    {
                        const nvrhi::TextureDesc& d = t->getDesc();
                        const float w = static_cast<float>(d.width), h = static_cast<float>(d.height);
                        const bool known = !c.name.empty();
                        const float cell = known ? kMini : kBlot, u = cell * static_cast<float>(k % (known ? kMinis : kBlots));
                        const float below = kMini * static_cast<float>((countOf(what.chapter) + kMinis - 1) / kMinis);
                        const float v = known ? kMini * static_cast<float>(k / kMinis) : below + kBlot * static_cast<float>(k / kBlots);
                        Draw::picture(t, middle - 0.5f * side, y + 3.0f, side, side, (u + 0.5f) / w, (v + 0.5f) / h, (u + cell - 0.5f) / w, (v + cell - 0.5f) / h, known ? 0xFFFFFFFF : 0xB8FFFFFF);
                    }
                    if (c.name.empty())
                    {
                        Draw::layer();
                        Draw::textCenter(L"?", x, y + 46.0f, wide, paper(58.0f, 66.0f, 0xCCE8D9B4, Letters::Face::Fancy));
                        continue;
                    }
                    rankMarks(x + 15.0f, y + 18.0f, c.rank);
                    if (c.fresh)
                    {
                        fresh(x + wide - 20.0f, y + 19.0f);
                    }
                    std::vector<std::wstring> lines = Draw::wrap(c.name, small, wide - 10.0f);
                    Style style = small;
                    if (lines.size() > 2)
                    {
                        style = paper(18.0f, 20.5f, small.color);
                        lines = Draw::wrap(c.name, style, wide - 8.0f);
                    }
                    if (lines.size() > 2)
                    {
                        lines.resize(2);
                        lines[1] += L"...";
                    }
                    float at = y + 129.0f + (lines.size() < 2 ? 0.5f * style.line : 0.0f);
                    for (const std::wstring& line : lines)
                    {
                        Draw::textCenter(line, x, at, wide, Draw::fit(line, style, wide - 6.0f));
                        at += style.line;
                    }
                }
                std::wstring foot = Words::with(drawings ? Word::SheetsFound : Word::KnownOf, std::to_wstring(what.known), std::to_wstring(what.of));
                if (what.leaves > 1)
                {
                    foot += L"  \xB7  " + std::to_wstring(what.leaf + 1) + L"/" + std::to_wstring(what.leaves);
                    arrow(kLeft + 30.0f, kFoot + 17.0f, false, what.over == kBefore);
                    arrow(kLeft + kLeftWide - 30.0f, kFoot + 17.0f, true, what.over == kNext);
                    if (what.freshBefore)
                    {
                        fresh(kLeft + 54.0f, kFoot + 2.0f);
                    }
                    if (what.freshNext)
                    {
                        fresh(kLeft + kLeftWide - 54.0f, kFoot + 2.0f);
                    }
                    zone(kLeft, kFoot - 14.0f, 70.0f, 62.0f, kBefore);
                    zone(kLeft + kLeftWide - 70.0f, kFoot - 14.0f, 70.0f, 62.0f, kNext);
                }
                Draw::textCenter(foot, kLeft + 70.0f, kFoot, kLeftWide - 140.0f, paper(25.0f, 34.0f, kSepia));
            }

            void tick(float x, float y, float k)
            {
                const auto at = [&](float ax, float ay) { return Draw::Point{x + ax * k, y + ay * k}; };
                Draw::shape({at(-8.0f, 0.5f), at(-5.2f, -2.3f), at(-1.6f, 1.8f), at(6.0f, -7.6f), at(8.8f, -5.2f), at(-1.6f, 7.4f)}, kRed);
            }

            // How well he knows it: four ranks, each as long as the others however many it takes.
            void ranks(float x, float y, float w)
            {
                const bool boss = what.chosen.boss;
                const float each = w / Bestiary::kRanks, high = 17.0f;
                for (int r = 0; r < Bestiary::kRanks; ++r)
                {
                    const uint32_t from = Bestiary::kFrom[boss][r], to = r + 1 < Bestiary::kRanks ? Bestiary::kFrom[boss][r + 1] : Bestiary::kFull[boss] + 1;
                    // Reached is reached: that much is to be seen of it.
                    const float part = what.slain < from ? 0.0f : std::clamp(static_cast<float>(what.slain - from + 1) / static_cast<float>(to - from), 0.05f, 1.0f);
                    const float left = x + each * static_cast<float>(r) + 1.5f, wide = each - 3.0f;
                    const bool reached = part > 0.0f;
                    Draw::fill(left, y, wide, high, 0x2B5F472B);
                    Draw::fill(left, y, wide * part, high, 0xE08E1410);
                    Draw::fill(left, y, wide * part, 5.0f, 0x30FFE0C0);
                    Draw::rule(left, y, wide, 0xB05F472B, 1.5f);
                    Draw::rule(left, y + high - 1.5f, wide, 0xB05F472B, 1.5f);
                    Draw::fill(left, y, 1.5f, high, 0xB05F472B);
                    Draw::fill(left + wide - 1.5f, y, 1.5f, high, 0xB05F472B);
                    Draw::textCenter(L"+" + percent(Bestiary::kHarder[r + 1]) + L"%", left, y + high + 3.0f, wide, paper(23.0f, 26.0f, reached ? kRed : kFaint));
                    Draw::textCenter(Words::with(Word::RankFrom, std::to_wstring(from)), left, y + high + 27.0f, wide, paper(18.0f, 21.0f, reached ? kSepia : kFaint));
                }
            }

            void beastPage()
            {
                const Cell& c = what.chosen;
                const Color tint = faded(0xFFFFFFFF, what.ink);
                if (c.name.empty())
                {
                    Draw::textCenter(Words::of(Word::UnknownBeast), kRight, 80.0f, kRightWide, kHead.in(kSepia));
                    Draw::piece(Piece::BookFlourish, kRight + 0.5f * (kRightWide - 566.0f), 138.0f, 0.0f, 0.0f, kBronze);
                    if (nvrhi::ITexture* const t = get(g_kin, {"fam" + std::to_string(what.chapter)}))
                    {
                        const nvrhi::TextureDesc& d = t->getDesc();
                        const int k = c.id - firstOf(what.chapter);
                        const float w = static_cast<float>(d.width), h = static_cast<float>(d.height), u = kBlot * static_cast<float>(k % kBlots);
                        const float v = kMini * static_cast<float>((countOf(what.chapter) + kMinis - 1) / kMinis) + kBlot * static_cast<float>(k / kBlots);
                        Draw::picture(t, kRight + 0.5f * (kRightWide - 520.0f), 270.0f, 520.0f, 520.0f, (u + 0.5f) / w, (v + 0.5f) / h, (u + kBlot - 0.5f) / w, (v + kBlot - 0.5f) / h, faded(0xB8FFFFFF, what.ink));
                    }
                    Draw::layer();
                    Draw::textCenter(L"?", kRight, 446.0f, kRightWide, paper(230.0f, 260.0f, faded(0xCCE8D9B4, what.ink), Letters::Face::Fancy));
                    paragraph(Words::of(Word::UnknownSays), kRight + 90.0f, 860.0f, kRightWide - 180.0f, paper(27.0f, 34.0f, kSepia));
                    return;
                }
                Draw::textCenter(c.name, kRight, 80.0f, kRightWide, Draw::fit(c.name, kHead.in(c.boss ? kRed : kInk), kRightWide));
                Draw::piece(Piece::BookFlourish, kRight + 0.5f * (kRightWide - 566.0f), 138.0f, 0.0f, 0.0f, kBronze);
                std::wstring line = Words::of(static_cast<Word>(static_cast<int>(Word::KinAnimals) + what.chapter));
                if (what.level)
                {
                    line += L"  \xB7  " + Words::with(Word::HighestLevel, std::to_wstring(what.level));
                }
                Draw::textCenter(line, kRight, 188.0f, kRightWide, paper(24.0f, 30.0f, kSepia));
                char name[8];
                std::snprintf(name, sizeof(name), "%03d", c.id);
                if (nvrhi::ITexture* const t = get(g_plate, {name}))
                {
                    within(t, kRight + 14.0f, 226.0f, kRightWide - 28.0f, 590.0f, tint, true);
                }

                constexpr float kLand = 206.0f, kNumbers = kRightWide - kLand - 34.0f, kY = 842.0f;
                Draw::text(Words::with(Word::Slain, std::to_wstring(what.slain)), kRight, kY, paper(36.0f, 42.0f, kInk, Letters::Face::Fancy));
                ranks(kRight, kY + 54.0f, kNumbers);
                const int rank = c.rank;
                const uint32_t full = Bestiary::kFull[c.boss];
                float y = kY + 134.0f;
                const std::wstring says = Words::with(Word::HarderOn, percent(Bestiary::kHarder[rank]));
                const Style red = paper(26.0f, 31.0f, kRed);
                for (const std::wstring& l : Draw::wrap(says, red, kNumbers))
                {
                    Draw::text(l, kRight, y, red);
                    y += red.line;
                }
                const std::wstring next = rank < Bestiary::kRanks ? Words::with(Word::StillTo, std::to_wstring(Bestiary::kFrom[c.boss][rank] - what.slain), percent(Bestiary::kHarder[rank + 1]))
                    : what.slain < full ? Words::with(Word::StillToEnd, std::to_wstring(full - what.slain)) : std::wstring(Words::of(Word::Mastered));
                for (const std::wstring& l : Draw::wrap(next, kBody.in(kSepia), kNumbers))
                {
                    Draw::text(l, kRight, y, kBody.in(kSepia));
                    y += kBody.line;
                }
                land(kRight + kRightWide - kLand, kY + 8.0f, kLand, c.id);
            }

            // Where it lives.
            void land(float x, float y, float w, int beast)
            {
                const float h = w * 2816.0f / 2048.0f;
                if (!what.placed)
                {
                    paragraph(Words::of(Word::OffMap), x - 6.0f, y + 60.0f, w + 12.0f, paper(22.0f, 27.0f, kSepia));
                    return;
                }
                nvrhi::ITexture* const map = get(g_world, {"mappina", "luoghi"});
                nvrhi::ITexture* const places = get(g_world, {"mappina", "luoghi"}, 1);
                if (!map || !places)
                {
                    return;
                }
                Draw::fill(x + 3.0f, y + 4.0f, w, h, 0x40201004);
                Draw::picture(map, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f);
                Draw::fill(x, y, w, h, 0x48EBD9B4);        // paler, so that the red is seen
                const float u = static_cast<float>(beast % 16) / 16.0f, v = static_cast<float>(beast / 16) / 16.0f;
                Draw::picture(places, x, y, w, h, u, v, u + 1.0f / 16.0f, v + 1.0f / 16.0f);
                Draw::rule(x, y, w, 0xC02A1B10, 2.0f);
                Draw::rule(x, y + h - 2.0f, w, 0xC02A1B10, 2.0f);
                Draw::fill(x, y, 2.0f, h, 0xC02A1B10);
                Draw::fill(x + w - 2.0f, y, 2.0f, h, 0xC02A1B10);
            }

            void drawingPage()
            {
                const Cell& c = what.chosen;
                const std::wstring name = Words::with(Word::SheetName, roman(c.id + 1));
                Draw::textCenter(c.rank ? name : Words::of(Word::SheetMissing), kRight, 80.0f, kRightWide, kHead.in(c.rank ? kInk : kSepia));
                Draw::piece(Piece::BookFlourish, kRight + 0.5f * (kRightWide - 566.0f), 138.0f, 0.0f, 0.0f, kBronze);
                if (!c.rank)
                {
                    Draw::textCenter(L"?", kRight, 400.0f, kRightWide, paper(230.0f, 260.0f, 0x55402C18, Letters::Face::Fancy));
                    paragraph(Words::of(Word::SheetMissingSays), kRight + 90.0f, 860.0f, kRightWide - 180.0f, paper(27.0f, 34.0f, kSepia));
                    return;
                }
                if (!what.town.empty())
                {
                    Draw::textCenter(Words::with(Word::SheetNear, what.town), kRight, 188.0f, kRightWide, paper(26.0f, 32.0f, kSepia));
                }
                constexpr float kSide = 740.0f;
                if (nvrhi::ITexture* const t = get(g_oneInk, c.id, static_cast<int>(std::lround(std::min(kSide * Draw::scale(), 1024.0f)))))
                {
                    Draw::picture(t, kRight + 0.5f * (kRightWide - kSide), 224.0f, kSide, kSide, 0.0f, 0.0f, 1.0f, 1.0f, faded(c.rank > 1 ? 0xD0FFFFFF : 0xFFFFFFFF, what.ink));
                }
                if (c.rank > 1)
                {
                    const std::wstring dug = Words::of(Word::SheetDug);
                    const Style red = paper(30.0f, 38.0f, kRed);
                    const float w = Draw::wide(dug, red);
                    tick(kRight + 0.5f * (kRightWide - w) - 16.0f, 1022.0f, 1.8f);
                    Draw::textCenter(dug, kRight + 8.0f, 1000.0f, kRightWide, red);
                }
                else
                {
                    paragraph(Words::of(Word::SheetFind), kRight + 40.0f, 990.0f, kRightWide - 80.0f, paper(25.0f, 31.0f, kSepia));
                }
            }

            void all()
            {
                const float w = static_cast<float>(what.width), h = static_cast<float>(what.height), k = std::min(h / 1440.0f, w / (kWide + kTabOut + 60.0f)) * std::min(1.0f, what.by);
                Draw::place(0.0f, 0.0f, 1.0f);
                Draw::fill(0.0f, 0.0f, w, h, 0x80000000);
                zone(0.0f, 0.0f, w, h, kClose);
                Draw::place(std::floor(0.5f * (w - (kWide + kTabOut) * k) + kTabOut * k), std::floor(std::max(kTop * h / 1440.0f, 0.5f * (h * 0.93f - kHigh * k))), k);
                nvrhi::ITexture* const book = get(g_book, {"libro"});
                if (!book)
                {
                    return;
                }
                for (int i = 7; i > 0; --i)
                {
                    const float out = 7.0f * static_cast<float>(i);
                    Draw::fill(-out + 6.0f, -out + 14.0f, kWide + 2.0f * out, kHigh + 2.0f * out, 0x12000000);
                }
                Draw::picture(book, 0.0f, 0.0f, kWide, kHigh, 0.0f, 0.0f, 1.0f, 1.0f);
                zone(0.0f, 0.0f, kWide, kHigh, kPage);
                Draw::layer();
                tabs(book);
                Draw::layer();
                leftPage();
                Draw::layer();
                what.chapter == kDrawings ? drawingPage() : beastPage();
                // A cross to close it, in the corner of the right-hand page.
                const float x = kRight + kRightWide + 8.0f, y = 74.0f;
                const Color c = what.over == kCross ? kRed : kSepia;
                for (const float s : {1.0f, -1.0f})
                {
                    Draw::shape({{x - 11.0f, y - 11.0f * s - 2.0f}, {x - 11.0f + 2.0f, y - 11.0f * s - 2.0f * s}, {x + 11.0f + 1.5f, y + 11.0f * s}, {x + 11.0f - 1.5f, y + 11.0f * s + 2.5f}}, c);
                }
                zone(x - 24.0f, y - 24.0f, 48.0f, 48.0f, kCross);
            }
        };

        std::vector<Zone> lay(const Shown& what, Recording& to)
        {
            Drawer d{what, {}};
            g_complete = true;
            Draw::start(to);
            d.all();
            Draw::finish();
            return std::move(d.zones);
        }

        // --- The game's

        constexpr float kTile = 53.66563f;                  // a tile's edge, in the world's units
        constexpr float kDiscX = 30.0f, kDiscY = 98.0f, kDiscRadius = 27.0f, kOtherDisc = 62.0f;        // above the quests (quests.h), in lines
        constexpr DWORD kSays = 6500, kComes = 260, kKept = 40000;                  // milliseconds: what is new is told, ink comes, pictures stay after the book was closed
        constexpr uint32_t kOpens = 7107, kTurns = 7106;    // sound.pak: a page is turned, one of the game's own book

        struct Marked
        {
            bool over = false, waits = false, beside = false;       // the mount's disc is there, too
            std::wstring name, says;                        // what is new
            uint8_t key = 0;                                // that opens it
            int bright = 0;                                 // of 16
            float scale = 1.0f, x = 0.0f, y = 0.0f;
            bool operator==(const Marked&) const = default;
        };

        struct
        {
            const void* hero = nullptr;
            int chapter = 0, leaf = 0, beast = -1, drawing = -1;
            uint32_t windows = 0;                           // those of the game that were there when it was opened
            DWORD closed = 0, turned = 0;                   // when it was closed; when the picture on the right was there first
            int inked = -1;                                 // ... of which one: chapter * 1000 + number
            Shown shown;
            Recording drawn;
            std::vector<Zone> zones;
            bool anew = false, atMap = false;               // the small map was drawn since the last frame
            // The disc.
            bool waits = false;                             // something new he hasn't looked at
            Bestiary::News news;
            DWORD told = 0;                                 // since when that is told
            Marked marked;
            std::wstring key;
            Recording disc;
            std::vector<Zone> discZones;
        } g;

        const Zone* zoneAt(float x, float y)                // g_lock held; the last one lies on top
        {
            for (auto z = g_zones.rbegin(); z != g_zones.rend(); ++z)
            {
                if (x >= z->x && y >= z->y && x < z->x + z->w && y < z->y + z->h)
                {
                    return &*z;
                }
            }
            return nullptr;
        }

        void put(std::vector<Zone> now)
        {
            std::scoped_lock lock(g_lock);
            g_zones = std::move(now);
        }

        int underMouse()
        {
            float x = 0.0f, y = 0.0f;
            UiCanvas::cursor(x, y);
            std::scoped_lock lock(g_lock);
            const Zone* const zone = zoneAt(x, y);
            return zone ? zone->id : kNothing;
        }

        uint32_t windowsNow()
        {
            uint32_t now = 0;
            for (int i = 0; i < static_cast<int>(W::count) && i < 32; ++i)
            {
                const W w = static_cast<W>(i);
                now |= w != W::taskbar && w != W::minimap && w != W::overviewMap && w != W::console && w != W::netPortraits && UiState::shown(w) ? 1u << i : 0u;
            }
            return now;
        }

        int leavesOf(int chapter) { return chapter == kDrawings ? 1 : (countOf(chapter) + kOnPage - 1) / kOnPage; }

        // Of a chapter the beast that is open: the last one looked at, else the first he knows.
        int openAt(int chapter)
        {
            const int first = firstOf(chapter), count = countOf(chapter);
            if (g.beast >= first && g.beast < first + count)
            {
                return g.beast;
            }
            for (int i = first; i < first + count; ++i)
            {
                if (Bestiary::tally(i).slain)
                {
                    return i;
                }
            }
            return first;
        }

        void turnTo(int chapter, int beast)
        {
            g.chapter = std::clamp(chapter, 0, kChapters - 1);
            if (g.chapter == kDrawings)
            {
                g.leaf = 0;
                const uint32_t found = Treasures::given() | Treasures::dug();
                g.drawing = g.drawing >= 0 ? g.drawing : found ? std::countr_zero(found) : 0;
                return;
            }
            g.beast = beast >= 0 ? beast : openAt(g.chapter);
            g.leaf = (g.beast - firstOf(g.chapter)) / kOnPage;
        }

        // The page on the right was open, and now another one is, or none.
        void leavePage()
        {
            if (g.chapter != kDrawings && g.beast >= 0)
            {
                Bestiary::looked(g.beast);
            }
        }

        void close()
        {
            if (g_open.exchange(false))
            {
                leavePage();
                g.closed = GetTickCount();
                Sounds::play(kTurns, 0.92f, 0.5f);
            }
            put({});
        }

        void openIt()
        {
            g_open = true;
            g_clicked = kNothing;
            g_turned = 0;
            g.windows = windowsNow();
            g.inked = -1;
            // Where there is something new, there; else where it was left, at first at the beast he has slain most of.
            if (g.waits && g.news.beast >= 0)
            {
                turnTo(static_cast<int>(Bestiary::all()[static_cast<size_t>(g.news.beast)].kin), g.news.beast);
            }
            else if (g.beast < 0 && g.chapter != kDrawings)
            {
                uint32_t most = 0;
                int best = 0;
                for (int i = 0; i < static_cast<int>(Bestiary::all().size()); ++i)
                {
                    if (const uint32_t slain = Bestiary::tally(i).slain; slain > most)
                    {
                        most = slain;
                        best = i;
                    }
                }
                turnTo(static_cast<int>(Bestiary::all()[static_cast<size_t>(best)].kin), best);
            }
            g.waits = false;
            g.told = 0;
            Sounds::play(kOpens, 0.9f, 0.7f);
        }

        void clicked(int id)
        {
            if (id >= kChapter)
            {
                if (id - kChapter != g.chapter)
                {
                    leavePage();
                    turnTo(id - kChapter, -1);
                    Sounds::play(kOpens, 1.0f, 0.6f);
                }
            }
            else if (id >= 0)
            {
                int& at = g.chapter == kDrawings ? g.drawing : g.beast;
                if (at != id)
                {
                    leavePage();
                    at = id;
                    Sounds::play(kTurns, 1.0f, 0.55f);
                }
            }
            else if (id == kNext || id == kBefore)
            {
                const int leaves = leavesOf(g.chapter);
                if (leaves > 1)
                {
                    g.leaf = (g.leaf + (id == kNext ? 1 : leaves - 1)) % leaves;
                    Sounds::play(kOpens, 1.0f, 0.6f);
                }
            }
            else if (id == kClose || id == kCross)
            {
                close();
            }
        }

        // The wheel goes leaf by leaf through all of the book.
        void turn(int by)
        {
            for (; by != 0; by -= by > 0 ? 1 : -1)
            {
                const int leaf = g.leaf + (by > 0 ? 1 : -1);
                if (leaf >= 0 && leaf < leavesOf(g.chapter))
                {
                    g.leaf = leaf;
                    continue;
                }
                const int chapter = g.chapter + (by > 0 ? 1 : -1);
                if (chapter < 0 || chapter >= kChapters)
                {
                    return;
                }
                leavePage();
                turnTo(chapter, -1);
                g.leaf = by > 0 ? 0 : leavesOf(chapter) - 1;
            }
            Sounds::play(kOpens, 1.0f, 0.6f);
        }

        Shown look()
        {
            Shown s;
            s.chapter = g.chapter;
            s.leaves = leavesOf(g.chapter);
            s.leaf = std::clamp(g.leaf, 0, s.leaves - 1);
            s.width = Resolution::width();
            s.height = Resolution::height();
            s.by = Arrange::of(Arrange::Piece::Middle).by;
            const std::span<const Bestiary::Beast> all = Bestiary::all();
            for (int i = 0; i < static_cast<int>(all.size()); ++i)
            {
                s.fresh |= Bestiary::fresh(i) ? 1u << static_cast<int>(all[static_cast<size_t>(i)].kin) : 0;
            }
            if (g.chapter == kDrawings)
            {
                const std::vector<Sheets::Place>& places = Sheets::places();
                const uint32_t given = Treasures::given(), dug = Treasures::dug();
                const auto cell = [&](int i) {
                    const bool there = dug >> i & 1u;
                    return Cell{i, {}, there ? 2 : given >> i & 1u ? 1 : 0, false};
                };
                s.of = static_cast<int>(places.size());
                for (int i = 0; i < s.of; ++i)
                {
                    s.cells.push_back(cell(i));
                    s.known += s.cells.back().rank ? 1 : 0;
                }
                if (s.of)
                {
                    s.chosen = cell(std::clamp(g.drawing, 0, s.of - 1));
                    const Sheets::Place& at = places[static_cast<size_t>(s.chosen.id)];
                    s.town = s.chosen.rank ? Caravan::townNear(at.column, at.row) : std::wstring();
                }
                return s;
            }
            const int first = firstOf(g.chapter), count = countOf(g.chapter);
            const auto cell = [&](int i, const Bestiary::Tally& t) {
                const bool boss = all[static_cast<size_t>(i)].boss;
                return Cell{i, t.slain ? Bestiary::name(i) : std::wstring(), Bestiary::rank(boss, t.slain), boss, Bestiary::fresh(i)};
            };
            s.of = count;
            for (int i = first; i < first + count; ++i)
            {
                const Bestiary::Tally t = Bestiary::tally(i);
                s.known += t.slain ? 1 : 0;
                const int leaf = (i - first) / kOnPage;
                if (leaf == s.leaf)
                {
                    s.cells.push_back(cell(i, t));
                }
                else if (Bestiary::fresh(i))
                {
                    (leaf < s.leaf ? s.freshBefore : s.freshNext) = true;
                }
            }
            const int at = std::clamp(g.beast, first, first + count - 1);
            const Bestiary::Tally t = Bestiary::tally(at);
            s.chosen = cell(at, t);
            s.slain = t.slain;
            s.level = t.level;
            s.placed = all[static_cast<size_t>(at)].placed;
            return s;
        }

        // Three cuts of a claw.
        void claws(float x, float y, float k, Color color)
        {
            for (int i = -1; i <= 1; ++i)
            {
                const float s = static_cast<float>(i), cx = x + 9.2f * s * k, cy = y + 2.6f * s * k, half = (i == 0 ? 15.5f : 13.0f) * k;
                const auto at = [&](float along, float aside) { return Draw::Point{cx - 0.34f * along * half + aside * k, cy + along * half + 0.3f * aside * k}; };
                Draw::shape({at(-1.0f, 0.4f), at(-0.55f, 2.5f), at(-0.05f, 3.6f), at(0.45f, 2.6f), at(1.0f, -0.6f), at(0.4f, -0.9f), at(-0.1f, -0.7f), at(-0.6f, -0.4f)}, color);
            }
        }

        std::vector<Zone> layDisc(const Marked& m, Recording& to)
        {
            Drawer d{g.shown, {}};
            Draw::start(to);
            Draw::place(m.x, m.y, m.scale);
            const float x = kDiscX + kDiscRadius, y = kDiscY + kDiscRadius;
            const auto beside = [&](float w, int of16) {
                const Color dark = faded(0xB00B0C0E, of16);
                constexpr float kSoft = 70.0f;
                const float from = x + 8.0f, wide = kDiscRadius + 20.0f + w + (m.beside ? kOtherDisc : 0.0f);
                Draw::fill(from, kDiscY - 6.0f, wide, 2.0f * kDiscRadius + 12.0f, dark);
                Draw::shade(from + wide, kDiscY - 6.0f, kSoft, 2.0f * kDiscRadius + 12.0f, dark, dark & 0x00FFFFFFu, dark & 0x00FFFFFFu, dark);
            };
            const float left = x + kDiscRadius + 18.0f + (m.beside ? kOtherDisc : 0.0f);
            if (m.bright)
            {
                const Style name{29.0f, 33.0f, faded(Ink::Head, m.bright), Letters::Face::Fancy}, says{23.0f, 27.0f, faded(Ink::Soft, m.bright)};
                beside(std::max(Draw::wide(m.name, name), Draw::wide(m.says, says)), m.bright);
                Draw::layer();
                Draw::text(m.name, left, kDiscY - 4.0f, name);
                Draw::text(m.says, left, kDiscY + 29.0f, says);
            }
            else if (m.over)
            {
                const std::wstring says = std::wstring(Words::of(Word::BestiaryTitle)) + L"  (" + g.key + L")";
                const Style style{27.0f, 32.0f, Ink::White};
                beside(Draw::wide(says, style), 16);
                Draw::layer();
                Draw::text(says, left, y - 16.0f, style);
            }
            Draw::disc(x, y, kDiscRadius, m.over ? 0xF0302018 : 0xC8181310);
            Draw::piece(Piece::DiscRing, x - kDiscRadius, y - kDiscRadius, 2.0f * kDiscRadius, 2.0f * kDiscRadius);
            claws(x + 1.0f, y, 1.0f, m.over ? 0xFFF0785A : 0xFFD2583C);
            if (m.waits)
            {
                Draw::disc(x + 20.0f, y + 18.0f, 9.0f, 0xFF15130F);
                Draw::disc(x + 20.0f, y + 18.0f, 7.0f, 0xFFE9B04A);
            }
            d.zone(kDiscX - 5.0f, kDiscY - 5.0f, 2.0f * kDiscRadius + 10.0f, 2.0f * kDiscRadius + 10.0f, kDisc);
            Draw::finish();
            return std::move(d.zones);
        }

        // Over the game's picture, the pictures of it given to the card on the way.
        void show(void (*draw)(nvrhi::ITexture* target))
        {
            DeviceProxy* const proxy = DeviceProxy::instance();
            proxy->syncBatch();
            DDrawRhi::over(proxy->real(), draw);
        }

        const Sacred::cCreature* hero()
        {
            Sacred::cObjectManager* const objects = Bestiary::wanted() && GameScript::alone() ? Sacred::cObjectManager::instance() : nullptr;
            return objects ? objects->hero() : nullptr;
        }

        void words() { Words::use(Language::ofOurs(Language::ofTheWords())); }
    }

    void draw(const Shown& what, nvrhi::ITexture* target)
    {
        static Recording s_drawn;
        lay(what, s_drawn);
        Draw::play(s_drawn, target);
    }

    bool complete()
    {
        return g_complete;
    }

    bool open()
    {
        return g_open;
    }

    void leave()
    {
        g_leave = g_open.load();
    }

    void mark()
    {
        const DWORD now = GetTickCount();
        const bool there = hero() && DeviceProxy::instance();
        g.atMap = true;
        g_disc = there;
        if (Bestiary::News news; there && !g.told && Bestiary::news(news))
        {
            g.news = news;
            g.told = std::max<DWORD>(now, 1);
            g.waits = true;
        }
        const Arrange::Place place = Arrange::of(Arrange::Piece::Discs);
        if (!there || g_open || !place.shown || Quests::taken())
        {
            if (!g_open)
            {
                put({});
            }
            return;
        }
        if (g.told && now - g.told > kSays)
        {
            g.told = 0;
        }
        Marked m;
        m.over = underMouse() == kDisc;
        m.waits = g.waits;
        m.beside = Steed::shown();
        m.key = Keys::keyFor(Keys::now(), 'J');
        m.scale = Arrange::line() * place.by;
        m.x = place.x;
        m.y = place.y;
        if (g.told)
        {
            const DWORD age = now - g.told;
            m.bright = static_cast<int>(std::min({age, kSays - age, kComes}) * 16 / kComes);
            m.name = Bestiary::name(g.news.beast);
            words();
            m.says = g.news.rank > 1 ? Words::with(Word::NewRank, percent(Bestiary::kHarder[g.news.rank])) : std::wstring(Words::of(Word::NewBeast));
        }
        if (!(m == g.marked) || !Draw::good(g.disc))
        {
            words();
            if (m.key != g.marked.key)
            {
                const std::string label = Keys::label(m.key);
                wchar_t wide[64] = {};
                MultiByteToWideChar(CP_UTF8, 0, label.c_str(), -1, wide, static_cast<int>(std::size(wide)) - 1);
                g.key = wide;
            }
            g.discZones = layDisc(m, g.disc);
            g.marked = std::move(m);
        }
        put(g.discZones);
        show([](nvrhi::ITexture* target) { Draw::play(g.disc, target); });
    }

    void frame()
    {
        const Sacred::cCreature* const who = hero();
        const DWORD now = GetTickCount();
        if (who != g.hero)
        {
            g.hero = who;
            g.beast = g.drawing = -1;
            g.waits = false;
            g.told = 0;
            close();
        }
        const bool may = who && DeviceProxy::instance() && UiState::exclusive() == W::count && !UiState::messageBox() && !UiState::escapeMenu();
        const bool leave = g_leave.exchange(false), wish = g_wish.exchange(false);
        const int click = g_clicked.exchange(kNothing), turned = g_turned.exchange(0), stepped = g_stepped.exchange(0);
        if (!g_open)
        {
            if (may && (wish || click == kDisc))
            {
                openIt();
            }
            else if (g.closed && now - g.closed > kKept)
            {
                g.closed = 0;
                std::scoped_lock lock(DDrawRhi::Context::lock());
                drop(g_book);
                drop(g_world);
                drop(g_kin);
                drop(g_plate);
                drop(g_allInks);
                drop(g_oneInk);
                g.drawn = {};
            }
        }
        else if (!may || leave || wish || (windowsNow() & ~g.windows))
        {
            close();        // for good, or because the game has something to show
        }
        else
        {
            g.windows &= windowsNow();
            if (turned)
            {
                turn(turned);
            }
            if (stepped)
            {
                clicked(kChapter + (g.chapter + stepped % kChapters + kChapters) % kChapters);
            }
            if (click != kNothing)
            {
                clicked(click);
            }
        }
        const bool atMap = std::exchange(g.atMap, false);
        if (!g_open)
        {
            if (!atMap)
            {
                put({});        // no disc without the small map
            }
            return;
        }
        Shown shown = look();
        shown.over = underMouse();
        // The picture on the right comes out of the paper once it is there.
        const int inked = shown.chapter * 1000 + shown.chosen.id;
        if (inked != g.inked)
        {
            g.inked = inked;
            g.turned = 0;
        }
        if (!g.turned && g_complete && g.shown.chapter * 1000 + g.shown.chosen.id == inked)
        {
            g.turned = std::max<DWORD>(now, 1);
        }
        shown.ink = g.turned ? static_cast<int>(std::min<DWORD>(now - g.turned, kComes) * 16 / kComes) : 0;
        g.anew = !(shown == g.shown) || !Draw::good(g.drawn) || !g_complete;
        g.shown = std::move(shown);
        show([](nvrhi::ITexture* target) {
            if (g.anew)
            {
                words();
                g.zones = lay(g.shown, g.drawn);
            }
            Draw::play(g.drawn, target);
        });
        put(g.zones);
    }

    bool covers(int x, int y)
    {
        if (g_open)
        {
            return true;
        }
        std::scoped_lock lock(g_lock);
        return zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f) != nullptr;
    }

    bool button(uint32_t bit, bool down, int x, int y)
    {
        static std::atomic<uint32_t> s_ours{0};
        if (!down)
        {
            return (s_ours.fetch_and(~bit) & bit) != 0;     // it comes up where it went down
        }
        if (!covers(x, y))
        {
            s_ours &= ~bit;
            return false;
        }
        s_ours |= bit;
        std::scoped_lock lock(g_lock);
        if (const Zone* const zone = zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f); zone && bit == 1)
        {
            g_clicked = zone->id;
        }
        return true;
    }

    bool wheel(int delta)
    {
        if (!g_open)
        {
            return false;
        }
        static int s_rest = 0;
        s_rest = (s_rest > 0) == (delta > 0) ? s_rest + delta : delta;
        g_turned -= s_rest / WHEEL_DELTA;
        s_rest %= WHEEL_DELTA;
        return true;
    }

    void chapter(int step)
    {
        g_stepped += step;
    }

    std::vector<std::array<float, 4>> stops()
    {
        std::vector<std::array<float, 4>> out;
        std::scoped_lock lock(g_lock);
        for (const Zone& z : g_zones)
        {
            if (z.id >= 0 || z.id == kDisc || z.id == kNext || z.id == kBefore || z.id == kCross)
            {
                out.push_back({z.x, z.y, z.x + z.w, z.y + z.h});
            }
        }
        return out;
    }

    bool message(UINT message, WPARAM wParam, LPARAM lParam)
    {
        static bool s_escape = false, s_letter = false;
        constexpr LPARAM kHeld = 1 << 30;
        if (message == WM_KEYUP && wParam == VK_ESCAPE && s_escape)
        {
            s_escape = false;
            return true;
        }
        if ((message == WM_CHAR || message == WM_KEYUP) && (wParam == 'j' || wParam == 'J') && s_letter)
        {
            s_letter = message == WM_CHAR;
            return true;
        }
        if (message != WM_KEYDOWN)
        {
            return false;
        }
        if (wParam == VK_ESCAPE && g_open)
        {
            g_leave = true;
            s_escape = true;
            return true;
        }
        // J, a key the game has nothing for, or the one the player has in its place (controller/keys.h).
        if (wParam == 'J' && g_disc && UiState::mode() == UiState::Mode::Game && !UiState::typing() && !(GetKeyState(VK_CONTROL) & 0x8000))
        {
            if (!(lParam & kHeld))
            {
                g_wish = true;
            }
            s_letter = true;
            return true;
        }
        return false;
    }
}
