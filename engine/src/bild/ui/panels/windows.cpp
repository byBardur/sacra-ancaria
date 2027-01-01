#include "ui/panels/windows.h"
#include "fmt.h"
#include "ui/panels/cards.h"
#include "ui/panels/curves.h"
#include "ui/panels/lore.h"

namespace Panels
{
    namespace
    {
        // A pass as it was laid out last.
        struct Kept
        {
            Scene scene;
            uint32_t version = 0;
            Recording recording;
            std::vector<Zone> zones;
            std::vector<Figure> figures;
            bool any = false, anew = false;
        };
        Kept g_kept[static_cast<size_t>(Pass::count)];
        Kept* g_now = &g_kept[0];

        // Small letters, for a search that doesn't care.
        std::wstring lower(std::wstring_view s)
        {
            std::wstring out(s);
            if (!out.empty())
            {
                CharLowerBuffW(out.data(), static_cast<DWORD>(out.size()));
            }
            return out;
        }

        // A card on the edge of the backpack, up to the top of the screen.
        Cards::Place overPack(const Scene& scene, float x, float y)
        {
            return {x, y, true, 8.0f - scene.leftY / scene.scale};
        }

        // What the card of a thing hangs on: the edge of the backpack, or the column beside a window that stands over it.
        void thingCard(Source& source, const Scene& scene)
        {
            const Scene::Cell* cell = scene.cell(scene.overId);
            const Thing* thing = cell ? source.thing(cell->id) : nullptr;
            if (!thing)
            {
                return;
            }
            drawChosen(cell->x, cell->y, cell->w, cell->h);
            const Hero* hero = source.hero();
            const bool aside = scene.above != Scene::Above::None;
            const Cards::Place place = aside ? Cards::kAside : overPack(scene, cell->x - 30.0f, 634.0f);
            if (thing->art && thing->usable && hero && cell->where == Word::InPack && !aside)
            {
                Cards::art(source, *hero, pageArt(thing->art), place);
                return;
            }
            const bool toExchange = scene.above == Scene::Above::Master && scene.stall == 1 && thing->kind == Kind::Rune && cell->where == Word::InPack;
            if (cell->where == Word::OnSale && scene.above == Scene::Above::Merchant)
            {
                drawCosts(source, thing->price);
            }
            Cards::thing(source, *thing, cell->where, place, toExchange ? Words::of(Word::ToExchange) : nullptr);
        }

        // A place of the smith's or the master's, and the row that tells of what lies there; of a thing or one of the hero's arts its card too.
        void bayCard(Source& source, const Scene& scene)
        {
            using For = Scene::Bay::For;
            if (scene.overId < 0 || static_cast<size_t>(scene.overId) >= scene.bays.size())
            {
                return;
            }
            const Scene::Bay& bay = scene.bays[static_cast<size_t>(scene.overId)];
            for (const Zone& z : Zones::all(Spot::Bay, scene.overId))
            {
                drawChosen(z.left, z.top, z.wide, z.high);
            }
            const Hero* hero = source.hero();
            const Thing* thing = !bay.id || bay.what == For::Symbol || bay.what == For::Art ? nullptr : source.thing(bay.id);
            if (bay.what == For::Art && bay.id && hero)
            {
                Cards::art(source, *hero, pageArt(static_cast<int>(bay.id)), Cards::kAside);
            }
            else if (thing)
            {
                Cards::thing(source, *thing, Word::AtSmith, Cards::kAside);
            }
        }
    }

    uint32_t makes(const Scene& scene)
    {
        return scene.above == Scene::Above::Smith ? Game::SmithMake : scene.stall == 1 ? Game::ExchangeMake : Game::ComboMake;
    }

    const Scene::Cell* Scene::cell(int id) const
    {
        const auto found = std::find_if(cells.begin(), cells.end(), [&](const Cell& c) { return c.id == static_cast<uint32_t>(id); });
        return found == cells.end() ? nullptr : &*found;
    }

    const std::vector<Figure>& figures(Pass pass)
    {
        return g_kept[static_cast<size_t>(pass)].figures;
    }

