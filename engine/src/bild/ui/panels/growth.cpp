#include "ui/panels/growth.h"
#include "ui/panels/curves.h"
#include "ui/panels/facts.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace Panels::Growth
{
    namespace
    {
        constexpr Row kRows[] = {
#include "ui/panels/growth.inc"
        };

        using Record = std::array<uint8_t, kRecord>;
        // A spell's record: the four kinds of damage; its three other numbers, and the most that each of these gets.
        constexpr size_t kDamage = 0x42, kOthers = 0x76, kMost = 0x82;

        template <class T>
        double in(const Record& record, size_t at)
        {
            T value;
            std::memcpy(&value, record.data() + at, sizeof(T));
            return static_cast<double>(value);
        }

        double field(const Row& row, const Record& record, size_t at, int level)
        {
            if (isSpell(row.from))
            {
                return in<int16_t>(record, at) + in<int16_t>(record, at + 2) * level;
            }
            return at < 0x60 ? in<float>(record, at) + in<float>(record, at + 4) * level : in<int32_t>(record, at) + in<int32_t>(record, at + 4) * level;
        }

        double most(const Row& row, const Record& record)
        {
            const double own = row.most ? row.most : isSpell(row.from) && row.at >= kOthers ? in<uint16_t>(record, kMost + (row.at - kOthers) / 2) : 0.0;
            return own > 0.0 ? own : 1e9;
        }

        bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }

        // Where the number of a text is, with its sign. False: there is none, or more than one.
        bool find(std::wstring_view text, size_t& from, size_t& size)
        {
            const auto first = std::find_if(text.begin(), text.end(), digit), last = std::find_if_not(first, text.end(), digit);
            from = static_cast<size_t>(first - text.begin());
            size = static_cast<size_t>(last - first);
            if (from > 0 && (text[from - 1] == L'+' || text[from - 1] == L'-'))
            {
                --from;
                ++size;
            }
            return first != text.end() && size < 9 && std::none_of(last, text.end(), digit);
        }
    }

    std::span<const Row> of(int art)
    {
        const auto is = [&](const Row& row) { return row.art == art; };
        const Row* const first = std::find_if(std::begin(kRows), std::end(kRows), is);
        return {first, std::find_if_not(first, std::end(kRows), is)};
    }

    int whose(int record)
    {
        const auto other = std::find_if(std::begin(kRows), std::end(kRows), [&](const Row& row) { return row.from == record && row.art != record; });
        return other == std::end(kRows) ? record : other->art;
    }

    // Measured on five classes, levels 1 and 29, attributes up to 2000: every point of dexterity or strength is half a percent, beside the skills and not on top of them.
    void reckon(Adds& adds, const Hero& hero)
    {
        const double arms = Curves::more(2, hero.skill(2)), traps = Curves::more(26, hero.skill(26));
        adds.throws = static_cast<float>(1.0 + arms + traps + hero.attributes[2] * 0.005);
        adds.strikes = static_cast<float>(1.0 + arms + hero.attributes[0] * 0.005);
        adds.heals = static_cast<float>(1.0 + Curves::more(14, hero.skill(14)));
    }

    bool number(const Row& row, const Record& record, const Adds& adds, int level, int& n)
    {
        if (level < 1 || level > row.until)
        {
            return false;
        }
        constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
        const double a = row.at ? field(row, record, row.at, level) : 0.0, b = row.other ? field(row, record, row.other, level) : 0.0;
        double v = 0.0;
        switch (row.kind)
        {
        case Kind::Percent: v = a * 100.0 - 100.0 + 0.5; break;
        case Kind::Attack: v = (static_cast<double>(1.3f) + 0.125 * level - 1.0) * 100.0; break;
        case Kind::Over: v = a - 100.0; break;
        case Kind::Part: v = a * 100.0 + 0.5; break;
        case Kind::Cut: v = static_cast<double>(static_cast<float>(a)) * 100.0; break;
        case Kind::Half: v = static_cast<double>(static_cast<float>(a)) * 50.0; break;
        case Kind::Straight: v = std::min(a, most(row, record)); break;
        case Kind::Ratio: v = b > 0.0 ? std::min(a / b, most(row, record)) : kNone; break;
        case Kind::Falls: v = a > 0.0 ? 10000.0 / a : kNone; break;
        case Kind::Tenfold: v = a * 10.0; break;
        case Kind::Hundredth: v = a * static_cast<double>(0.01f); break;
        case Kind::Less: v = a * static_cast<double>(0.01f) * 100.0; break;
        case Kind::Shot: v = std::trunc(a * (1.0 + adds.arms[0]) * adds.throws) + std::trunc(b * (1.0 + adds.arms[1]) * adds.throws); break;
        case Kind::Stare: v = a * adds.strikes + 0.5; break;
        case Kind::Heal: v = a * adds.heals; break;
        case Kind::Spell:
        case Kind::Arms:
        case Kind::Trap:
            for (size_t i = 0; i < 4; ++i)
            {
                v += std::trunc(field(row, record, kDamage + i * 4, level) * (1.0 + (row.kind == Kind::Arms ? adds.arms : adds.magic)[i]));
            }
            v *= row.kind == Kind::Trap ? adds.throws : 1.0;       // of all four at once: the label's "56 = 18+37+0+0" is right
            break;
        }
        if (!(std::fabs(v) < 1e7))
        {
            return false;
        }
        n = static_cast<int>(v);        // the game cuts them off
        return true;
    }

    uint8_t types(const Row& row, const Record& record)
    {
        if (row.kind != Kind::Spell && row.kind != Kind::Arms && row.kind != Kind::Trap)
        {
            return row.types;
        }
        uint8_t all = 0;
        for (size_t i = 0; i < 4; ++i)
        {
            all |= static_cast<uint8_t>(field(row, record, kDamage + i * 4, 1) != 0.0 ? 1u << i : 0u);
        }
        return all;
    }

    bool numberIn(std::wstring_view text, int& n)
    {
        size_t from = 0, size = 0;
        if (!find(text, from, size))
        {
            return false;
        }
        n = 0;
        for (const wchar_t c : text.substr(from, size))
        {
            n = digit(c) ? n * 10 + (c - L'0') : n;
        }
        n = text[from] == L'-' ? -n : n;
        return true;
    }

    std::wstring with(std::wstring_view text, int n)
    {
        size_t from = 0, size = 0;
        if (!find(text, from, size))
        {
            return std::wstring(text);
        }
        return std::wstring(text.substr(0, from)) + (!digit(text[from]) && n >= 0 ? L"+" : L"") + std::to_wstring(n) + std::wstring(text.substr(from + size));
    }
}
