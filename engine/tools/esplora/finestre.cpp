#include "finestre.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "game/bestiary.h"
#include "ui/panels/codex.h"
#include "ui/panels/event_bar.h"
#include "ui/panels/quests.h"
#include "ui/sheets.h"
#include "ui/panels/cards.h"
#include "ui/panels/windows.h"

#include <cstdio>
#include <map>
#include <unordered_map>

namespace Finestre
{
    namespace Letters = Panels::Letters;     // not the overlay's
    namespace
    {
        using namespace Panels;

        std::wstring wide(std::string_view s)
        {
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
            std::wstring out(static_cast<size_t>(std::max(n, 0)), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
            return out;
        }

        std::vector<std::string> split(const std::string& s, char by)
        {
            std::vector<std::string> out;
            for (size_t from = 0;;)
            {
                const size_t to = s.find(by, from);
                out.push_back(s.substr(from, to == std::string::npos ? std::string::npos : to - from));
                if (to == std::string::npos)
                {
                    return out;
                }
                from = to + 1;
            }
        }

        std::wstring folder()
        {
            wchar_t name[MAX_PATH] = {};
            GetEnvironmentVariableW(L"ANCARIA_PROVA", name, MAX_PATH);
            return name;
        }

        std::string content(const std::wstring& path)
        {
            std::string all;
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") == 0 && f)
            {
                char block[65536];
                for (size_t n = 0; (n = std::fread(block, 1, sizeof(block), f)) > 0;)
                {
                    all.append(block, n);
                }
                std::fclose(f);
            }
            return all;
        }

        // The pictures of the things and the photos below.
        std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
        nvrhi::TextureHandle g_things, g_photos[4];
        struct Box { float x, y, w, h; };
        std::unordered_map<std::string, Box> g_boxes;
        float g_wide = 1.0f, g_high = 1.0f;

        struct Placed
        {
            uint32_t id;
            Word where;
            int column, row;
        };

        class Hero5 final : public Source
        {
        public:
            uint32_t version() override { return m_version; }

            bool read(const std::string& language)
            {
                const uint32_t next = m_version + 1;
                *this = Hero5();
                m_version = next;
                for (const std::string& line : split(content(folder() + L"\\prova_dati_" + std::wstring(language.begin(), language.end()) + L".txt"), '\n'))
                {
                    std::vector<std::string> f = split(line, '\t');
                    if (!f.back().empty() && f.back().back() == '\r')
                    {
                        f.back().pop_back();
                    }
                    const auto number = [&](size_t i) { return i < f.size() ? std::atoi(f[i].c_str()) : 0; };
                    if (f[0] == "L") m_language = number(1);
                    else if (f[0] == "W" && f.size() > 2) m_words[static_cast<uint32_t>(std::atoll(f[1].c_str()))] = plain(wide(f[2]));
                    else if (f[0] == "H" && f.size() > 2) hero(f[1], f[2]);
                    else if (f[0] == "T" && f.size() > 14) thing(f);
                    else if (f[0] == "A" && f.size() > 6) m_arts[number(1)] = {wide(f[2]), wide(f[3]), float(std::atof(f[4].c_str())), float(std::atof(f[5].c_str())), float(std::atof(f[6].c_str()))};
                    else if (f[0] == "N" && f.size() > 5) m_numbers[{number(1), number(2)}].push_back({{{wide(f[4]), wide(f[5]), Ink::White}, number(3) != 2}, number(3)});
                    else if (f[0] == "E" && f.size() > 3) artLabels[{number(1), number(2)}] = wide(f[3]);
                    else if (f[0] == "G" && f.size() > 2)
                    {
                        for (size_t i = 0; i + 1 < f[2].size(); i += 2)
                        {
                            artRecords[number(1)].push_back(static_cast<uint8_t>(std::strtoul(f[2].substr(i, 2).c_str(), nullptr, 16)));
                        }
                    }
                    else if (f[0] == "M" && f.size() > 2)
                    {
                        const std::vector<std::string> n = split(f[2], ' ');
                        for (size_t i = 0; i < 8 && i < n.size(); ++i)
                        {
                            adds[number(1)][i] = static_cast<float>(std::atof(n[i].c_str()));
                        }
                    }
                    else if (f[0] == "S" && f.size() > 3 && number(1) >= 0 && number(1) < 3)
                    {
                        Thing& t = m_works[static_cast<size_t>(number(1))];
                        t.type = static_cast<uint32_t>(number(2));
                        const std::wstring label = wide(f[3]);
                        describeWork(t, label, title(label), m_words[Game::To], {m_words[Game::Level], m_words[Game::LowestLevel]});
                        setRight(t.lines);
                    }
                    else if (f[0] == "V" && f.size() > 2 && number(1) >= 0 && number(1) < 2)
                    {
                        labels[0x80000000u + static_cast<uint32_t>(number(1))] = wide(f[2]);
                        describeHorse(m_horses[static_cast<size_t>(number(1))], wide(f[2]), m_words[Game::Price]);
                    }
                    else if (f[0] == "C" && f.size() > 4 && number(1) >= 0 && number(1) < 4)
                    {
                        Panels::Hero::Combo& c = m_hero.combos[static_cast<size_t>(number(1))];
                        c.recharge = static_cast<float>(std::atof(f[2].c_str()));
                        c.left = static_cast<float>(std::atof(f[3].c_str()));
                        for (const std::string& step : split(f[4], ' '))
                        {
                            const std::vector<std::string> of = split(step, ':');
                            c.steps.push_back({std::atoi(of[0].c_str()), of.size() > 1 ? std::atoi(of[1].c_str()) : 1});
                        }
                    }
                }
                return m_hero.kind != 0;
            }

            void eightSkills()
            {
                m_hero.skills = {{8, 12}, {2, 9}, {7, 15}, {25, 7}, {10, 11}, {12, 5}, {19, 4}};
                m_hero.newSkills = 1;
                ++m_version;
            }

            // These at level 1, as a hero who has just begun: "20,28".
            void onlySkills(const std::string& ids)
            {
                m_hero.skills.clear();
                for (const std::string& id : split(ids, ','))
                {
                    m_hero.skills.push_back({std::atoi(id.c_str()), 1});
                }
                m_hero.newSkills = m_hero.skills.size() < 8 ? m_hero.newSkills : 0;     // eight is all there is room for
                ++m_version;
            }

            // Another class, with these arts: ART:LEVEL:MORE,...
            void become(int kind, const std::string& arts)
            {
                m_hero.kind = kind;
                m_hero.known.clear();
                for (const std::string& art : split(arts, ','))
                {
                    const std::vector<std::string> of = split(art, ':');
                    const auto number = [&](size_t i) { return i < of.size() ? std::atoi(of[i].c_str()) : 0; };
                    if (number(0))
                    {
                        m_hero.known.push_back({number(0), std::max(number(1), 1), number(2), 0.0f});
                    }
                }
                ++m_version;
            }
            // The first rune in his backpack is one of this art.
            void teach(int art)
            {
                for (const Placed& p : m_placed)
                {
                    if (Thing& t = m_things[p.id]; p.where == Word::InPack && t.kind == Kind::Rune)
                    {
                        t.art = art;
                        t.usable = true;
                        break;
                    }
                }
                ++m_version;
            }

            std::map<uint32_t, std::wstring> labels;        // of the things as the game writes them; 0x80000000: the horses
            std::map<int, std::vector<uint8_t>> artRecords;
            std::map<std::pair<int, int>, std::wstring> artLabels;
            std::map<int, std::array<float, 8>> adds;      // by the class, 0: the others
            const std::map<int, uint32_t>& onHim() const { return m_worn; }

            // As if something had changed: everything is laid out anew.
            void touch() { ++m_version; }

            const std::vector<Placed>& placed() const { return m_placed; }

            int language() override { return m_language; }
            const std::wstring& word(uint32_t text) override { return m_words[text]; }
            const Panels::Hero* hero() override { return &m_hero; }
            const Thing* thing(uint32_t id) override
            {
                const auto found = m_things.find(id);
                return found == m_things.end() ? nullptr : &found->second;
            }
            const Thing* work(int button) override { return button >= 0 && button < 3 && !m_works[static_cast<size_t>(button)].name.empty() ? &m_works[static_cast<size_t>(button)] : nullptr; }
            // 0 and 2: his own.
            const Thing* horse(uint32_t id) override { return id < 3 && !m_horses[id % 2].name.empty() ? &m_horses[id % 2] : nullptr; }
            void noMount() { m_horses[0] = Thing(); }
            // So many sockets, all free.
            void drill(uint32_t id, int sockets)
            {
                if (const auto found = m_things.find(id); found != m_things.end())
                {
                    std::array<uint8_t, 8>& all = found->second.sockets;
                    all = {};
                    std::fill_n(all.begin(), std::min(static_cast<size_t>(sockets), all.size()), uint8_t{1});
                    found->second.socketsTaken = 0;
                }
            }
            uint32_t wornAt(Place place) override
            {
                const auto found = m_worn.find(static_cast<int>(place));
                return found == m_worn.end() ? 0 : found->second;
            }
            Place placeOf(const Thing& t) override
            {
                switch (t.kind)
                {
                case Kind::Weapon: return Place::Weapon;
                case Kind::Shield: return Place::Shield;
                case Kind::Helmet: return Place::Head;
                case Kind::Armor: return Place::Body;
                case Kind::Boots: return Place::Feet;
                case Kind::Gloves: return Place::Gloves;
                case Kind::Belt: return Place::Belt;
                case Kind::Ring: return Place::Ring1;
                case Kind::Amulet: return Place::Amulet1;
                default: return Place::None;
                }
            }
            int freeSockets() override
            {
                int n = 0;
                for (const auto& [place, id] : m_worn)
                {
                    n += m_things[id].socketCount() - m_things[id].socketsTaken;
                }
                return n;
            }
            uint32_t runeOf(int art) override
            {
                for (const Placed& p : m_placed)
                {
                    const Thing& t = m_things[p.id];
                    if (p.where == Word::InPack && t.kind == Kind::Rune && pageArt(t.art) == pageArt(art) && t.usable)
                    {
                        return p.id;
                    }
                }
                return 0;
            }
            std::vector<Line> artNumbers(int art, int level) override
            {
                const std::vector<ArtLine> all = artNumbers(art, level, false);
                return {all.begin(), all.end()};
            }
            std::vector<ArtLine> artNumbers(int art, int level, bool heard)
            {
                std::vector<ArtLine> all;
                for (const Number& n : m_numbers[{art, level}])
                {
                    if (n.when & (heard ? 2 : 1))
                    {
                        all.push_back(n.line);
                    }
                }
                return all;
            }
            float artRecharge(int art, int level, float* more) override
            {
                const auto found = m_arts.find(art);
                if (found == m_arts.end())
                {
                    return 0.0f;
                }
                if (more)
                {
                    *more = found->second.more;
                }
                return found->second.first + found->second.step * static_cast<float>(level - 1);
            }
            std::wstring artName(int art) override { return m_arts[art].name; }
            std::wstring artSays(int art) override { return m_arts[art].says; }
            Picture foe() override { return boxOf("nemico"); }
            Picture workDisc(int button) override { return work(button) ? boxOf(std::to_string(work(button)->type)) : Picture(); }
            const std::vector<Line>* detail(Detail of) override
            {
                // As the game's sheet has it, but for the words of these pictures' own.
                static std::array<std::vector<Line>, static_cast<size_t>(Detail::count)> s_all;
                std::vector<Line>& lines = s_all[static_cast<size_t>(of)];
                const auto word = [&](uint32_t text) { return m_words[text]; };
                switch (of)
                {
                case Detail::Foe:
                    lines = {{L"Ultimo nemico", {}}, {L"Capo dei goblin", {}}, {word(Game::Level), L"6"}, {L"Salute", L"212 / 340"}, {L"Probabilit\u00E0 di colpire", L"75%"}, {L"Probabilit\u00E0 di essere colpiti", L"48%"},
                        {word(Game::Damage), L"14-22"}, {L"Resistenza", L"31"}};
                    break;
                case Detail::Weapon: lines = {{word(Game::Damage), L"30-36"}, {word(Game::Physical), L"24-29"}, {word(Game::Physical + 1), L"6-7"}}; break;
                case Detail::Arts: return nullptr;
                default:
                    lines = {{L"Resistenza", {}}};
                    for (uint32_t i = 0; i < 4; ++i)
                    {
                        lines.push_back({word(Game::Physical + i), std::to_wstring(m_hero.resistances[i])});
                    }
                    lines.insert(lines.end(), {{L"Bonus all'armatura", L"+12%"}, {L"Velocit\u00E0 di movimento", L"104%"}, {L"Velocit\u00E0 d'attacco", L"118%"}, {L"Bonus di sopravvivenza", L"+3%"}});
                }
                return &lines;
            }

        private:
            static Picture boxOf(const std::string& name)
            {
                const auto found = g_boxes.find(name);
                if (found == g_boxes.end())
                {
                    return {};
                }
                const Box& b = found->second;
                return {g_things, b.x / g_wide, b.y / g_high, (b.x + b.w) / g_wide, (b.y + b.h) / g_high};
            }

            struct Art
            {
                std::wstring name, says;
                float first = 0.0f, step = 0.0f, more = 0.0f;
            };

            void hero(const std::string& key, const std::string& value)
            {
                std::vector<float> n;
                for (const std::string& v : split(value, ' '))
                {
                    n.push_back(static_cast<float>(std::atof(v.c_str())));
                }
                n.resize(std::max<size_t>(n.size(), 8));
                const auto whole = [&](size_t i) { return static_cast<int>(n[i]); };
                if (key == "id") m_hero.id = static_cast<uint32_t>(whole(0));
                else if (key == "kind") m_hero.kind = whole(0);
                else if (key == "name") m_hero.name = wide(value);
                else if (key == "level") m_hero.level = whole(0);
                else if (key == "attributes") for (size_t i = 0; i < 6; ++i) m_hero.attributes[i] = whole(i);
                else if (key == "points") { m_hero.attributePoints = whole(0); m_hero.skillPoints = whole(1); m_hero.newSkills = whole(2); }
                else if (key == "skills") for (size_t i = 0; i + 1 < split(value, ' ').size(); i += 2) m_hero.skills.push_back({whole(i), whole(i + 1)});
                else if (key == "known") for (size_t i = 0; i + 3 < split(value, ' ').size(); i += 4) m_hero.known.push_back({whole(i), whole(i + 1), whole(i + 2), n[i + 3]});
                else if (key == "health") { m_hero.health = whole(0); m_hero.healthMost = whole(1); }
                else if (key == "gold") m_hero.gold = whole(0);
                else if (key == "resistances") for (size_t i = 0; i < 4; ++i) m_hero.resistances[i] = whole(i);
                else if (key == "attack") { m_hero.attack = n[0]; m_hero.attackTimes = n[1]; }
                else if (key == "defense") { m_hero.defense = n[0]; m_hero.defenseTimes = n[1]; }
                else if (key == "pace") { m_hero.artPace = n[0]; m_hero.spellPace = n[1]; }
                else if (key == "experience") m_hero.experience = wide(value);
                else if (key == "hit") m_hero.hit = wide(value);
                else if (key == "weapon") m_hero.weapon = wide(value);
                else if (key == "arts") m_hero.arts = wide(value);
            }

            void thing(const std::vector<std::string>& f)
            {
                const auto n = [&](size_t i) { return std::atoi(f[i].c_str()); };
                Thing t;
                t.id = static_cast<uint32_t>(n(1));
                t.type = static_cast<uint32_t>(n(2));
                t.kind = static_cast<Kind>(n(3));
                t.art = n(4);
                t.wide = n(6);
                t.high = n(7);
                t.usable = n(8) != 0;
                for (size_t i = 0; i < f[12].size() && i < t.sockets.size() && f[12][i] != '-'; ++i)
                {
                    t.sockets[i] = static_cast<uint8_t>(f[12][i] - '0');
                }
                t.socketsTaken = n(13);
                labels[t.id] = wide(f[14]);
                describe(t, labels[t.id], m_words[Game::Price]);
                setRight(t.lines);
                t.price = n(5) >= 0 ? n(5) : t.price;
                // What lies in its sockets: "type,kind,wide,high,name~label=value~label;..."
                for (std::string rest = f.size() > 15 ? f[15] : std::string(); !rest.empty();)
                {
                    const std::string one = rest.substr(0, rest.find(';'));
                    rest.erase(0, one.size() + 1);
                    Inside in;
                    int kind = 0, read = 0;
                    if (std::sscanf(one.c_str(), "%u,%d,%d,%d,%n", &in.type, &kind, &in.wide, &in.high, &read) < 4)
                    {
                        continue;
                    }
                    in.kind = static_cast<Kind>(kind);
                    std::string says = one.substr(static_cast<size_t>(read));
                    in.name = wide(says.substr(0, says.find('~')));
                    while (says.find('~') != std::string::npos)
                    {
                        says.erase(0, says.find('~') + 1);
                        const std::string line = says.substr(0, says.find('~'));
                        const size_t is = line.find('=');
                        in.lines.push_back({wide(line.substr(0, is)), is == std::string::npos ? std::wstring() : wide(line.substr(is + 1))});
                    }
                    t.inside.push_back(std::move(in));
                }
                if (f[9] == "worn")
                {
                    m_worn[n(10)] = t.id;
                }
                else
                {
                    m_placed.push_back({t.id, f[9] == "stall" ? Word::OnSale : f[9] == "chest" ? Word::InChest : Word::InPack, n(10), n(11)});
                }
                m_things[t.id] = std::move(t);
            }

            uint32_t m_version = 0;
            int m_language = 0;
            std::unordered_map<uint32_t, std::wstring> m_words;
            Panels::Hero m_hero;
            std::map<uint32_t, Thing> m_things;
            std::vector<Placed> m_placed;
            std::map<int, uint32_t> m_worn;
            std::map<int, Art> m_arts;
            struct Number { ArtLine line; int when; };      // 1 before the game's label was seen, 2 after
            std::map<std::pair<int, int>, std::vector<Number>> m_numbers;
            std::array<Thing, 3> m_works;
            std::array<Thing, 2> m_horses;      // his own, the one for sale
        };

        Hero5 g_hero;
        Scene g_scene;
        int g_photo = 0;                    // which of the photos lies below, -1: none
        int g_w = 0, g_h = 0;
        int g_places = 2;        // for weapons and for arts, on the bar of the game
        double g_milliseconds = 0.0;        // of the processor, for our two passes of the last one
        nvrhi::TimerQueryHandle g_timer;
        bool g_timed = false;

        // A picture in a box of the screen's pixels, as large as fits.
        void thingIn(const Thing& t, float x, float y, float w, float h, const char* kind)
        {
            const std::string type = std::to_string(t.type);
            auto found = g_boxes.find(kind + type);
            found = found == g_boxes.end() ? g_boxes.find(type) : found;
            if (found == g_boxes.end())
            {
                return;
            }
            const Box& b = found->second;
            const float k = std::min(w / b.w, h / b.h), pw = b.w * k, ph = b.h * k;
            Draw::picture(g_things, x + (w - pw) * 0.5f, y + (h - ph) * 0.5f, pw, ph, b.x / g_wide, b.y / g_high, (b.x + b.w) / g_wide, (b.y + b.h) / g_high);
        }

        // The game draws the sockets on the thing itself, down on the left.
        void socketsOn(const Thing& t, float x, float y, float h)
        {
            const float k = g_scene.scale;
            for (const uint8_t socket : t.sockets)
            {
                if (socket)
                {
                    const std::array<float, 4> at = {x + 3.0f * k, y + h - 17.0f * k, 16.0f * k, 16.0f * k};
                    Draw::piece(socket == 3 ? Piece::SocketGold : socket == 2 ? Piece::SocketSilver : Piece::SocketBronze, at[0], at[1], at[2], at[3]);
                    x += 17.0f * k;
                }
            }
        }

        void drawFigures(Pass pass)
        {
            Draw::layer();
            Draw::place(0.0f, 0.0f, 1.0f);
            for (const Figure& f : figures(pass))
            {
                thingIn(f.thing, f.x, f.y, f.w, f.h, f.w > f.h * 1.9f ? "l_" : f.h > 100.0f * g_scene.scale ? "g_" : "");
            }
        }

        long long clock()
        {
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            return t.QuadPart;
        }

        // What the game draws itself: the things in their cells, those he wears, the picture of the page of the arts.
        void drawGame()
        {
            const float k = g_scene.scale;
            drawFigures(Pass::Under);
            for (const Scene::Cell& c : g_scene.cells)
            {
                const float left = c.where == Word::InPack ? g_scene.leftX : g_scene.aboveX, top = c.where == Word::InPack ? g_scene.leftY : g_scene.aboveY;
                if (const Thing* t = g_hero.thing(c.id))
                {
                    thingIn(*t, left + (c.x + 2.0f) * k, top + (c.y + 2.0f) * k, (c.w - 4.0f) * k, (c.h - 4.0f) * k, "");
                    socketsOn(*t, left + c.x * k, top + c.y * k, c.h * k);
                }
            }
            if (g_scene.sheet)
            {
                for (int place = 0; place < static_cast<int>(Place::Weapon); ++place)
                {
                    const uint32_t id = g_hero.wornAt(static_cast<Place>(place));
                    const Zone* zone = Zones::find(Spot::Worn, place);
                    if (const Thing* t = id && zone ? g_hero.thing(id) : nullptr)
                    {
                        thingIn(*t, zone->x + 4.0f * k, zone->y + 4.0f * k, zone->w - 8.0f * k, zone->h - 8.0f * k, "");
                        socketsOn(*t, zone->x, zone->y, zone->h);
                    }
                }
            }
            const auto within = [&](const Thing& t, float x, float y, float w, float h, const char* kind) {
                thingIn(t, g_scene.aboveX + x * k, g_scene.aboveY + y * k, w * k, h * k, kind);
            };
            for (const Scene::Bay& b : g_scene.bays)
            {
                const Thing* t = b.what == Scene::Bay::For::Symbol || b.what == Scene::Bay::For::Art || b.what == Scene::Bay::For::Button ? nullptr : g_hero.thing(b.id);
                if (t)
                {
                    // Of the smith's place it takes as many cells as it has.
                    const float w = b.what == Scene::Bay::For::Thing ? static_cast<float>(t->wide) * 60.0f - 4.0f : 100.0f, h = b.what == Scene::Bay::For::Thing ? static_cast<float>(t->high) * 60.0f - 4.0f : 100.0f;
                    within(*t, b.x + (b.w - w) * 0.5f, b.y + (b.h - h) * 0.5f, w, h, "");
                }
            }
            for (int i = 0; i < 3 && g_scene.above == Scene::Above::Smith; ++i)
            {
                constexpr float kAt[3][2] = {{1017.0f, 415.0f}, {1135.0f, 415.0f}, {1076.0f, 536.0f}};
                if (const Thing* t = g_hero.work(i))
                {
                    within(*t, kAt[i][0] - 55.0f, kAt[i][1] - 55.0f, 110.0f, 110.0f, "");
                }
            }
            if (g_scene.left == Scene::Left::Arts || g_scene.left == Scene::Left::Combos)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const Box& b = g_boxes[(g_scene.left == Scene::Left::Arts ? "albero" : "combo_f") + std::to_string(i + 1)];
                    const float w = i == 2 ? 240.0f : 480.0f;
                    Draw::picture(g_things, g_scene.leftX + 480.0f * static_cast<float>(i) * k, g_scene.leftY + 735.0f * k, w * k, 480.0f * k, b.x / g_wide, b.y / g_high,
                        (b.x + b.w * w / 480.0f) / g_wide, (b.y + b.h) / g_high);
                }
            }
        }