    void figure(const Thing& thing, float x, float y, float w, float h)
    {
        const std::array<float, 4> box = Draw::onScreen(x, y, w, h);
        g_now->figures.push_back({thing, box[0], box[1], box[2], box[3]});
    }

    void hideFigures(float x, float y, float w, float h)
    {
        const std::array<float, 4> box = Draw::onScreen(x, y, w, h);
        std::erase_if(g_now->figures, [&](const Figure& f) { return f.x < box[0] + box[2] && f.x + f.w > box[0] && f.y < box[1] + box[3] && f.y + f.h > box[1]; });
    }

    namespace Zones
    {
        void add(Spot spot, int id, float x, float y, float w, float h)
        {
            const std::array<float, 4> box = Draw::onScreen(x, y, w, h);
            g_now->zones.push_back({spot, id, static_cast<uint8_t>(g_now - g_kept), box[0], box[1], box[2], box[3], x, y, w, h});
        }

        std::vector<Zone> all(Spot spot, int id)
        {
            std::vector<Zone> found;
            for (const Kept& kept : g_kept)
            {
                std::copy_if(kept.zones.begin(), kept.zones.end(), std::back_inserter(found), [&](const Zone& z) { return z.spot == spot && z.id == id; });
            }
            return found;
        }

        const Zone* find(Spot spot, int id)
        {
            for (const Kept& kept : g_kept)
            {
                const auto found = std::find_if(kept.zones.begin(), kept.zones.end(), [&](const Zone& z) { return z.spot == spot && z.id == id; });
                if (found != kept.zones.end())
                {
                    return &*found;
                }
            }
            return nullptr;
        }
    }

    const Zone* at(float px, float py, bool cards)
    {
        for (const Kept* kept : {&g_kept[2], &g_kept[1], &g_kept[0]})
        {
            const auto found = std::find_if(kept->zones.rbegin(), kept->zones.rend(), [&](const Zone& z) { return (cards || z.spot != Spot::Card) && z.holds(px, py); });
            if (found != kept->zones.rend())
            {
                return &*found;
            }
        }
        return nullptr;
    }

    void zones(std::vector<Zone>& to, bool cards)
    {
        to.clear();
        for (const Kept* kept : {&g_kept[2], &g_kept[1], &g_kept[0]})
        {
            std::copy_if(kept->zones.rbegin(), kept->zones.rend(), std::back_inserter(to), [&](const Zone& z) { return cards || z.spot != Spot::Card; });
        }
    }

    bool chosen(const Thing& thing, const Scene& scene)
    {
        if (scene.filter != Sort::All && sortOf(thing.kind) != scene.filter)
        {
            return false;
        }
        const std::wstring wanted = lower(scene.search);
        const size_t from = wanted.find_first_not_of(L' ');
        if (from == std::wstring::npos)
        {
            return true;
        }
        // All of the words, in the name, the sort or any line of the label.
        std::wstring all = thing.name + L" " + thing.sort;
        for (const Line& l : thing.lines)
        {
            all += L" " + l.label + L" " + l.value;
        }
        all = lower(all);
        for (size_t at = from; at < wanted.size();)
        {
            size_t end = wanted.find(L' ', at);
            end = end == std::wstring::npos ? wanted.size() : end;
            if (end > at && all.find(wanted.substr(at, end - at)) == std::wstring::npos)
            {
                return false;
            }
            at = end + 1;
        }
        return true;
    }

    void drawChosen(float x, float y, float w, float h, bool onPaper)
    {
        if (onPaper)
        {
            Draw::fill(x, y, w, h, 0x33784614);
            return;
        }
        constexpr Color kGold = 0xFFD9B56A;
        Draw::fill(x, y, w, h, 0x1FD9B56A);
        Draw::rule(x, y, w, kGold, 2.0f);
        Draw::rule(x, y + h - 2.0f, w, kGold, 2.0f);
        Draw::fill(x, y + 2.0f, 2.0f, h - 4.0f, kGold);
        Draw::fill(x + w - 2.0f, y + 2.0f, 2.0f, h - 4.0f, kGold);
    }

    std::wstring seconds(float value)
    {
        const float rounded = std::round(value * 10.0f) / 10.0f;
        return rounded == std::floor(rounded) ? Fmt::format(L"{} s", static_cast<int>(rounded)) : Fmt::format(L"{:.1f} s", rounded);
    }

