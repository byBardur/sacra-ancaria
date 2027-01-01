#include "ui/panels/windows.h"
#include "game/arts.h"

// Those who work for the hero: the smith's window, the combo master's with its two pages, and the page of the four combos.
namespace Panels
{
    namespace
    {
        using For = Scene::Bay::For;
        constexpr float kWall = 1226.0f;

        const Scene::Bay* bayFor(const Scene& scene, For what)
        {
            const auto found = std::find_if(scene.bays.begin(), scene.bays.end(), [&](const Scene::Bay& b) { return b.what == what; });
            return found == scene.bays.end() ? nullptr : &*found;
        }

        // In lines no wider than `room` around `cx`; up: they end at `y`.
        void around(std::wstring_view text, float cx, float y, float room, const Style& style, bool up)
        {
            const std::vector<std::wstring> lines = Draw::wrap(text, style, room);
            Style one = style;          // as small as the longest word needs
            for (const std::wstring& line : lines)
            {
                const Style fits = Draw::fit(line, style, room);
                one = fits.size < one.size ? fits : one;
            }
            float at = up ? y - static_cast<float>(lines.size()) * style.line : y;
            for (const std::wstring& line : lines)
            {
                Draw::textCenter(line, cx - room * 0.5f, at, room, one);
                at += style.line;
            }
        }

        // Three things to know, one below the other, each with its number; `now`: the one that counts at the moment, -1: none more than the others.
        // Where there is room, as many lines as they take; else each in one, along the bottom.
        void steps(const std::array<std::wstring, 3>& says, const std::array<std::wstring, 3>& marks, float x, float y, float w, int now, bool room)
        {
            const Style style = room ? kText.at(27.0f, 32.0f) : kText.at(25.0f, 26.0f);
            for (size_t i = 0; i < says.size(); ++i)
            {
                const bool counts = now == static_cast<int>(i);
                const float from = marks[i].empty() ? 0.0f : 34.0f;
                Draw::text(marks[i], x, y, style.in(counts ? Ink::Yellow : Ink::Amber));
                const Style ink = style.in(counts ? 0xFFFFFFFF : Ink::Pale);
                const std::vector<std::wstring> lines = room ? Draw::wrap(says[i], style, w - from) : std::vector<std::wstring>{says[i]};
                for (const std::wstring& line : lines)
                {
                    Draw::text(line, x + from, y, Draw::fit(line, ink, w - from));
                    y += style.line;
                }
                y += room ? 12.0f : 0.0f;
            }
        }

        // The bottom of the master's window, below its places.
        constexpr float kFoot = 543.0f;

        // "attacco +12%, magia, fuoco +9%": what an art of the smith's or a thing in a socket adds, in the game's words. Those that add as much stand together.
        std::wstring addsOf(Source& source, const Thing& thing)
        {
            std::vector<Line> all = together(thing.lines);
            std::erase_if(all, [&](const Line& l) {
                return l.value.empty() || l.label == source.word(Game::Price) || l.label == source.word(Game::Level) || l.label == source.word(Game::LowestLevel);
            });
            std::wstring s;
            for (size_t i = 0; i < all.size(); ++i)
            {
                // In French one of them ends in a full stop.
                const std::wstring label = all[i].label.substr(0, all[i].label.find_last_not_of(L". ") + 1);
                s += s.empty() ? label : L", " + Words::within(label);
                s += i + 1 < all.size() && all[i + 1].value == all[i].value ? std::wstring() : L" " + all[i].value;
            }
            return s;
        }