        // p=evento: the bar of an attack at the top; n=37 have fallen, of meta=85, t=462 seconds are left, lampo=0..100 one more has just fallen.
        bool g_eventShown = false;
        Panels::EventBar::Shown g_event;

        // p=missioni: the quests at the left of the screen; piega=1 folded, nuove=1 with news, sopra=ID the mouse on it, tante=1 more than fit.
        bool g_questsShown = false;
        Panels::Quests::Shown g_quests;
        void questsOf(bool many)
        {
            using Panels::Quests::Group;
            using Panels::Quests::Row;
            g_quests = {};
            g_quests.rows = {
                {40, Group::Story, L"La marcia verso Bravewall", L"Porta la notizia dell'attacco al barone DeMordrey, nel castello di Bravewall.", 1240, 28, true},
                {31, Group::Side, L"Il tesoro del fabbro", L"Il fabbro di Bellevue ha perso il suo martello nella caverna a nord del fiume. Ritrovalo e riportaglielo prima che faccia notte.", 185, 6, true},
                {30, Group::Side, L"Una lettera per Mascarell", L"Consegna la lettera alla guardia della porta.", 430, 13, false, true},
                {22, Group::Side, L"Lupi alla fattoria dei tre mulini vecchi", L"Uccidi il capobranco.", 60, 20},
                {18, Group::Side, L"L'erborista", L"", -1, 0, false, false, true},
                {50, Group::Event, L"Gli orchi marciano su Bellevue", L"Difendi la citta': 63 su 100.", 95, 2},
            };
            for (int i = 0; many && i < 9; ++i)
            {
                g_quests.rows.insert(g_quests.rows.begin() + 4, {60 + i, Group::Side, L"Un'altra missione " + std::to_wstring(i), L"Vai dove dice il libro, e torna a raccontarlo a chi te l'ha chiesto.", 300 + 90 * i, 3 * i});
            }
        }