    std::wstring recharge(Source& source, const Hero& hero, int art, int level, bool socketed)
    {
        const Hero::Known* const known = hero.art(art);
        const int things = known && level > known->more ? known->more : 0;
        const float pace = isSpell(art) ? hero.spellPace : hero.artPace;
        float more = 0.0f;
        const float value = source.artRecharge(source.artNow(art), level - things, &more);
        return value > 0.0f && pace > 0.0f ? seconds((value + more * static_cast<float>(things + (socketed ? 1 : 0))) / pace) : std::wstring();
    }

    int withAgility(const Hero& hero, bool attack, int level)
    {
        const float base = attack ? hero.attack : hero.defense, times = attack ? hero.attackTimes : hero.defenseTimes;
        const std::span<const Curves::Effect> effects = Curves::of(8);
        const int now = hero.skill(8);
        const float more = effects.size() == 2 ? static_cast<float>(Curves::at(effects[attack ? 0 : 1], level) - Curves::at(effects[attack ? 0 : 1], now)) / 100.0f : 0.0f;
        return static_cast<int>(std::floor(base * (times + more) + 1e-3f));
    }

    std::wstring gives(Source& source, const Hero& hero, int skill, int level, std::wstring_view between)
    {
        std::wstring s;
        // Two of them: with the third of the armour's the line would be too small to read, and its card has them all.
        const std::span<const Curves::Effect> effects = Curves::of(skill);
        for (const Curves::Effect& e : effects.first(std::min<size_t>(effects.size(), 2)))
        {
            s += (s.empty() ? std::wstring() : std::wstring(between)) + Words::of(e.what) + L" " + Curves::shown(e, level, hero.level);
        }
        if (!s.empty())
        {
            return s;
        }
        if (const Lore::Entry* lore = Lore::skill(source, skill, hero.kind); lore && !lore->brief.empty())
        {
            return lore->brief;
        }
        // The game's own is a whole sentence: only where the line has room for it.
        const std::wstring& own = source.word(Game::SkillShort + static_cast<uint32_t>(skill));
        return Draw::wide(own, kSmall) < 560.0f ? own : std::wstring();
    }

    namespace
    {
        void placeOf(const Scene& scene, bool above)
        {
            Draw::place(above ? scene.aboveX : scene.leftX, above ? scene.aboveY : scene.leftY, scene.scale);
        }

        void under(Source& source, const Scene& scene)
        {
            placeOf(scene, true);
            if (scene.above == Scene::Above::Merchant)
            {
                drawMerchant(source, scene);
            }
            else if (scene.above == Scene::Above::Chest)
            {
                drawChest(source, scene);
            }
            else if (scene.above == Scene::Above::Smith)
            {
                drawSmith(source, scene);
            }
            else if (scene.above == Scene::Above::Master)
            {
                drawMaster(source, scene);
            }
            placeOf(scene, false);
            if (scene.left == Scene::Left::Backpack)
            {
                drawBackpack(source, scene);
            }
            else if (scene.left != Scene::Left::None)
            {
                drawPage(scene.left == Scene::Left::Arts);
            }
            for (const Scene::Cell& c : scene.cells)
            {
                placeOf(scene, c.where != Word::InPack);
                Zones::add(Spot::Thing, static_cast<int>(c.id), c.x, c.y, c.w, c.h);
            }
            if (scene.sheet)
            {
                Draw::place(scene.rightX, scene.rightY, scene.scale);
                drawSheet(source, scene);
            }
            else
            {
                // The game's list, every 19 of its lines: only what the mouse is on is asked of it.
                Draw::place(scene.rightX, scene.rightY, scene.scale);
                for (size_t i = 0; i < scene.picks.size(); ++i)
                {
                    if (scene.picks[i])
                    {
                        Zones::add(Spot::Pick, scene.picks[i], 1883.0f, (69.0f + 19.0f * static_cast<float>(i)) * 1.875f, 458.0f, 35.0f);
                    }
                }
            }
        }

        void book(Source& source, const Scene& scene)
        {
            if (scene.book != Scene::Book::None)
            {
                Draw::place(scene.bookX, scene.bookY, scene.scale);
                drawBook(source, scene);
            }
        }