        // The largest of these letters in which the texts, one below the other, take no more than `high`; and their lines.
        struct Fitted
        {
            Style style;
            std::vector<std::vector<std::wstring>> lines;
        };
        Fitted within(const std::vector<std::wstring>& says, float w, float high)
        {
            Fitted f;
            for (const Style& style : {kSmall.at(25.0f, 30.0f), kSmall.at(23.0f, 27.0f), kSmall.at(21.0f, 24.0f), kSmall.at(19.0f, 22.0f)})
            {
                f = {style, {}};
                size_t all = 0;
                for (const std::wstring& s : says)
                {
                    all += f.lines.emplace_back(Draw::wrap(s, style, w)).size();
                }
                if (static_cast<float>(all) * style.line <= high)
                {
                    break;
                }
            }
            return f;
        }

        // How the rows below the thing before the smith stand, and what each of them says.
        struct Rows
        {
            float disc, name, letters, gap;
            Fitted says;
            float high(size_t row, bool laid) const
            {
                return std::max(name + static_cast<float>(says.lines[row].size()) * says.style.line, laid ? disc + 4.0f : 0.0f) + gap;
            }
        };
        // Four sockets full of things with much to say: closer, and what still has no room ends in dots (the card on its ring has all of it).
        Rows rowsIn(const std::vector<std::wstring>& adds, bool laid, float w, float room)
        {
            Rows r;
            const auto all = [&] {
                float high = -r.gap;
                for (size_t i = 0; i < adds.size(); ++i)
                {
                    high += r.high(i, laid);
                }
                return high;
            };
            for (const Rows& how : {Rows{52.0f, 30.0f, 28.0f, 8.0f, {}}, Rows{42.0f, 25.0f, 24.0f, 4.0f, {}}})
            {
                r = how;
                r.says = within(adds, w - r.disc - 14.0f, room - static_cast<float>(adds.size()) * (r.name + r.gap));
                if (all() <= room)
                {
                    return r;
                }
            }
            for (size_t most = 3; most && all() > room; --most)
            {
                for (std::vector<std::wstring>& lines : r.says.lines)
                {
                    if (lines.size() > most)
                    {
                        lines.resize(most);
                        std::wstring& last = lines.back();
                        while (!last.empty() && Draw::wide(last + L"...", r.says.style) > w - r.disc - 14.0f)
                        {
                            last.pop_back();
                        }
                        last = last.substr(0, last.find_last_not_of(L", ") + 1) + L"...";
                    }
                }
            }
            return r;
        }

        // Its sockets nothing lies in: the empty rings, whether the game shows the others or not.
        int freeOf(const Scene& scene, const Thing& thing)
        {
            const auto rings = std::count_if(scene.bays.begin(), scene.bays.end(), [](const Scene::Bay& b) { return b.what == For::Socket; });
            const auto empty = std::count_if(scene.bays.begin(), scene.bays.end(), [](const Scene::Bay& b) { return b.what == For::Socket && !b.full(); });
            return static_cast<int>(rings ? empty : thing.socketsFree());
        }

