#include "ui/panels/facts.h"
#include "ui/panels/curves.h"
#include "fmt.h"
#include "ui/panels/words.h"

namespace Panels
{
    Sort sortOf(Kind kind)
    {
        switch (kind)
        {
        case Kind::Weapon: case Kind::Shield: case Kind::Arrow: case Kind::Cannon: return Sort::Weapons;
        case Kind::Armor: case Kind::Helmet: case Kind::Boots: case Kind::Belt: case Kind::Shoulders: case Kind::Arms: case Kind::Legs: case Kind::Gloves:
        case Kind::Wings: case Kind::HorseArmor: return Sort::Armor;
        case Kind::Ring: case Kind::Amulet: case Kind::Upgrade: return Sort::Jewels;
        case Kind::Potion: case Kind::Scroll: return Sort::Potions;
        case Kind::Rune: return Sort::Runes;
        default: return Sort::All;
        }
    }

    bool worn(Kind kind)
    {
        const Sort sort = sortOf(kind);
        return sort == Sort::Armor || (sort == Sort::Weapons && kind != Kind::Arrow) || kind == Kind::Ring || kind == Kind::Amulet;
    }

    int Thing::socketCount() const
    {
        return static_cast<int>(std::count_if(sockets.begin(), sockets.end(), [](uint8_t s) { return s != 0; }));
    }

    int Thing::socketsFree() const
    {
        return std::max(socketCount() - socketsTaken, 0);
    }

    int Hero::skill(int which) const
    {
        const auto found = std::find_if(skills.begin(), skills.end(), [&](const Skill& s) { return s.id == which; });
        return found == skills.end() ? 0 : found->level;
    }

    float Hero::learned(int art, float recharge) const
    {
        double is = recharge;
        for (const Skill& s : skills)
        {
            if (const double sooner = Curves::sooner(s.id, s.level, art); sooner > 0.0)
            {
                is = std::max(is / (1.0 + sooner / 100.0), 1.0);
            }
        }
        return static_cast<float>(is);
    }

    namespace
    {
        // The first of each has the rune and the place on the page. The Daemon's are the game's own list (0x00891154); of the Vampiress' second ones its texts say
        // that they have no page of their own.
        constexpr int kTwos[][2] = {{1073, 1038}, {1074, 1039}, {1075, 1040}, {1022, 1023}, {1024, 1025}, {1026, 1027}, {1028, 1029},
            {1094, 1091}, {1097, 1092}, {1099, 1101}, {1098, 1102}, {1100, 1103}};
    }

    int pageArt(int art)
    {
        const auto found = std::find_if(std::begin(kTwos), std::end(kTwos), [&](const int (&two)[2]) { return two[1] == art; });
        return found == std::end(kTwos) ? art : (*found)[0];
    }

    int otherArt(int art)
    {
        const auto found = std::find_if(std::begin(kTwos), std::end(kTwos), [&](const int (&two)[2]) { return two[0] == art || two[1] == art; });
        return found == std::end(kTwos) ? 0 : (*found)[(*found)[0] == art ? 1 : 0];
    }

    const Hero::Known* Hero::art(int which) const
    {
        const auto of = [&](int id) -> const Known* {
            const auto found = std::find_if(known.begin(), known.end(), [&](const Known& k) { return k.id == id; });
            return found == known.end() ? nullptr : &*found;
        };
        const int other = otherArt(which);
        // On the page of the Vampiress her own ones come first by night.
        const bool night = kind == 7 && other && which == pageArt(which);
        const Known* const first = of(night ? other : which);
        return first || !other ? first : of(night ? which : other);
    }

    uint32_t Source::wielded()
    {
        for (const Place hand : {Place::Weapon, Place::Shield})
        {
            const uint32_t id = wornAt(hand);
            const Thing* const held = id ? thing(id) : nullptr;
            if (held && held->kind == Kind::Weapon)
            {
                return id;
            }
        }
        return 0;
    }

