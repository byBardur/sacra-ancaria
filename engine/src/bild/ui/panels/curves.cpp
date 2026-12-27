#include "ui/panels/curves.h"
#include "log.h"

namespace Panels::Curves
{
    namespace
    {
        struct Curve
        {
            float first, bend, last;
        };
        constexpr int kFirst = 38, kSecond = 5, kCurves = kFirst + kSecond;
        Curve g_curves[kCurves];
        bool g_tried = false, g_ready = false;

        constexpr Effect kWeaponLore[] = {{Word::WeaponDamage, 0}};
        constexpr Effect kMagicLore[] = {{Word::SpellDamage, 1}};
        constexpr Effect kRanged[] = {{Word::Attack, 4}, {Word::Speed, 5}};
        // Swords, axes, long-handled and two-handed weapons, two weapons at once: the same two curves, over and over in the file.
        constexpr Effect kWeapon[] = {{Word::Attack, 6}, {Word::Speed, 7}};
        constexpr Effect kConcentration[] = {{Word::ArtRecharge, 24}};
        constexpr Effect kMeditation[] = {{Word::SpellRecharge, 25}};
        constexpr Effect kAgility[] = {{Word::Attack, 26}, {Word::Defense, 27}};
        constexpr Effect kConstitution[] = {{Word::Health, 29}, {Word::Healing, 28}};
        constexpr Effect kParrying[] = {{Word::Defense, 30}, {Word::ShieldDefense, 31}};
        constexpr Effect kArmor[] = {{Word::PhysicalArmor, 32}, {Word::OtherArmor, 33}, {Word::Speed, 36}};
        constexpr Effect kMagic[] = {{Word::OwnRecharge, 16}};

        double exact(int curve, int level)
        {
            const Curve& c = g_curves[curve];
            const double l = level - 1;
            return level <= 0 ? 0.0 : c.first + (static_cast<double>(c.last) - c.first) * 2.0 * l / (l + c.bend);
        }

        bool read()
        {
            const HANDLE file = CreateFileW(L"bin\\Balance.bin", GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                return false;
            }
            float words[1184 + 3 * kSecond];
            DWORD got = 0;
            const bool whole = ReadFile(file, words, sizeof(words), &got, nullptr) && got == sizeof(words);
            CloseHandle(file);
            if (!whole)
            {
                return false;
            }
            std::memcpy(g_curves, words + 17, sizeof(Curve) * kFirst);
            std::memcpy(g_curves + kFirst, words + 1184, sizeof(Curve) * kSecond);
            for (const Curve& c : g_curves)
            {
                if (!(c.first >= 0.0f && c.first <= 1000.0f && c.bend >= 1.0f && c.bend <= 10000.0f && c.last >= c.first && c.last <= 10000.0f))
                {
                    return false;
                }
            }
            return true;
        }
    }

    bool ready()
    {
        if (!g_tried)
        {
            g_tried = true;
            g_ready = read();
            if (!g_ready)
            {
                LOG("Windows: bin\\Balance.bin does not hold the curves of the skills: their cards go without numbers");
            }
        }
        return g_ready;
    }

    std::span<const Effect> of(int skill)
    {
        if (!ready())
        {
            return {};
        }
        switch (skill)
        {
        case 2: return kWeaponLore;
        case 3: case 4: case 5: case 6: return kWeapon;
        case 7: return kRanged;
        case 8: return kAgility;
        case 9: return kParrying;
        case 10: return kConstitution;
        case 11: return kArmor;
        case 12: return kMeditation;
        case 14: return kMagicLore;
        case 19: return kMagic;
        case 25: return kConcentration;
        default: return {};
        }
    }

    int at(const Effect& effect, int level)
    {
        return ready() ? static_cast<int>(std::floor(exact(effect.curve, level) + 1e-6)) : 0;
    }

    double more(int skill, int level)
    {
        const int curve = skill == 2 ? 0 : skill == 14 ? 1 : 3;
        return ready() ? exact(curve, level) / 100.0 : std::numeric_limits<double>::quiet_NaN();
    }

    std::wstring shown(const Effect& effect, int level)
    {
        return L"+" + std::to_wstring(at(effect, level)) + L"%";
    }
}