        // p=libro: the book of beasts, cap=0..11 the chapter (11: the drawings), foglia= its leaf, n= the beast or the drawing on the right-hand page, uccisi= how many
        // of it, buio=N every Nth unknown, sopra=ID the mouse on it. ANCARIA_NOMI: the folder with the names (agenti\libro_mostri\nomi), as the game has them.
        bool g_codexShown = false;
        Panels::Codex::Shown g_codex;
        void codexOf(const std::string& language, int chapter, int leaf, int number, int slain, int dark, int over, int fresh)
        {
            using namespace Panels::Codex;
            wchar_t folder[MAX_PATH] = {};
            GetEnvironmentVariableW(L"ANCARIA_NOMI", folder, MAX_PATH);
            const std::map<std::string, const wchar_t*> kFiles = {{"en", L"US"}, {"it", L"IT"}, {"de", L"DE"}, {"fr", L"FR"}, {"es", L"SP"}, {"pl", L"PL"}, {"cs", L"CZ"}, {"pt", L"PT"}, {"ja", L"JP"}};
            const auto file = kFiles.find(language);
            const std::vector<std::string> names = split(content(std::wstring(folder) + L"\\" + (file == kFiles.end() ? L"US" : file->second) + L".txt"), '\n');
            g_codex = {};
            g_codex.chapter = chapter;
            g_codex.width = g_w;
            g_codex.height = g_h;
            g_codex.over = over;
            if (chapter == kDrawings)
            {
                const int all = static_cast<int>(Sheets::places().size());
                for (int i = 0; i < all; ++i)
                {
                    g_codex.cells.push_back({i, {}, dark && i % dark == dark - 1 ? 0 : i % 3 == 1 ? 2 : 1, false});
                    g_codex.known += g_codex.cells.back().rank ? 1 : 0;
                }
                g_codex.of = all;
                if (all)
                {
                    g_codex.chosen = g_codex.cells[static_cast<size_t>(std::clamp(number, 0, all - 1))];
                    g_codex.town = L"Porto Vallum";
                }
                return;
            }
            const std::span<const Bestiary::Beast> all = Bestiary::all();
            const auto cell = [&](int i) {
                const bool known = !(dark && i % dark == dark - 1);
                const bool boss = all[static_cast<size_t>(i)].boss;
                const uint32_t many = i == number ? static_cast<uint32_t>(slain) : boss ? static_cast<uint32_t>(i % 30 + 1) : static_cast<uint32_t>(i * 337 % 1700 + 1);
                return Cell{i, known && many ? wide(names.size() > static_cast<size_t>(i) ? names[static_cast<size_t>(i)] : "?") : std::wstring(), known ? Bestiary::rank(boss, many) : 0, boss};
            };
            int at = 0;
            for (int i = 0; i < static_cast<int>(all.size()); ++i)
            {
                if (static_cast<int>(all[static_cast<size_t>(i)].kin) != chapter)
                {
                    continue;
                }
                const Cell c = cell(i);
                g_codex.known += c.name.empty() ? 0 : 1;
                if (at / kOnPage == leaf)
                {
                    g_codex.cells.push_back(c);
                }
                ++at;
            }
            g_codex.of = at;
            g_codex.leaves = (at + kOnPage - 1) / kOnPage;
            g_codex.leaf = leaf;
            g_codex.chosen = cell(number);
            g_codex.slain = static_cast<uint32_t>(slain);
            g_codex.level = 23;
            g_codex.placed = all[static_cast<size_t>(number)].placed;
            for (int i = 0; i < fresh && i < static_cast<int>(g_codex.cells.size()); ++i)
            {
                g_codex.cells[static_cast<size_t>(i)].fresh = !g_codex.cells[static_cast<size_t>(i)].name.empty();
                g_codex.fresh = 1u << chapter | 1u << (chapter + 3) % kKins;
                g_codex.freshNext = g_codex.leaves > 1;
            }
        }