    const Thing* Source::rival(const Thing& t)
    {
        if (t.kind == Kind::HorseArmor)
        {
            const uint32_t on = barding();
            return on ? thing(on) : nullptr;
        }
        const Place place = placeOf(t);
        const bool weapon = t.kind == Kind::Weapon;
        const uint32_t there = place == Place::None ? 0 : wornAt(place);
        const Thing* const other = there ? thing(there) : nullptr;
        if (other && other->ofHisOwn())
        {
            return nullptr;
        }
        if (other && (other->kind == Kind::Weapon) == weapon)
        {
            return other;       // and no shield against a bow
        }
        const uint32_t held = weapon && place != Place::None ? wielded() : 0;
        return held ? thing(held) : nullptr;
    }

    bool Thing::ofHisOwn() const
    {
        // The game's list, by class and place: the Seraphim's hair and the Vampiress's, the Battle Mage's hood, the Dwarf's goggles, the Gladiator's belt.
        constexpr uint32_t kOwn[] = {4007, 4028, 3219, 3018, 4054};
        return std::find(std::begin(kOwn), std::end(kOwn), type) != std::end(kOwn);
    }

    std::vector<const Thing*> Source::rivals(const Thing& t)
    {
        std::vector<const Thing*> all;
        if (t.kind == Kind::Ring || t.kind == Kind::Amulet)
        {
            const Place first = t.kind == Kind::Ring ? Place::Ring1 : Place::Amulet1, last = t.kind == Kind::Ring ? Place::Ring4 : Place::Amulet2;
            for (int p = static_cast<int>(first); p <= static_cast<int>(last); ++p)
            {
                const uint32_t id = wornAt(static_cast<Place>(p));
                if (const Thing* const worn = id ? thing(id) : nullptr; worn && worn->kind == t.kind)
                {
                    all.push_back(worn);
                }
            }
        }
        return all;
    }

    int Source::artNow(int art)
    {
        const Hero* const h = art == pageArt(art) ? hero() : nullptr;
        const Hero::Known* const known = h ? h->art(art) : nullptr;
        return known ? known->id : art;
    }

    namespace
    {
        // `count` hexadecimal digits at `at` (spaces fill them up); false if something else is there.
        bool hex(std::wstring_view s, size_t at, int count, uint32_t& value)
        {
            value = 0;
            if (at + static_cast<size_t>(count) > s.size())
            {
                return false;
            }
            for (int i = 0; i < count; ++i)
            {
                const wchar_t c = s[at + static_cast<size_t>(i)];
                const int digit = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : c == L' ' ? -2 : -1;
                if (digit == -1)
                {
                    return false;
                }
                value = digit == -2 ? value : value << 4 | static_cast<uint32_t>(digit);
            }
            return true;
        }

        void trim(std::wstring& s)
        {
            const auto space = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\u00A0'; };
            while (!s.empty() && space(s.back()))
            {
                s.pop_back();
            }
            size_t from = 0;
            while (from < s.size() && space(s[from]))
            {
                ++from;
            }
            s.erase(0, from);
        }

        // `split`: into what it says and its value.
        void finish(std::vector<Line>& out, std::wstring& text, Color color, bool split)
        {
            trim(text);
            Line line;
            line.color = color;
            // "Danno: 23-27", "Livello successivo::", "\u30EC\u30D9\u30EB: \u6700\u5C0F\u5024: 1": the value is behind the last colon that anything follows.
            const auto colon = [&](size_t i) { return (text[i] == L':' && (i + 1 == text.size() || text[i + 1] == L' ' || text[i + 1] == L':')) || text[i] == L'\uFF1A'; };
            const auto close = [&](std::wstring& s) {
                trim(s);
                while (!s.empty() && (s.back() == L':' || s.back() == L'\uFF1A'))
                {
                    s.pop_back();
                    trim(s);
                }
            };
            close(text);
            size_t at = split ? text.size() : 0;
            while (at > 1 && !colon(at - 1))
            {
                --at;
            }
            // Half a sentence is no value.
            if (at > 1 && text.size() - at <= 48)
            {
                line.label = text.substr(0, at - 1);
                line.value = text.substr(at);
                close(line.label);
                trim(line.value);
                // "- 8.16%": a number with its sign, as all the others.
                if (const size_t digit = line.value.find_first_not_of(L' ', 1); line.value.size() > 2 && line.value[0] == L'-' && digit > 1 && digit < line.value.size() && line.value[digit] >= L'0' && line.value[digit] <= L'9')
                {
                    line.value.replace(0, digit, 1, L'\u2212');
                }
            }
            else
            {
                line.label = text;
            }
            // A word behind an image says it better.
            if (std::any_of(line.label.begin(), line.label.end(), [](wchar_t c) { return !isImage(c) && c != L' '; }))
            {
                std::erase_if(line.label, isImage);
                trim(line.label);
            }
            out.push_back(std::move(line));
            text.clear();
        }
    }