        // The thing before the smith: what it is, its sockets, what each of the three buttons would add to it; once something lies in its rings, what that adds.
        void beforeSmith(Source& source, const Scene& scene, const Thing& thing, float x, float y, float w, float end)
        {
            struct Adding
            {
                const Thing* what;
                int work;               // the button of this art, -1: it is a thing
                int bay;                // the ring it lies in, -1: none yet
            };
            std::vector<Adding> list;
            for (size_t i = 0; i < scene.bays.size(); ++i)
            {
                const Scene::Bay& b = scene.bays[i];
                if (const Thing* what = b.what != For::Socket ? nullptr : b.work >= 0 ? source.work(b.work) : b.id ? source.thing(b.id) : nullptr)
                {
                    list.push_back({what, b.work, static_cast<int>(i)});
                }
            }
            const int laid = static_cast<int>(list.size()), all = thing.socketCount(), free = std::min(freeOf(scene, thing), all);
            for (int i = 0; i < 3 && !laid; ++i)
            {
                if (const Thing* art = source.work(i))
                {
                    list.push_back({art, i, -1});
                }
            }
            const std::wstring says = std::wstring(Words::of(Word::FreeSlots)) + L": ", count = std::to_wstring(free);
            const float counted = Draw::wide(says, kText) + Draw::wide(count, kText) + 12.0f, slots = all ? counted + 26.0f * static_cast<float>(all) : 0.0f;
            constexpr Style kName = kTitle.at(36.0f, 42.0f);
            // Behind its name, or below it.
            const Style next = Draw::fit(thing.name, kName, w - slots - 24.0f);
            const bool beside = next.size >= 27.0f;
            Draw::text(thing.name, x, y, (beside ? next : Draw::fit(thing.name, kName, w)).in(thing.color));
            float at = y + 46.0f;
            if (all > 0)
            {
                float along = beside ? x + w - slots : x;
                const float row = beside ? y + 6.0f : at;
                Draw::text(says, along, row, kText.in(Ink::Pale));
                Draw::text(count, along + Draw::wide(says, kText), row, kText.in(free ? Ink::White : Ink::Red));
                along += counted;
                for (int i = 0; i < all; ++i)
                {
                    const uint8_t kind = thing.sockets[static_cast<size_t>(i)];
                    Draw::piece(kind == 3 ? Piece::SocketGold : kind == 2 ? Piece::SocketSilver : Piece::SocketBronze, along, row + 8.0f, 20.0f, 20.0f,
                        i < all - free ? 0x73FFFFFF : Ink::None);
                    along += 26.0f;
                }
                at += beside ? 0.0f : 36.0f;
            }
            Draw::rule(x, at, w);
            at += 10.0f;
            const bool open = free || laid;
            if (!open)
            {
                for (const std::wstring& line : Draw::wrap(Words::of(Word::NoFreeSlot), kText, w))
                {
                    Draw::text(line, x, at, kText.in(Ink::Red));
                    at += kText.line;
                }
                at += 6.0f;
            }
            std::vector<std::wstring> adds;
            for (const Adding& a : list)
            {
                adds.push_back(addsOf(source, *a.what));
            }
            const Rows rows = rowsIn(adds, laid > 0, w, end + 4.0f - at);
            const float from = rows.disc + 14.0f;
            for (size_t k = 0; k < list.size(); ++k)
            {
                const Adding& a = list[k];
                const float high = rows.high(k, a.bay >= 0);
                if (a.bay >= 0)
                {
                    // With the mouse on the ring or here, both are marked.
                    Zones::add(Spot::Bay, a.bay, x - 8.0f, at - 1.0f, w + 8.0f, high - rows.gap + 4.0f);
                }
                if (a.work < 0)
                {
                    figure(*a.what, x, at + 4.0f, rows.disc, rows.disc);
                }
                else if (const Picture disc = source.workDisc(a.work); disc.texture)
                {
                    Draw::picture(disc.texture, x, at + 4.0f, rows.disc, rows.disc, disc.u0, disc.v0, disc.u1, disc.v1, open ? Ink::None : 0x8CFFFFFF);
                }
                const std::wstring& name = a.what->name;
                Draw::text(name, x + from, at, Draw::fit(name, kText.at(rows.letters, rows.name).in(!open ? Ink::Pale : a.work < 0 ? a.what->color : Ink::White), w - from));
                float row = at + rows.name;
                for (const std::wstring& line : rows.says.lines[k])
                {
                    Draw::text(line, x + from, row, rows.says.style.in(open ? Ink::Green : Ink::Pale));
                    row += rows.says.style.line;
                }
                at += high;
            }
        }
    }