        // p=lettere: the alphabets, in both fonts.
        bool g_alphabets = false;
        void drawAlphabets()
        {
            constexpr const wchar_t* kLines[] = {L"\u00E0\u00E1\u00E2\u00E3\u00E4\u00E5\u0105 \u00E8\u00E9\u00EA\u00EB\u011B\u0119 \u00EC\u00ED\u00EE\u00EF \u00F2\u00F3\u00F4\u00F5\u00F6\u0151 \u00F9\u00FA\u00FB\u00FC\u016F\u0171 \u00FD\u00FF",
                L"\u00E7\u0107\u010D \u010F\u0165 \u0142 \u00F1\u0144\u0148 \u0159 \u015B\u0161 \u017A\u017C\u017E \u00E6\u0153\u00DF \u00BF\u00A1 \u00B7 \u2026 \u2014 \u2212 \u00AB\u00BB",
                L"\u00C0\u00C1\u00C2\u00C3\u00C4\u0104 \u00C8\u00C9\u00CA\u00CB\u011A\u0118 \u00CC\u00CD\u00CE\u00CF \u00D2\u00D3\u00D4\u00D5\u00D6\u0150",
                L"\u00D9\u00DA\u00DB\u00DC\u016E\u0170 \u00DD \u00C7\u0106\u010C \u010E\u0164 \u0141 \u00D1\u0143\u0147 \u0158 \u015A\u0160 \u0179\u017B\u017D",
                L"Agilit\u00E9 Agilit\u00E0 Virt\u00F9 Cos\u00EC Tvrd\u00FD z\u00E1sah Zwinno\u015B\u0107 Pot\u0119\u017Cne Combina\u00E7\u00E3o", L"BOJOV\u00C1 UM\u011AN\u00CD COMBINA\u00C7\u00C3O UK\u0141AD \u5F37\u6253 \u0441\u0438\u043B\u0430"};
            Draw::place(0.0f, 0.0f, 1.0f);
            Draw::fill(0.0f, 0.0f, 2560.0f, 1440.0f, 0xFF14110E);
            float y = 20.0f;
            for (const Letters::Face face : {Letters::Face::Fancy, Letters::Face::Plain})
            {
                for (const wchar_t* line : kLines)
                {
                    Draw::text(line, 30.0f, y, Style{84.0f, 100.0f, Ink::White, face});
                    Draw::text(line, 1980.0f, y + 30.0f, Style{30.0f, 36.0f, Ink::White, face});
                    y += 116.0f;
                }
            }
        }