    namespace
    {
        // <n>, <color=AARRGGBB>, <colorl=...>, <colorw=...>: how the game's texts are written where nothing has turned them into its codes yet. 0: no such tag, else how long it is.
        size_t tag(std::wstring_view s, size_t at, Color& color)
        {
            color = 0;
            if (s.substr(at, 3) == L"<n>" || s.substr(at, 3) == L"<t>")
            {
                return 3;
            }
            if (s.substr(at, 6) != L"<color")
            {
                return 0;
            }
            const size_t end = s.find(L'>', at), is = s.find(L'=', at);
            uint32_t value = 0;
            if (end == std::wstring_view::npos || is == std::wstring_view::npos || end != is + 9 || !hex(s, is + 1, 8, value))
            {
                return 0;
            }
            color = 0xFF000000u | value;
            return end + 1 - at;
        }

        // `runs`: letter by letter as well.
        std::vector<Line> read(std::wstring_view s, bool split, std::vector<std::vector<Run>>* runs = nullptr)
        {
            const auto keep = [&](wchar_t c, Color color) {
                if (runs)
                {
                    std::vector<Run>& line = runs->empty() ? runs->emplace_back() : runs->back();
                    if (line.empty() || line.back().color != color || isImage(c) != isImage(line.back().text.back()))
                    {
                        line.push_back({{}, color});
                    }
                    line.back().text += c;
                }
            };
            std::vector<Line> out;
            std::wstring text;
            Color base = Ink::White, now = base, of = 0;        // of the line: its last letters'
            bool word = false;                                  // the color goes as far as this word
            const auto paint = [&](uint32_t value, wchar_t code) {
                now = 0xFF000000u | value;
                base = code == L'l' || code == L'w' ? base : now;
                word = code == L'w';
            };
            const auto next = [&] {
                finish(out, text, of ? of : now, split);
                if (runs)
                {
                    runs->emplace_back();
                }
                of = 0;
                now = base;
                word = false;
            };
            for (size_t i = 0; i < s.size(); ++i)
            {
                const wchar_t c = s[i];
                uint32_t value = 0;
                if (c == L'\0')
                {
                    break;
                }
                if (c == L'\\' && i + 1 < s.size())
                {
                    const wchar_t code = s[i + 1];
                    if (code == L'n')
                    {
                        next();
                        ++i;
                        continue;
                    }
                    if (code == L'g' && hex(s, i + 2, 8, value))
                    {
                        uint32_t image = 0;
                        if (hex(s, i + 10, 8, image))
                        {
                            // The number is in the lower half; whatever the upper one says, it is no image of the interface's.
                            image &= 0xFFFF;
                            if (image > 0 && image < static_cast<uint32_t>(kImages))
                            {
                                text += static_cast<wchar_t>(kImage + image);
                                keep(static_cast<wchar_t>(kImage + image), 0xFF000000u | value);
                            }
                            i += 17;
                            continue;
                        }
                    }
                    if ((code >= L'a' && code <= L'z') || (code >= L'A' && code <= L'Z'))
                    {
                        // A color, whatever letter it goes by: what isn't learned is written in one of its own.
                        if (code != L'r' && hex(s, i + 2, 8, value) && s.substr(i + 2, 8).find(L' ') == std::wstring_view::npos)
                        {
                            paint(value, code);
                            i += 9;
                            continue;
                        }
                        base = now = code == L'r' || code == L'w' ? Ink::White : now;
                        ++i;
                        continue;
                    }
                }
                if (c == L'\n')
                {
                    next();
                    continue;
                }
                if (Color color = 0; const size_t length = c == L'<' ? tag(s, i, color) : 0)
                {
                    if (color)
                    {
                        paint(color, s[i + 6] == L'=' ? L'c' : s[i + 6]);
                    }
                    else if (s[i + 1] == L'n')
                    {
                        next();
                    }
                    i += length - 1;
                    continue;
                }
                text += c;
                keep(c, now);
                if (c != L' ')
                {
                    of = now;
                }
                else if (word && text.size() > 1)
                {
                    now = base;
                    word = false;
                }
            }
            if (!text.empty())
            {
                finish(out, text, of ? of : now, split);
            }
            return out;
        }
    }