        void over(Source& source, const Scene& scene)
        {
            const Hero* hero = source.hero();
            placeOf(scene, true);
            drawVeil(source, scene, true);
            placeOf(scene, false);
            if (scene.left == Scene::Left::Arts)
            {
                drawArts(source, scene);
            }
            else if (scene.left == Scene::Left::Combos)
            {
                drawCombos(source, scene);
            }
            else if (scene.left == Scene::Left::Backpack)
            {
                drawVeil(source, scene, false);
                drawFitting(source, scene);
                drawShelf(source, scene);
            }
            Cards::plain(scene.plain);
            if (const float k = scene.scale; scene.screenWide > 0.0f)
            {
                const auto window = [&](float x, float y, float left, float top, float right, float bottom) {
                    Cards::within({scene.screenWide, scene.screenHigh, x + left * k, y + top * k, x + right * k, y + bottom * k});
                };
                const Scene::Cell* const cell = scene.over == Spot::Thing ? scene.cell(scene.overId) : nullptr;
                if (scene.over == Spot::Art || scene.over == Spot::Combo || (cell && cell->where == Word::InPack))
                {
                    window(scene.leftX, scene.leftY, 0.0f, 637.0f, 1230.0f, 1440.0f);
                }
                else if (cell || scene.over == Spot::Bay || scene.over == Spot::Work || scene.over == Spot::Make)
                {
                    window(scene.aboveX, scene.aboveY, 0.0f, 0.0f, 1230.0f, 664.0f);
                }
                else
                {
                    window(scene.rightX, scene.rightY, 1863.0f, 0.0f, 2350.0f, 1425.0f);
                }
            }
            switch (scene.over)
            {
            case Spot::Gold:
                if (const Zone* zone = Zones::find(Spot::Gold, scene.overId); zone && hero && scene.sheet)
                {
                    Draw::place(scene.rightX, scene.rightY, scene.scale);
                    drawChosen(zone->left, zone->top, zone->wide, zone->high);
                    Cards::gold(source, *hero, 1852.0f, zone->top);
                }
                break;
            case Spot::Thing:
                if (const Scene::Cell* cell = scene.cell(scene.overId))
                {
                    placeOf(scene, cell->where != Word::InPack);
                    thingCard(source, scene);
                }
                break;
            case Spot::Art:
                // On the page of the combos the place of the art goes along with its number.
                if (const Zone* zone = Zones::find(Spot::Art, scene.overId); zone && hero && (scene.left == Scene::Left::Arts || scene.left == Scene::Left::Combos))
                {
                    drawChosen(zone->left, zone->top, zone->wide, zone->high);
                    Cards::art(source, *hero, scene.overId & 0xFFFF, scene.above != Scene::Above::None ? Cards::kAside : overPack(scene, zone->left - 36.0f, 636.0f));
                }
                break;
            case Spot::Combo:
                if (const Zone* zone = Zones::find(Spot::Combo, scene.overId); zone && scene.left == Scene::Left::Combos)
                {
                    drawChosen(zone->left, zone->top, zone->wide, zone->high);
                }
                break;
            case Spot::Bay:
                placeOf(scene, true);
                bayCard(source, scene);
                break;
            case Spot::Work:
                if (scene.above == Scene::Above::Smith)
                {
                    const auto place = std::find_if(scene.bays.begin(), scene.bays.end(), [](const Scene::Bay& b) { return b.what == Scene::Bay::For::Thing && b.id; });
                    placeOf(scene, true);
                    Cards::work(source, scene.overId, place == scene.bays.end() ? nullptr : source.thing(place->id), Cards::kAside);
                }
                break;
            case Spot::Make:
                placeOf(scene, true);
                Cards::make(source, makes(scene), scene.price, Cards::kAside);
                break;
            case Spot::Attribute: case Spot::AttributePoint: case Spot::Detail:
                if (const Zone* zone = Zones::find(scene.over == Spot::Detail ? Spot::Detail : Spot::Attribute, scene.overId); zone && hero && scene.sheet)
                {
                    Draw::place(scene.rightX, scene.rightY, scene.scale);
                    for (const Zone& z : Zones::all(zone->spot, zone->id))
                    {
                        drawChosen(z.left, z.top, z.wide, z.high);
                    }
                    if (scene.over == Spot::Detail)
                    {
                        Cards::detail(source, static_cast<Detail>(scene.overId), 1852.0f, zone->top);
                    }
                    else
                    {
                        Cards::attribute(source, *hero, scene.overId, 1252.0f, std::max(zone->top - 48.0f, 60.0f));
                    }
                }
                break;
            case Spot::Skill: case Spot::SkillPoint: case Spot::NewSkill:
                if (const Zone* zone = Zones::find(scene.over == Spot::NewSkill ? Spot::NewSkill : Spot::Skill, scene.overId); zone && hero && scene.sheet)
                {
                    Draw::place(scene.rightX, scene.rightY, scene.scale);
                    drawChosen(zone->left, zone->top, zone->wide, zone->high);
                    // The row of a new one says all there is to say.
                    if (scene.over != Spot::NewSkill)
                    {
                        Cards::skill(source, *hero, scene.overId, 1212.0f, zone->top - 48.0f);
                    }
                }
                break;
            case Spot::Pick:
                if (const Zone* zone = Zones::find(Spot::Pick, scene.overId); zone && hero)
                {
                    Draw::place(scene.rightX, scene.rightY, scene.scale);
                    drawChosen(zone->left, zone->top, zone->wide, zone->high);
                    Cards::skill(source, *hero, scene.overId, 1212.0f, zone->top - 48.0f);
                }
                break;
            case Spot::Worn:
                if (const Zone* zone = Zones::find(Spot::Worn, scene.overId); zone)
                {
                    const uint32_t id = source.wornAt(static_cast<Place>(scene.overId));
                    if (const Thing* thing = id ? source.thing(id) : nullptr; thing && !thing->ofHisOwn())
                    {
                        Draw::place(scene.rightX, scene.rightY, scene.scale);
                        drawChosen(zone->left, zone->top, zone->wide, zone->high);
                        Cards::worn(source, *thing, 1250.0f, zone->top + 40.0f);
                    }
                }
                break;
            default: break;
            }
            Cards::within({});
            if (scene.stable.there())
            {
                Draw::place(scene.stable.x, scene.stable.y, scene.stable.k);
                Cards::stable(source, scene);
            }
        }