    void drawSmith(Source& source, const Scene& scene)
    {
        // The game's three buttons stand around (1076, 456): the column is that wide.
        constexpr float kColumn = 926.0f, kMiddle = 1076.0f;
        Zones::add(Spot::Wall, 0, 0.0f, 0.0f, kWall, 664.0f);
        drawUpperLeather(24.0f, 940.0f, 626.0f);
        drawStone(false, 0.0f, 37.0f, 15, 10);
        drawTopBar(24.0f, 940.0f);
        const std::wstring& title = source.word(Game::SmithTitle);
        Draw::text(title, 31.0f, 62.0f, Draw::fit(title, kTitle.at(36.0f, 42.0f).in(kGameHead), 560.0f));
        if (const Hero* hero = source.hero(); hero && hero->gold >= 0)
        {
            const std::wstring gold = std::wstring(Words::of(Word::YourGold)) + L"  " + kInkYellow + std::to_wstring(hero->gold);
            Draw::textRight(gold, 600.0f, 66.0f, 292.0f, Draw::fit(gold, kText.in(Ink::Pale), 292.0f));
        }

        // The place and what is written beside it; below them the rings of its sockets, the hammer to their right and what to do, all but that the game's own.
        float right = 232.0f, below = 0.0f;
        int laid = 0;
        const Thing* thing = nullptr;
        for (size_t i = 0; i < scene.bays.size(); ++i)
        {
            const Scene::Bay& b = scene.bays[i];
            if (b.what == For::Thing)
            {
                const PieceAt& slot = kPieces[static_cast<size_t>(Piece::SlotSmith)];
                Draw::piece(Piece::SlotSmith, b.x + (b.w - slot.w) * 0.5f, b.y + (b.h - slot.h) * 0.5f);
                right = b.x + b.w + 24.0f;
                thing = b.id ? source.thing(b.id) : nullptr;
                if (thing)
                {
                    // The sword of the place itself would mix with what lies on it.
                    Draw::fill(b.x + 6.0f, b.y + 6.0f, b.w - 12.0f, b.h - 12.0f, 0xBF070605);
                }
            }
            else
            {
                below = b.y + b.h + 11.0f;
                laid += b.full();
                if (scene.alone)
                {
                    if (const Picture disc = b.work >= 0 ? source.workDisc(b.work) : Picture(); disc.texture)
                    {
                        Draw::picture(disc.texture, b.x + 6.0f, b.y + 6.0f, b.w - 12.0f, b.h - 12.0f, disc.u0, disc.v0, disc.u1, disc.v1);
                    }
                    if (const Thing* lies = b.id ? source.thing(b.id) : nullptr)
                    {
                        figure(*lies, b.x + 25.0f, b.y + 25.0f, b.w - 50.0f, b.h - 50.0f);
                    }
                    Draw::piece(Piece::DiscRing, b.x, b.y, b.w, b.h);
                    if (i > 1)
                    {
                        Draw::piece(Piece::MasterArrow, b.x - 34.0f, b.y + b.h * 0.5f - 20.0f);
                    }
                }
            }
            Zones::add(Spot::Bay, static_cast<int>(i), b.x, b.y, b.w, b.h);
        }
        if (!thing)
        {
            steps({source.word(Game::SmithPut), Words::of(Word::SmithDrag), Words::of(Word::SlotsTake)}, {L"1", L"2", L" "}, right, 124.0f, 884.0f - right, 0, true);
        }
        else if (!scene.writesBeside)
        {
            beforeSmith(source, scene, *thing, right, 118.0f, 892.0f - right, 428.0f);
        }
        if (thing && below > 0.0f)
        {
            // Where the game has the hammer; what he asks for his work it writes below that.
            Zones::add(Spot::Make, 0, 810.0f, 435.0f, 114.4f, 112.5f);
        }
        if (thing && below > 0.0f && laid && scene.price >= 0 && !scene.writesBelow)
        {
            constexpr float kRoom = 750.0f;
            std::wstring says = source.word(Game::Price) + L" " + std::to_wstring(scene.price);
            if (const Hero* hero = source.hero(); hero && hero->gold >= 0)
            {
                const int left = hero->gold - scene.price;
                says += std::wstring(L"  \u00B7  ") + (left >= 0 ? kInkGreen : kInkRed) + Words::with(left >= 0 ? Word::GoldLeft : Word::GoldShort, std::to_wstring(hero->gold), std::to_wstring(std::abs(left)));
            }
            Draw::text(says, 34.0f, below, Draw::fit(says, kText.in(Ink::Amber), kRoom));
            below += 34.0f;
            if (freeOf(scene, *thing))
            {
                const std::wstring& next = Words::of(Word::SmithDrag);
                Draw::text(next, 34.0f, below - 2.0f, Draw::fit(next, kSmall.at(25.0f, 30.0f).in(Ink::Pale), 860.0f));
            }
        }
        else if (thing && below > 0.0f && !scene.writesBelow && !laid && freeOf(scene, *thing))
        {
            const Fitted f = within({Words::of(Word::SmithDrag), Words::of(Word::SlotsTake)}, 860.0f, 66.0f);
            for (const std::vector<std::wstring>& says : f.lines)
            {
                for (const std::wstring& line : says)
                {
                    Draw::text(line, 34.0f, below, f.style.in(&says == &f.lines.front() ? Ink::White : Ink::Pale));
                    below += f.style.line;
                }
            }
        }

        drawColumn(kColumn);
        Draw::piece(Piece::SmithFace, kMiddle - 90.0f, 62.0f);
        const std::wstring& name = source.word(Game::Smith);
        Draw::textCenter(name, kMiddle - 130.0f, 34.0f, 260.0f, Draw::fit(name, kTitle.at(36.0f, 40.0f).in(kKeeperInk), 260.0f));
        // The three discs are the game's own; what they do stands beside them.
        constexpr struct { float x, y, room; bool up; } kButtons[] = {{1017.0f, 416.0f, 112.0f, true}, {1137.0f, 416.0f, 112.0f, true}, {1077.0f, 536.0f, 250.0f, false}};
        for (int i = 0; i < 3; ++i)
        {
            const auto& b = kButtons[i];
            Zones::add(Spot::Work, i, b.x - 55.0f, b.y - 55.0f, 110.0f, 110.0f);
            if (const Thing* art = source.work(i))
            {
                around(art->name, b.x, b.up ? b.y - 57.0f : b.y + 58.0f, b.room, kSmall.at(25.0f, 26.0f).in(Ink::White), b.up);
            }
        }
    }