    std::wstring plain(std::wstring_view text)
    {
        std::wstring out;
        for (const Line& l : read(text, false))
        {
            out += (out.empty() ? L"" : L" ") + l.label;
        }
        return out;
    }

    std::wstring title(std::wstring_view label)
    {
        for (Line& l : read(label, false))
        {
            std::erase_if(l.label, isImage);
            trim(l.label);
            if (!l.label.empty())
            {
                return std::move(l.label);
            }
        }
        return {};
    }

    std::vector<Line> lines(std::wstring_view label) { return read(label, true); }

    std::vector<std::vector<Run>> runs(std::wstring_view label)
    {
        std::vector<std::vector<Run>> out;
        read(label, true, &out);
        while (!out.empty() && out.back().empty())
        {
            out.pop_back();
        }
        return out;
    }

    std::string readable(std::wstring_view label, size_t most)
    {
        std::string out;
        for (const wchar_t c : label.substr(0, most))
        {
            // UTF-8; what can't be seen by its number.
            const auto add = [&](int byte) { out += static_cast<char>(byte); };
            if (c == L'\n')
            {
                out += "\\n";
            }
            else if (c < 0x20)
            {
                out += Fmt::format("<{:x}>", static_cast<int>(c));
            }
            else if (c < 0x80)
            {
                add(c);
            }
            else if (c < 0x800)
            {
                add(0xC0 | c >> 6);
                add(0x80 | (c & 0x3F));
            }
            else
            {
                add(0xE0 | c >> 12);
                add(0x80 | (c >> 6 & 0x3F));
                add(0x80 | (c & 0x3F));
            }
        }
        return out;
    }

    namespace
    {
        // "Protezione: (sword) 13 (star) 7 [20]", what an armour is made of: a line for each of its kinds, with the image for a label.
        bool byKind(const Line& line, std::vector<Line>& out)
        {
            std::vector<Line> found;
            for (size_t at = 0; at < line.value.size();)
            {
                const wchar_t c = line.value[at];
                if (c == L' ')
                {
                    ++at;
                    continue;
                }
                if (c == L'[' && !found.empty())
                {
                    break;      // their sum
                }
                if (c < kResist || c >= kResist + 4)
                {
                    return false;
                }
                size_t to = ++at;
                while (to < line.value.size() && line.value[to] != L'[' && !isImage(line.value[to]))
                {
                    ++to;
                }
                Line l;
                l.label = std::wstring(1, c);
                l.value = line.value.substr(at, to - at);
                trim(l.value);
                found.push_back(std::move(l));
                at = to;
            }
            out.insert(out.end(), found.begin(), found.end());
            return !found.empty();
        }