        // The leather doesn't know what the mouse is on, nor what one searches for.
        Scene bare(Pass pass, const Scene& scene)
        {
            Scene s = scene;
            if (pass != Pass::Over)
            {
                s.over = Spot::None;
                s.overId = 0;
                s.filter = Sort::All;
                s.search.clear();
                s.typing = s.caret = false;
                s.stable = {};
            }
            return s;
        }
    }

    void paint(Pass pass, Source& source, const Scene& scene, nvrhi::ITexture* target)
    {
        Kept& kept = g_kept[static_cast<size_t>(pass)];
        if (pass == Pass::Under)
        {
            Draw::frame();
        }
        const uint32_t version = source.version();
        Scene now = bare(pass, scene);
        kept.anew = !kept.any || !Draw::good(kept.recording) || kept.version != version || !(kept.scene == now);
        if (kept.anew)
        {
            Words::use(source.language());
            g_now = &kept;
            kept.zones.clear();
            kept.figures.clear();
            Draw::start(kept.recording);
            pass == Pass::Under ? under(source, now) : pass == Pass::Book ? book(source, now) : over(source, now);
            Draw::finish();
            kept.scene = std::move(now);
            kept.version = version;
            kept.any = true;
        }
        Draw::play(kept.recording, target);
    }

    Painted painted(Pass pass)
    {
        const Kept& kept = g_kept[static_cast<size_t>(pass)];
        return {static_cast<uint32_t>(kept.recording.quads.size() / 4), static_cast<uint32_t>(kept.recording.runs.size()), kept.anew, kept.recording.whole};
    }

    void leave()
    {
        for (Kept& kept : g_kept)
        {
            kept = Kept();
        }
    }

    void leave(Pass pass)
    {
        g_kept[static_cast<size_t>(pass)] = Kept();
    }
}