        void draw(nvrhi::ITexture* target)
        {
            static Recording photo, game, figures;
            LARGE_INTEGER per;
            QueryPerformanceFrequency(&per);
            const double one = 1000.0 / static_cast<double>(per.QuadPart);
            DDrawRhi::Context::Cmd* cmd = DDrawRhi::Context::commands();
            if (g_reading && !g_things)
            {
                g_things = DDrawRhi::Anc::upload(cmd, g_reading->pictures[0], "things of the proof");
                for (size_t i = 0; i < std::size(g_photos); ++i)
                {
                    g_photos[i] = DDrawRhi::Anc::upload(cmd, g_reading->pictures[i + 1], "photo of the game");
                }
            }
            if (!g_timer)
            {
                g_timer = DDrawRhi::Context::device()->createTimerQuery();
            }
            Draw::start(photo);
            Draw::place(0.0f, 0.0f, 1.0f);
            if (g_photo >= 0)
            {
                // A screen that isn't 16:9 shows the middle of it.
                const float w = static_cast<float>(g_w), h = static_cast<float>(g_h), across = std::min(1.0f, w / h * 0.5625f), down = std::min(1.0f, h / w / 0.5625f);
                Draw::picture(g_photos[g_photo], 0.0f, 0.0f, w, h, (1.0f - across) * 0.5f, (1.0f - down) * 0.5f, (1.0f + across) * 0.5f, (1.0f + down) * 0.5f);
                // Its bar as large as it really is there, and the places a higher hero has.
                const float k = g_scene.scale;
                const auto part = [&](float x, float y, float pw, float ph, float shift) {
                    Draw::picture(g_photos[g_photo], w * 0.5f + (x - 1280.0f + shift) * k, h + (y - 1440.0f) * k, pw * k, ph * k, x / 2560.0f, y / 1440.0f, (x + pw) / 2560.0f, (y + ph) / 1440.0f);
                };
                part(755.0f, 1286.0f, 1095.0f, 154.0f, 0.0f);
                for (int i = 2; i < g_places; ++i)
                {
                    part(810.0f, 1290.0f, 124.0f, 150.0f, -124.5f * static_cast<float>(i - 1));
                    part(1643.0f, 1290.0f, 122.0f, 150.0f, 122.0f * static_cast<float>(i - 1));
                }
            }
            Draw::finish();
            Draw::play(photo, target);

            const bool timed = !g_timed;
            if (timed)
            {
                cmd->beginTimerQuery(g_timer);
            }
            const long long a = clock();
            paint(Pass::Under, g_hero, g_scene, target);
            const long long b = clock();
            Draw::start(game);
            g_alphabets ? drawAlphabets() : drawGame();
            Draw::finish();
            Draw::play(game, target);
            const long long c = clock();
            paint(Pass::Book, g_hero, g_scene, target);
            paint(Pass::Over, g_hero, g_scene, target);
            if (g_questsShown)
            {
                Panels::Quests::draw(g_quests, target);
            }
            if (g_codexShown)
            {
                Panels::Codex::draw(g_codex, target);
            }
            if (g_eventShown)
            {
                Panels::EventBar::draw(g_event, target);
            }
            const long long d = clock();
            Draw::start(figures);
            drawFigures(Pass::Book);
            drawFigures(Pass::Over);
            Draw::finish();
            Draw::play(figures, target);
            if (timed)
            {
                cmd->endTimerQuery(g_timer);
                g_timed = true;
            }
            g_milliseconds = static_cast<double>(b - a + d - c) * one;
        }