        // What stands there in digits, -1: nothing. No thing costs more than the game can count.
        int digits(std::wstring_view s, size_t& at)
        {
            long long sum = -1;
            for (; at < s.size() && s[at] >= L'0' && s[at] <= L'9'; ++at)
            {
                sum = std::min(std::max(sum, 0LL) * 10 + (s[at] - L'0'), 2000000000LL);
            }
            return static_cast<int>(sum);
        }

        // The label of a line against a word of the game's; a translation may have written the colon into the word.
        bool sameWord(std::wstring_view label, std::wstring_view word)
        {
            const auto bare = [](std::wstring_view s) { return s.substr(0, s.find_last_not_of(L" :\u00A0\uFF1A") + 1); };
            return !bare(word).empty() && bare(label) == bare(word);
        }
    }

    bool readPrice(std::wstring_view value, int& price, int& worth)
    {
        size_t at = std::min(value.find_first_of(L"0123456789"), value.size());
        price = digits(value, at);
        worth = -1;
        if (const size_t open = value.find_first_not_of(L' ', at); price >= 0 && open != std::wstring_view::npos && value[open] == L'(')
        {
            at = open + 1;
            worth = digits(value, at);
        }
        return price >= 0;
    }

    void describe(Thing& thing, std::wstring_view label, const std::wstring& price)
    {
        std::vector<Line> all = lines(label);
        std::erase_if(all, [](const Line& l) { return l.label.empty() && l.value.empty(); });
        if (all.empty())
        {
            return;
        }
        thing.label = label.substr(0, label.find(L'\0'));
        // "Elmo del dolore (0/3)", with the mark of a thing that has bonuses in front.
        thing.name = title(label);
        thing.color = all[0].color;
        if (const size_t open = thing.name.rfind(L'('); open != std::wstring::npos && open > 0 && thing.name.back() == L')')
        {
            int taken = 0, of = 0;
            if (swscanf_s(thing.name.c_str() + open, L"(%d/%d)", &taken, &of) == 2 && of > 0 && of <= 8)
            {
                thing.socketsTaken = taken;
                if (!thing.socketCount())
                {
                    std::fill_n(thing.sockets.begin(), of, uint8_t(1));
                }
                thing.name.erase(open);
                trim(thing.name);
            }
        }
        all.erase(all.begin());
        // Of a potion the line below its name is a sentence.
        const auto sentence = [](const std::wstring& s) { return s.size() > 48 || s.ends_with(L'.') || s.ends_with(L'\u3002'); };
        if (!all.empty() && all[0].value.empty() && !sentence(all[0].label))
        {
            thing.sort = all[0].label;
            all.erase(all.begin());
        }
        thing.price = thing.worth = -1;
        thing.lines.clear();
        for (Line& l : all)
        {
            if (sameWord(l.label, price))
            {
                readPrice(l.value, thing.price, thing.worth);
            }
            if (!byKind(l, thing.lines))
            {
                thing.lines.push_back(std::move(l));
            }
        }
    }

    void describeWork(Thing& art, std::wstring_view label, const std::wstring& name, const std::wstring& to, const std::vector<std::wstring>& levels)
    {
        art.name = name.substr(0, name.find(L':'));
        trim(art.name);
        art.sort.clear();
        art.lines.clear();
        std::wstring between = to;
        trim(between);
        for (Line& l : lines(label))
        {
            if (l.value.empty())
            {
                float low = 0, high = 0;
                wchar_t unit = 0;
                const size_t space = l.label.find(L' ');
                if (space == std::wstring::npos || !number(l.label.substr(0, space), low, high, unit))
                {
                    continue;
                }
                l.value = l.label.substr(0, space);
                l.label.erase(0, space);
                trim(l.label);
                if (!between.empty() && l.label.starts_with(between))
                {
                    l.label.erase(0, between.size());
                    trim(l.label);
                }
            }
            if (l.label.empty())
            {
                continue;
            }
            if (std::find(levels.begin(), levels.end(), l.label) != levels.end())
            {
                art.sort += (art.sort.empty() ? L"" : L" \u00B7 ") + l.label + L" " + l.value;
                continue;
            }
            const auto same = std::find_if(art.lines.begin(), art.lines.end(), [&](const Line& other) { return other.label == l.label; });
            if (same != art.lines.end())
            {
                same->value += L", " + l.value;
                continue;
            }
            art.lines.push_back(std::move(l));
        }
    }