    void drawMaster(Source& source, const Scene& scene)
    {
        const bool exchange = scene.stall == 1;
        const Hero* hero = source.hero();
        Zones::add(Spot::Wall, 0, 0.0f, 0.0f, kWall, 664.0f);
        drawUpperLeather(72.0f, 980.0f, 578.0f);
        drawStone(false, 0.0f, 85.0f, 16, 9);
        drawTopBar(72.0f, 1000.0f);
        drawUpperTabs(scene, {&source.word(Game::Combo), &source.word(Game::Exchange)}, 9.0f);
        const std::wstring& title = source.word(exchange ? Game::ExchangeRunes : Game::CombineArts);
        Draw::text(title, 31.0f, 118.0f, Draw::fit(title, kTitle.at(36.0f, 42.0f).in(kGameHead), 900.0f));

        // What lies in the places, the rings of the arts with the arrows between them and the button are the game's: it draws them over this.
        int filled = 0, arts = 0;
        bool symbol = false;
        std::vector<std::pair<const Scene::Bay*, int>> discs;
        const Scene::Bay* before = nullptr;
        for (size_t i = 0; i < scene.bays.size(); ++i)
        {
            const Scene::Bay& b = scene.bays[i];
            const float cx = b.x + b.w * 0.5f, cy = b.y + b.h * 0.5f;
            if (b.what == For::Button)
            {
                if (scene.alone)
                {
                    Draw::piece(b.id ? Piece::MasterButton : Piece::MasterButtonDark, cx - 57.0f, cy - 56.0f);
                }
                Zones::add(Spot::Make, 0, b.x, b.y, b.w, b.h);
                if (scene.alone && scene.price >= 0)
                {
                    const std::wstring price = source.word(Game::Price) + L" " + std::to_wstring(scene.price);
                    const bool enough = !hero || hero->gold < 0 || hero->gold >= scene.price;
                    Draw::textCenter(price, cx - 90.0f, cy + 58.0f, 180.0f, Draw::fit(price, kText.in(enough ? Ink::Amber : Ink::Red), 180.0f));
                }
                continue;
            }
            Zones::add(Spot::Bay, static_cast<int>(i), b.x, b.y, b.w, b.h);
            if (b.what == For::Art)
            {
                if (scene.alone && before && before->y == b.y)
                {
                    Draw::piece(Piece::MasterArrow, (before->x + before->w + b.x) * 0.5f - 12.0f, cy - 20.0f);
                }
                before = &b;
                arts += b.full();
                discs.emplace_back(&b, static_cast<int>(b.id));
                continue;
            }
            const Piece slot = b.what == For::Rune ? Piece::SlotMaster : Piece::SlotMasterDark;
            const PieceAt& size = kPieces[static_cast<size_t>(slot)];
            Draw::piece(slot, cx - size.w * 0.5f, cy - size.h * 0.5f);
            filled += b.what == For::Rune && b.full();
            symbol = symbol || (b.what == For::Symbol && b.full());
            if (scene.alone && b.what == For::Symbol && b.id)
            {
                Draw::piece(static_cast<Piece>(static_cast<int>(Piece::Combo1) + static_cast<int>(std::min(b.id, 4u)) - 1), cx - 60.0f, cy - 60.0f);
            }
        }
        for (const auto& [b, art] : discs)
        {
            if (scene.alone && art && hero)
            {
                Draw::art(hero->kind, art, true, b->x, b->y, b->w);
            }
        }
        for (const auto& [b, art] : discs)
        {
            if (scene.alone)
            {
                Draw::piece(Piece::DiscRing, b->x, b->y, b->w, b->h);
            }
        }

        if (exchange)
        {
            // How many runes make what: the line of as many as lie there now.
            steps({Words::of(Word::TwoGive), Words::of(Word::ThreeGive), Words::of(Word::FourGive)}, {}, 34.0f, kFoot, 900.0f, filled - 2, false);
        }
        else
        {
            const std::array<std::wstring, 3> says = {Words::of(Word::StepSymbol), Words::of(Arts::on() ? Word::StepStrengthens : Word::StepArts),
                Words::of(Word::StepButton)}, marks = {L"1", L"2", L"3"};
            const Scene::Bay* place = bayFor(scene, For::Symbol);
            const bool room = scene.bays.size() <= 1 && place;
            const int now = !symbol ? 0 : arts ? 2 : 1;
            if (scene.writesBelow && !room)
            {
                // The prices of the arts stand there: only what comes next, below them.
                const Style style = kText.at(25.0f, 26.0f);
                Draw::text(marks[static_cast<size_t>(now)], 34.0f, kFoot + 2.0f * style.line, style.in(Ink::Yellow));
                Draw::text(says[static_cast<size_t>(now)], 68.0f, kFoot + 2.0f * style.line, Draw::fit(says[static_cast<size_t>(now)], style.in(Ink::White), 866.0f));
            }
            else
            {
                steps(says, marks, room ? place->x + place->w + 28.0f : 34.0f, room ? place->y + 2.0f : kFoot, room ? 700.0f : 900.0f, now, room);
            }
        }
        drawKeeper(source, Piece::MasterFace, source.word(Game::ComboMaster));
    }