        bool timed()
        {
            char value[8] = {};
            return GetEnvironmentVariableA("ANCARIA_TEMPI", value, sizeof(value)) > 0;
        }

        std::string narrow(std::wstring_view s)
        {
            std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr);
            return out;
        }

        // ANCARIA_SCRITTE: a file for every text of every scene with its box, no photos (agenti\finestre\strumenti\scritte.py reads it).
        FILE* texts()
        {
            static FILE* const file = [] {
                char path[MAX_PATH] = {};
                FILE* f = nullptr;
                return GetEnvironmentVariableA("ANCARIA_SCRITTE", path, sizeof(path)) > 0 && fopen_s(&f, path, "wb") == 0 ? f : nullptr;
            }();
            return file;
        }

        bool frame(IDirect3DDevice7* device, const Tools& tools)
        {
            device->BeginScene();
            const bool drawn = DDrawRhi::over(device, &draw);
            device->EndScene();
            tools.present();
            return drawn;
        }

        std::string g_language;

        bool sceneOf(const std::string& text)
        {
            g_scene = Scene();
            std::map<std::string, std::string> with;
            for (const std::string& part : split(text, '&'))
            {
                const size_t is = part.find('=');
                with[part.substr(0, is)] = is == std::string::npos ? "1" : part.substr(is + 1);
            }
            const auto number = [&](const char* key) { return with.count(key) ? std::atoi(with[key].c_str()) : 0; };
            const std::string language = with.count("l") ? with["l"] : "it";
            if (!g_hero.read(language))
            {
                std::printf("errore: non leggo l'eroe della prova in lingua %s (ANCARIA_PROVA?)\n", language.c_str());
                return false;
            }
            if (number("classe"))
            {
                g_hero.become(number("classe"), with["sa"]);
            }
            if (number("runa"))
            {
                g_hero.teach(number("runa"));
            }
            if (number("otto"))
            {
                g_hero.eightSkills();
            }
            if (with.count("sue"))     // these skills and no others: sue=20,28
            {
                g_hero.onlySkills(with["sue"]);
            }
            // As UiCanvas and the first places of [UI.Layout] have it: 1024 x 768 as large as fits (scala=: smaller), the backpack at the bottom.
            const float w = static_cast<float>(g_w), h = static_cast<float>(g_h), fit = std::min(w / 1024.0f, h / 768.0f);
            const float k = (with.count("scala") ? std::min(static_cast<float>(std::atof(with["scala"].c_str())), fit) : fit) / 1.875f;
            g_scene.scale = k;
            g_scene.leftY = h - 1440.0f * k;
            g_scene.rightX = w - 2560.0f * k;
            g_scene.bookX = g_scene.rightX * 0.5f;
            g_scene.bookY = g_scene.leftY * 0.5f;
            g_scene.screenHigh = h;
            // The bar in the middle: the photos have two places for weapons and two for arts, the others go on outwards.
            g_places = with.count("posti") ? std::clamp(number("posti"), 1, 5) : 2;
            const float more = static_cast<float>(g_places - 2), middle = w * 0.5f / k;
            g_scene.shelfRoom = middle - 468.0f - 124.5f * more;
            g_scene.tight = middle + 482.0f + 122.0f * more > g_scene.rightX / k + 1863.0f && h / k - 142.0f < 1425.0f;
            std::string page = with["p"].empty() ? "zaino" : with["p"];
            const bool book = page == "abilita" || page == "libroarti", picking = page == "scegli";
            g_scene.picks.clear();
            for (const int skill : {14, 12, 19, 7, 25, 10, 22, 3})
            {
                if (picking)
                {
                    g_scene.picks.push_back({static_cast<int>(g_scene.picks.size()), skill, {}});
                }
            }
            g_alphabets = page == "lettere";
            g_questsShown = page == "missioni";
            if (g_questsShown)
            {
                questsOf(number("tante") != 0);
                g_quests.scale = k;
                g_quests.high = h / k;
                g_quests.folded = number("piega") != 0;
                g_quests.news = number("nuove") != 0;
                g_quests.over = with.count("sopra") ? number("sopra") : Panels::Quests::kNothing;
            }
            g_codexShown = page == "libro";
            if (g_codexShown)
            {
                codexOf(language, number("cap"), number("foglia"), number("n"), with.count("uccisi") ? number("uccisi") : 640, number("buio"), with.count("sopra") ? number("sopra") : Panels::Codex::kNothing, number("nuovi"));
            }
            g_eventShown = page == "evento";
            if (g_eventShown)
            {
                constexpr const wchar_t* kTitles[] = {L"Orc invasion  \x00B7  Silver Creek", L"Invasione degli orchi  \x00B7  Porto Vallum", L"Orküberfall  \x00B7  Porto Vallum",
                    L"Invasion des orques  \x00B7  Porto Vallum", L"Invasión de orcos  \x00B7  Porto Vallum", L"Najazd orków  \x00B7  Porto Vallum", L"Orktámadás  \x00B7  Porto Vallum",
                    L"Нашествие орков  \x00B7  Порто Валлум", L"Nájezd skřetů  \x00B7  Porto Vallum", L"Invasão dos orcs  \x00B7  Porto Vallum", L"オークの襲来  \x00B7  ポルト・ヴァルム"};
                g_event = {kTitles[std::clamp(Panels::Words::used(), 0, 10)], number("n"), with.count("meta") ? number("meta") : 85, with.count("t") ? number("t") : 462, 0, number("lampo"), k, w / k};
                g_event.full = g_event.done * 1000 / std::max(g_event.goal, 1);
            }
            page = g_alphabets || g_questsShown || g_codexShown || g_eventShown ? "nulla" : page;
            g_photo = g_questsShown || g_codexShown || g_eventShown ? 0 : page == "nulla" ? -1 : picking ? 3 : book ? 2 : page == "arti" ? 1 : 0;
            // sx=: what stands below another window.
            const std::string below = with.count("sx") ? with["sx"] : page == "maestro" ? "combo" : page;
            g_scene.left = book || picking || page == "nulla" || page == "cavallo" ? Scene::Left::None : below == "arti" ? Scene::Left::Arts : below == "combo" ? Scene::Left::Combos : Scene::Left::Backpack;
            g_scene.above = page == "mercante" ? Scene::Above::Merchant : page == "baule" ? Scene::Above::Chest : page == "fabbro" ? Scene::Above::Smith :
                page == "maestro" || page == "scambio" ? Scene::Above::Master : Scene::Above::None;
            g_scene.stall = page == "scambio" ? 1 : 0;
            g_scene.side = page == "baule" && with.count("lato") ? number("lato") : -1;        // lato=: of the chest that all heroes share; aspetta=: how many wait for a place there
            g_scene.sideWaits = number("aspetta");
            g_scene.book = page == "abilita" ? Scene::Book::Skills : page == "libroarti" ? Scene::Book::Arts : Scene::Book::None;
            g_scene.plain = number("vecchia") != 0;
            g_scene.sheet = !book && !picking && page != "nulla" && page != "cavallo";
            using For = Scene::Bay::For;
            const auto things = [&](const char* key) {
                std::vector<uint32_t> ids;
                for (const std::string& id : split(with[key], ','))
                {
                    ids.push_back(static_cast<uint32_t>(std::atoi(id.c_str())));
                }
                return ids;
            };
            // Where the game has them (panels.cpp).
            g_scene.alone = true;
            if (page == "fabbro")
            {
                g_scene.bays = {{For::Thing, static_cast<uint32_t>(number("dentro")), 30.0f, 120.0f, 180.0f, 300.0f}};
                if (number("fori"))
                {
                    g_hero.drill(static_cast<uint32_t>(number("dentro")), number("fori"));
                }
                const Thing* const lies = g_hero.thing(static_cast<uint32_t>(number("dentro")));
                // nei=a1,a2,1234: what lies in its rings, arts of the smith's (0 to 2) and things.
                const std::vector<std::string> in = split(with["nei"], ',');
                for (int i = 0; lies && i < lies->socketCount() - lies->socketsTaken; ++i)
                {
                    const std::string what = static_cast<size_t>(i) < in.size() ? in[static_cast<size_t>(i)] : std::string();
                    const bool art = what.starts_with('a');
                    g_scene.bays.push_back({For::Socket, art ? 0u : static_cast<uint32_t>(std::atoi(what.c_str())), 30.0f + 165.0f * static_cast<float>(i), 435.0f, 120.0f, 120.0f, !what.empty(),
                        art ? std::atoi(what.c_str() + 1) : -1});
                }
                g_scene.writesBeside = g_scene.writesBelow = number("scrive_lui") != 0;
            }
            else if (page == "maestro")
            {
                g_scene.bays = {{For::Symbol, static_cast<uint32_t>(number("simbolo")), 30.0f, 172.5f, 166.9f, 165.0f}};
                const std::vector<uint32_t> arts = with.count("arti") ? things("arti") : std::vector<uint32_t>();
                for (size_t i = 0; i < 4 && number("simbolo"); ++i)
                {
                    g_scene.bays.push_back({For::Art, i < arts.size() ? arts[i] : 0, 30.0f + 165.0f * static_cast<float>(i), 397.5f, 120.0f, 120.0f});
                }
                if (number("simbolo"))
                {
                    g_scene.bays.push_back({For::Button, with.count("arti") ? 1u : 0u, 810.0f, 397.5f, 114.4f, 112.5f});
                }
                g_scene.writesBeside = g_scene.writesBelow = !arts.empty();
            }
            else if (page == "scambio")
            {
                const std::vector<uint32_t> runes = things("rune");
                for (size_t i = 0; i < 4; ++i)
                {
                    g_scene.bays.push_back({For::Rune, i < runes.size() ? runes[i] : 0, 30.0f + 196.9f * static_cast<float>(i), 172.5f, 166.9f, 165.0f});
                }
                g_scene.bays.push_back({For::Made, 0, 315.0f, 375.0f, 166.9f, 165.0f});
                g_scene.bays.push_back({For::Button, runes.size() > 1 ? 1u : 0u, 810.0f, 397.5f, 114.4f, 112.5f});
            }
            g_scene.price = with.count("prezzo") ? number("prezzo") : -1;
            if (page == "cavallo")
            {
                // suo=1: his own; cura=: what it costs to heal it. The game's box stands in the middle of its 1024 x 768.
                const bool his = number("suo") != 0;
                const int price = with.count("prezzo") ? number("prezzo") : his ? 727 : 40072, healing = number("cura");
                // As wide as the game's letters are, which are of the size of ours at 40; the middles are those of its box.
                const auto word = [&](bool there, uint32_t text, int middle) {
                    const int half = static_cast<int>(Draw::wide(g_hero.word(text), Panels::kText.at(40.0f, 47.0f)) / 3.75f);
                    return there ? std::pair{middle - half, middle + half} : std::pair{0, 0};
                };
                g_scene.stable = {his ? 2u : 1u, his || number("apiedi") ? 0u : 2u, his, price, his ? healing : -1, L"0/0", {}, {}, number("bardatura") != 0, number("borse") != 0, {},
                    {word(healing > 0, Panels::Game::Heal, 326), word(his || g_hero.hero()->gold >= price, his ? Panels::Game::Sell : Panels::Game::Buy, 512), word(true, Panels::Game::Leave, 698)},
                    (w - 1920.0f * k) * 0.5f, (h - 1440.0f * k) * 0.5f, k};
            }
            if (number("apiedi"))
            {
                g_hero.noMount();
            }
            g_scene.filter = static_cast<Sort>(number("f"));
            g_scene.search = wide(with["q"]);
            g_scene.typing = number("scrive") != 0;
            g_scene.bookSkill = book && number("ab") ? number("ab") : 8;
            g_scene.bookArt = book && number("ar") ? number("ar") : 1062;
            // The one of his two pages that has it: he knows some of each kind.
            g_scene.bookShown = Panels::isSpell(g_scene.bookArt) ? Scene::Shown::Spells : Scene::Shown::Blows;
            for (const Placed& p : g_hero.placed())
            {
                const Thing* t = g_hero.thing(p.id);
                const bool inBay = std::any_of(g_scene.bays.begin(), g_scene.bays.end(), [&](const Scene::Bay& b) { return b.id == p.id && b.what != For::Art && b.what != For::Symbol; });
                const bool shown = p.where == Word::InPack ? g_scene.left == Scene::Left::Backpack : p.where == Word::OnSale ? page == "mercante" : page == "baule" && !number("vuoto");
                if (shown && !inBay)
                {
                    const float top = p.where == Word::InPack ? kPackCells : p.where == Word::OnSale ? kStallCells : kChestCells;
                    g_scene.cells.push_back({p.id, p.where, p.column * 60.0f, top + p.row * 60.0f, t->wide * 60.0f, t->high * 60.0f});
                }
            }
            if (!book)
            {
                const auto on = [&](const char* key, Spot spot) {
                    if (with.count(key))
                    {
                        g_scene.over = spot;
                        g_scene.overId = number(key);
                    }
                };
                on("o", Spot::Thing);
                on("ab", picking ? Spot::Pick : Spot::Skill);
                on("ar", Spot::Art);
                on("add", Spot::Worn);
                on("posto", Spot::Bay);
                on("bot", Spot::Work);
                on("fa", Spot::Make);
                on("att", Spot::Attribute);
                on("det", Spot::Detail);
                on("sim", Spot::Combo);
                on("parola", Spot::Horse);
                on("oro", Spot::Gold);
                if (number("nuova"))
                {
                    g_scene.over = Spot::NewSkill;
                    g_scene.overId = 0;
                }
            }
            return true;
        }
    }

    bool photos(IDirect3DDevice7* device, int w, int h, const std::string& scenes, const std::string& photo, const Tools& tools)
    {
        g_w = w;
        g_h = h;
        g_reading = DDrawRhi::Anc::read("Prova", folder() + L"\\prova.anc", {"oggetti", "zaino", "arti", "libro", "scelta"}, 0);
        for (const std::string& line : split(content(folder() + L"\\prova.txt"), '\n'))
        {
            char name[32] = {};
            Box b;
            if (sscanf_s(line.c_str(), "%31s %f %f %f %f", name, static_cast<unsigned>(sizeof(name)), &b.x, &b.y, &b.w, &b.h) == 5)
            {
                g_boxes[name] = b;
            }
        }
        for (int i = 0; i < 1000 && (g_reading->state == 0 || !Draw::ready()) && g_reading->state >= 0 && !Draw::failed(); ++i)
        {
            Sleep(10);
        }
        if (g_reading->state < 0 || Draw::failed() || !Draw::ready() || g_boxes.empty())
        {
            std::printf("errore: manca qualcosa: prova.anc %d, finestre.anc %s, prova.txt %zu\n", g_reading->state.load(), Draw::failed() ? "no" : "si", g_boxes.size());
            return false;
        }
        const Box sheet = g_boxes["foglio"];
        g_wide = sheet.w;
        g_high = sheet.h;
        const std::vector<std::string> list = split(scenes, ';');
        for (size_t i = 0; i < list.size(); ++i)
        {
            if (!sceneOf(list[i]))
            {
                return false;
            }
            // Pictures read when they are first needed; then the letters are all there.
            frame(device, tools);
            const double first = g_milliseconds;
            for (int n = 0; n < (g_codexShown ? 400 : 40); ++n)
            {
                frame(device, tools);
                if (n > 1 && g_things && painted(Pass::Under).whole && painted(Pass::Book).whole && painted(Pass::Over).whole && (!g_codexShown || Panels::Codex::complete()))
                {
                    break;
                }
                Sleep(15);
            }
            if (FILE* file = texts())
            {
                std::vector<Draw::Said> said;
                Draw::listen(&said);
                g_hero.touch();
                frame(device, tools);
                Draw::listen(nullptr);
                std::fprintf(file, "scena\t%s\n", list[i].c_str());
                for (const Draw::Said& s : said)
                {
                    std::fprintf(file, "%s\t%.1f\t%.1f\t%.1f\t%.1f\t%.2f\t%s\n", s.card ? "carta" : "testo", s.x, s.y, s.w, s.h, s.size, narrow(s.text).c_str());
                }
                // What lies in a ring of the smith's has a line in his list too.
                for (size_t bay = 0; bay < g_scene.bays.size(); ++bay)
                {
                    if (g_scene.bays[bay].what == Scene::Bay::For::Socket && g_scene.bays[bay].full() && Panels::Zones::all(Spot::Bay, static_cast<int>(bay)).size() < 2)
                    {
                        std::fprintf(file, "manca\t%zu\n", bay);
                    }
                }
                std::fflush(file);
                continue;
            }
            // ANCARIA_TEMPI: the times too, a second for each scene.
            const int measures = timed() ? 100 : 1;
            g_timed = false;
            // As it stands, and as if every frame something changed.
            std::vector<double> kept, anew;
            for (int n = 0; n < 2 * measures; ++n)
            {
                if (n >= measures)
                {
                    g_hero.touch();
                }
                frame(device, tools);
                (n < measures ? kept : anew).push_back(g_milliseconds);
            }
            std::sort(kept.begin(), kept.end());
            std::sort(anew.begin(), anew.end());
            float card = 0.0f;
            for (int n = 0; n < 200 && measures > 1; ++n)
            {
                if (g_timer && DDrawRhi::Context::device()->pollTimerQuery(g_timer))
                {
                    card = DDrawRhi::Context::device()->getTimerQueryTime(g_timer) * 1000.0f;
                    DDrawRhi::Context::device()->resetTimerQuery(g_timer);
                    break;
                }
                frame(device, tools);
            }
            // ANCARIA_POSTI: where the mouse finds what, in parts of the screen: the guide of the game takes them (tour_guide.h).
            if (GetEnvironmentVariableW(L"ANCARIA_POSTI", nullptr, 0))
            {
                std::vector<Zone> all;
                Panels::zones(all, true);
                for (const Zone& z : all)
                {
                    std::printf("posto\t%s\t%d\t%d\t%.4f\t%.4f\t%.4f\t%.4f\n", list[i].c_str(), static_cast<int>(z.spot), z.id, z.x / w, z.y / h, z.w / w, z.h / h);
                }
            }
            const std::string file = list.size() > 1 ? photo.substr(0, photo.rfind('.')) + "_" + std::to_string(i + 1) + ".bmp" : photo;
            if (!tools.save(file))
            {
                std::printf("errore: non scrivo %s\n", file.c_str());
                return false;
            }
            Painted below = painted(Pass::Under);
            const Painted above = painted(Pass::Over), pages = painted(Pass::Book);
            below.quads += pages.quads;
            below.draws += pages.draws;
            if (measures == 1)
            {
                std::printf("%s\n", list[i].c_str());
                continue;
            }
            std::printf("%s: %u + %u riquadri, %u + %u disegni, %d fogli di lettere; processore: fermo %.3f ms, se cambia %.3f, la prima volta %.1f; scheda %.3f ms\n", list[i].c_str(),
                below.quads, above.quads, below.draws, above.draws, Letters::sheets(), kept[kept.size() / 2], anew[anew.size() / 2], first, static_cast<double>(card));
        }
        std::fflush(stdout);
        return true;
    }

    Panels::Source* hero(const std::string& language, std::vector<Lying>& lying)
    {
        if (!g_hero.read(language))
        {
            return nullptr;
        }
        for (const Placed& p : g_hero.placed())
        {
            lying.push_back({p.id, p.where == Word::InPack ? 0 : p.where == Word::InChest ? 1 : 2, p.column, p.row, g_hero.labels[p.id]});
        }
        for (const auto& [place, id] : g_hero.onHim())
        {
            lying.push_back({id, 3, place, 0, g_hero.labels[id]});
        }
        return &g_hero;
    }

    const std::wstring& horseLabel(int which)
    {
        return g_hero.labels[0x80000000u + static_cast<uint32_t>(which)];
    }

    const std::vector<uint8_t>& artRecord(int art) { return g_hero.artRecords[art]; }
    const std::wstring& artLabel(int art, int level) { return g_hero.artLabels[{art, level}]; }
    std::vector<ArtLine> artNumbers(int art, int level, bool heard) { return g_hero.artNumbers(art, level, heard); }
    const std::array<float, 8>& adds(int kind) { return g_hero.adds[g_hero.adds.contains(kind) ? kind : 0]; }
}