    void describeHorse(Thing& horse, std::wstring_view label, const std::wstring& price)
    {
        horse.name.clear();
        horse.sort.clear();
        horse.lines.clear();
        horse.price = horse.worth = -1;
        for (Line& l : lines(label))
        {
            if (l.label.empty() && l.value.empty())
            {
                continue;
            }
            if (horse.name.empty())
            {
                horse.name = l.value.empty() ? l.label : l.value;
                horse.color = l.color;
                continue;
            }
            if (sameWord(l.label, price))
            {
                readPrice(l.value, horse.price, horse.worth);
            }
            // Its four resistances stay in one line.
            horse.lines.push_back(std::move(l));
        }
    }

    bool number(std::wstring_view s, float& low, float& high, wchar_t& unit)
    {
        // Images are not part of it.
        std::wstring v;
        for (const wchar_t c : s)
        {
            if (!isImage(c))
            {
                v += c;
            }
        }
        trim(v);
        size_t at = 0;
        const auto read = [&](float& out, bool sign) {
            const size_t from = at;
            bool minus = false;
            if (sign && at < v.size() && (v[at] == L'+' || v[at] == L'-' || v[at] == L'\u2212'))
            {
                minus = v[at] != L'+';
                ++at;
            }
            float value = 0.0f, part = 0.0f;
            bool any = false;
            for (; at < v.size() && ((v[at] >= L'0' && v[at] <= L'9') || ((v[at] == L'.' || v[at] == L',') && any && part == 0.0f && at + 1 < v.size() && v[at + 1] >= L'0' && v[at + 1] <= L'9')); ++at)
            {
                if (v[at] == L'.' || v[at] == L',')
                {
                    part = 1.0f;
                    continue;
                }
                any = true;
                if (part > 0.0f)
                {
                    part *= 0.1f;
                    value += part * static_cast<float>(v[at] - L'0');
                }
                else
                {
                    value = value * 10.0f + static_cast<float>(v[at] - L'0');
                }
            }
            if (!any)
            {
                at = from;
                return false;
            }
            out = minus ? -value : value;
            return true;
        };
        unit = 0;
        if (!read(low, true))
        {
            return false;
        }
        high = low;
        if (at < v.size() && v[at] == L'-')
        {
            ++at;
            if (!read(high, false))
            {
                return false;
            }
        }
        // "10s", "6.3 s"
        const size_t space = at < v.size() && v[at] == L' ' ? 1 : 0;
        if (at + space < v.size() && (v[at + space] == L's' || (v[at] == L'%')))
        {
            unit = v[at + space];
            at += space + 1;
        }
        return at == v.size();
    }

    namespace
    {
        std::wstring signedNumber(float value, wchar_t unit)
        {
            const float rounded = std::round(value * 10.0f) / 10.0f;
            if (rounded == 0.0f)
            {
                return L"0";
            }
            std::wstring s = rounded > 0.0f ? L"+" : L"\u2212";
            const float size = std::abs(rounded);
            s += size == std::floor(size) ? std::to_wstring(static_cast<int>(size)) : Fmt::format(L"{:.1f}", size);
            return unit ? s + unit : s;
        }

        Row row(const std::wstring& label, const std::wstring* mine, const std::wstring* other)
        {
            Row r;
            r.label = label;
            r.mine = mine ? *mine : std::wstring();
            r.other = other ? *other : std::wstring();
            float a0 = 0, a1 = 0, b0 = 0, b1 = 0;
            wchar_t au = 0, bu = 0;
            const bool a = mine && number(*mine, a0, a1, au), b = other && number(*other, b0, b1, bu);
            if ((mine && !a) || (other && !b) || (a && b && au != bu))
            {
                return r;
            }
            const float low = a0 - b0, high = a1 - b1;
            const wchar_t unit = au ? au : bu;
            r.change = low == high ? (low == 0.0f ? std::wstring(L"=") : signedNumber(low, unit)) : signedNumber(low, unit) + L" / " + signedNumber(high, unit);
            r.better = low + high > 0.0f ? 1 : low + high < 0.0f ? -1 : 0;
            return r;
        }
    }