    void drawCombos(Source& source, const Scene& scene)
    {
        // The game's picture of the page stays, so faint that the names can be read. It reaches under the frame: that goes over it again.
        drawPageLeather();
        drawPageFrame(source, scene, 2);
        const Hero* hero = source.hero();
        if (!hero)
        {
            return;
        }
        constexpr float kMiddles[2] = {848.0f, 1051.0f}, kStep = 36.0f, kDisc = 34.0f, kRoom = 350.0f;
        const auto left = [](size_t i) { return i % 2 ? 600.0f : 60.0f; };
        for (size_t i = 0; i < hero->combos.size(); ++i)
        {
            const float y = kMiddles[i / 2] - 60.0f;
            const Piece lit = static_cast<Piece>(static_cast<int>(Piece::Combo1) + static_cast<int>(i));
            Draw::piece(hero->combos[i].steps.empty() ? static_cast<Piece>(static_cast<int>(lit) + 4) : lit, left(i), y);
            Zones::add(Spot::Combo, static_cast<int>(i), left(i), y, 120.0f, 120.0f);
        }
        Draw::ruleDown(577.0f, 760.0f, 420.0f);
        Draw::rule(34.0f, 950.0f, 1132.0f);
        struct Disc
        {
            float x, y;
        };
        std::vector<Disc> discs;
        for (size_t i = 0; i < hero->combos.size(); ++i)
        {
            const Hero::Combo& combo = hero->combos[i];
            const float x = left(i) + 144.0f, middle = kMiddles[i / 2];
            if (combo.steps.empty())
            {
                constexpr Style says = kSmall.at(25.0f, 30.0f);
                const std::wstring take = Words::of(Word::ComboTake);
                const std::vector<std::wstring> lines = Draw::wrap(take, says, kRoom);
                float at = middle - (40.0f + static_cast<float>(lines.size()) * 30.0f) * 0.5f;
                const std::wstring free = Words::of(Word::ComboFree);
                Draw::text(free, x, at, Draw::fit(free, kText.in(Ink::Soft), kRoom));
                at += 38.0f;
                for (const std::wstring& line : lines)
                {
                    Draw::text(line, x, at, says.in(Ink::Pale));
                    at += 30.0f;
                }
                continue;
            }
            const bool known = combo.recharge > 0.0f;
            float at = middle - (static_cast<float>(combo.steps.size()) * kStep + (known ? 34.0f : 0.0f)) * 0.5f;
            for (size_t k = 0; k < combo.steps.size(); ++k)
            {
                const Hero::Combo::Step& step = combo.steps[k];
                Draw::art(hero->kind, step.art, true, x, at, kDisc);
                discs.push_back({x, at});
                const std::wstring time = recharge(source, *hero, step.art, step.level), name = source.artName(step.art);
                const float timed = time.empty() ? 0.0f : Draw::wide(time, kSmall) + 14.0f;
                Draw::textRight(time, x + kRoom - 120.0f, at + 5.0f, 120.0f, kSmall.in(Ink::Pale));
                Draw::text(name, x + kDisc + 12.0f, at + 1.0f, Draw::fit(name, kText.at(28.0f), kRoom - kDisc - 12.0f - timed));
                // Its own card, though the same art may stand there twice.
                Zones::add(Spot::Art, step.art | static_cast<int>(i * 4 + k + 1) << 16, x - 4.0f, at - 1.0f, kRoom + 8.0f, kStep);
                at += kStep;
            }
            if (known)
            {
                const std::wstring says = std::wstring(Words::of(Word::Recharge)) + L" " + seconds(combo.recharge) + L" \u00B7 " +
                    (combo.left > 0.05f ? kInkYellow + Words::with(Word::ComboLeft, seconds(combo.left)) : kInkGreen + std::wstring(Words::of(Word::ComboReady)));
                Draw::text(says, x, at + 5.0f, Draw::fit(says, kText.at(26.0f).in(Ink::Soft), kRoom));
            }
        }
        for (const Disc& d : discs)
        {
            Draw::piece(Piece::DiscRing, d.x, d.y, kDisc, kDisc);
        }
    }
}