    const std::wstring* Thing::value(std::wstring_view of) const
    {
        const auto found = std::find_if(lines.begin(), lines.end(), [&](const Line& l) { return l.label == of && !l.value.empty(); });
        return found == lines.end() ? nullptr : &found->value;
    }

    std::vector<Line> together(const std::vector<Line>& lines)
    {
        constexpr size_t kKinds = 4;
        // What stands before the shield; empty: there is none, or nothing before it.
        const auto head = [](const Line& l) {
            const auto shield = std::find_if(l.label.begin(), l.label.end(), [](wchar_t c) { return c >= kResist && c < kResist + kKinds; });
            return shield == l.label.end() ? std::wstring() : std::wstring(l.label.begin(), shield);
        };
        std::vector<Line> out;
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const std::wstring first = head(lines[i]);
            bool all = !first.empty() && i + kKinds <= lines.size();
            for (size_t k = 0; all && k < kKinds; ++k)
            {
                const Line& l = lines[i + k];
                all = l.value == lines[i].value && head(l) == first && l.label[first.size()] == kResist + k;
            }
            out.push_back(lines[i]);
            if (all)
            {
                out.back().label = first;
                for (size_t k = 0; k < kKinds; ++k)
                {
                    out.back().label += static_cast<wchar_t>(kResist + k);
                }
                i += kKinds - 1;
            }
        }
        return out;
    }

    void Source::setRight(std::vector<Line>& lines)
    {
        Words::use(language());
        for (Line& l : lines)
        {
            for (uint32_t kind = 0; kind < 4; ++kind)
            {
                const std::wstring& of = word(Game::Physical + kind);
                if (of.empty() || !l.label.starts_with(of + L" "))
                {
                    continue;
                }
                const std::wstring_view what = std::wstring_view(l.label).substr(of.size() + 1);
                if (const bool spell = what == word(Game::Spell); spell || what == word(Game::Damage))
                {
                    l.label = Words::capital(Words::of(spell ? Word::SpellDamage : Word::Damage)) + L" " + static_cast<wchar_t>(kResist + kind) + L" " + Words::within(of);
                    break;
                }
            }
        }
    }

    std::vector<Row> compare(const Thing& thing, const Thing* other, const std::vector<std::wstring>& skip, std::wstring_view less)
    {
        std::vector<Row> rows;
        const auto left = [&](const Line& l) { return l.value.empty() || std::find(skip.begin(), skip.end(), l.label) != skip.end(); };
        // The same word may stand twice in a label (what the armour gives this hero, what it is made of): the first with the first.
        std::vector<bool> used(other ? other->lines.size() : 0);
        for (const Line& l : thing.lines)
        {
            if (left(l))
            {
                continue;
            }
            const std::wstring* its = nullptr;
            for (size_t i = 0; other && i < other->lines.size(); ++i)
            {
                if (!used[i] && other->lines[i].label == l.label && !other->lines[i].value.empty())
                {
                    used[i] = true;
                    its = &other->lines[i].value;
                    break;
                }
            }
            rows.push_back(row(l.label, &l.value, its));
            rows.back().color = l.color;
        }
        for (size_t i = 0; other && i < other->lines.size(); ++i)
        {
            if (!used[i] && !left(other->lines[i]))
            {
                rows.push_back(row(other->lines[i].label, nullptr, &other->lines[i].value));
                rows.back().color = other->lines[i].color;
            }
        }
        for (Row& r : rows)
        {
            r.better = !less.empty() && r.label == less ? -r.better : r.better;
        }
        return rows;
    }
}
