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

        // What the game reckons itself, out of its own description of the skills (the function that gives them their effects, 0x566070, and those it
        // calls): what a merchant asks and has, the attack in the saddle and the horse one may ride, disarming, the sun, the Dwarf's own forge.
        enum : uint8_t { kOwn = 64, kBuying = kOwn, kStock, kSaddle, kHorse, kDisarmStrong, kDisarmWeak, kSun, kForgeLevel, kForgeCost, kForgeNext };

        constexpr Effect kWeaponLore[] = {{Word::WeaponDamage, 0}};
        constexpr Effect kMagicLore[] = {{Word::SpellDamage, 1}};
        constexpr Effect kRanged[] = {{Word::Attack, 4}, {Word::Speed, 5}};
        // Swords, axes, long-handled weapons and the Dark Elf's blades have the same two curves, over and over in the file. Two weapons at once and
        // bare hands have a better one for the attack.
        constexpr Effect kWeapon[] = {{Word::Attack, 6}, {Word::Speed, 7}};
        constexpr Effect kTwoWeapons[] = {{Word::Attack, 12}, {Word::Speed, 13}};
        constexpr Effect kBareHands[] = {{Word::Attack, 2}, {Word::Speed, 3}};
        constexpr Effect kConcentration[] = {{Word::ArtRecharge, 24}};
        constexpr Effect kMeditation[] = {{Word::SpellRecharge, 25}};
        constexpr Effect kAgility[] = {{Word::Attack, 26}, {Word::Defense, 27}};
        constexpr Effect kConstitution[] = {{Word::Health, 29}, {Word::Healing, 28}};
        constexpr Effect kParrying[] = {{Word::Defense, 30}, {Word::ShieldDefense, 31}};
        constexpr Effect kArmor[] = {{Word::PhysicalArmor, 32}, {Word::OtherArmor, 33}, {Word::Speed, 36}};
        // The magic of one kind: its spells are ready sooner, and cast as much faster as a shot with Ranged Combat (15) for all of them. The Daemon's
        // is only ready sooner, whatever the game's text says.
        constexpr Effect kHeaven[] = {{Word::OwnRecharge, 16}, {Word::CastSpeed, 15}};
        constexpr Effect kFire[] = {{Word::OwnRecharge, 17}, {Word::CastSpeed, 15}};
        constexpr Effect kEarth[] = {{Word::OwnRecharge, 18}, {Word::CastSpeed, 15}};
        constexpr Effect kWater[] = {{Word::OwnRecharge, 19}, {Word::CastSpeed, 15}};
        constexpr Effect kAir[] = {{Word::OwnRecharge, 20}, {Word::CastSpeed, 15}};
        constexpr Effect kMoon[] = {{Word::OwnRecharge, 21}, {Word::CastSpeed, 15}};
        constexpr Effect kHell[] = {{Word::OwnRecharge, 38}};
        constexpr Effect kVampirism[] = {{Word::TheseRecharge, 24}, {Word::SunDamage, kSun}};
        constexpr Effect kBloodlust[] = {{Word::TheseRecharge, 23}, {Word::TheseSpeed, 15}};
        constexpr Effect kBallistics[] = {{Word::TrapDamage, 22}, {Word::TheseRecharge, 22}, {Word::TheseSpeed, 15}};
        constexpr Effect kTrapLore[] = {{Word::TheseRecharge, 24}};
        constexpr Effect kWeaponTechnology[] = {{Word::TheseRecharge, 39}, {Word::TheseSpeed, 15}};
        constexpr Effect kDwarvenLore[] = {{Word::TheseRecharge, 24}};
        constexpr Effect kTrading[] = {{Word::Buying, kBuying}, {Word::Stock, kStock}};
        constexpr Effect kRiding[] = {{Word::Saddle, kSaddle}, {Word::HorseLevel, kHorse}};
        constexpr Effect kDisarming[] = {{Word::DisarmStrong, kDisarmStrong}, {Word::DisarmWeak, kDisarmWeak}};
        constexpr Effect kForging[] = {{Word::ForgeLevel, kForgeLevel}, {Word::ForgeCost, kForgeCost}, {Word::ForgeNext, kForgeNext}};

        // Which arts and spells a skill makes ready sooner: the lists the same function of the game carries with it. A trap of the Dark Elf goes by two of them, and so
        // does a machine of the Dwarf.
        constexpr uint16_t kHeavenly[] = {13, 15, 17, 18, 19, 20, 21, 22, 1019}, kFires[] = {5, 11, 23, 24}, kWaters[] = {4, 27, 34, 35}, kEarths[] = {2, 16, 25, 26},
            kAirs[] = {1, 28, 29, 33}, kMoons[] = {3, 7, 36, 37, 38, 39, 40, 41, 42}, kHells[] = {60, 61, 62, 63, 64, 65, 66, 67},
            kTraps[] = {1047, 1048, 1049, 1050, 1051, 1052, 1053}, kMachines[] = {55, 56, 57, 58, 59, 1085, 1086, 1087},
            kBites[] = {43, 1022, 1030, 1031, 1032, 1033, 1034, 1035, 1036, 1037},
            kByNight[] = {43, 1023, 1025, 1027, 1029, 1030, 1031, 1032, 1033, 1034, 1035, 1036, 1037, 1038, 1039, 1040, 1041},
            kInArms[] = {1000, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 1011, 1012, 1013, 1014, 1015, 1016, 1017, 1018, 1020, 1022, 1024, 1026, 1028,
                1042, 1043, 1044, 1045, 1046, 1054, 1057, 1058, 1059, 1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071, 1072, 1073, 1074, 1075, 1076,
                1078, 1079, 1080, 1082, 1083, 1084, 1089, 1091, 1092, 1094, 1097, 1098, 1099, 1100, 1101, 1102, 1103};
        struct Touches
        {
            int skill;
            std::span<const uint16_t> arts;
        };
        constexpr Touches kTouches[] = {{1, kHeavenly}, {15, kFires}, {16, kWaters}, {17, kEarths}, {18, kAirs}, {19, kMoons}, {20, kByNight}, {25, kInArms}, {26, kTraps},
            {27, kTraps}, {28, kBites}, {29, kMachines}, {31, kMachines}, {32, kHells}};

        double exact(int curve, int level)
        {
            const Curve& c = g_curves[curve];
            const double l = level - 1;
            return level <= 0 ? 0.0 : c.first + (static_cast<double>(c.last) - c.first) * 2.0 * l / (l + c.bend);
        }

        std::wstring signedPercent(double value)
        {
            const int whole = static_cast<int>(std::lround(value));
            return (whole < 0 ? L"\u2212" : L"+") + std::to_wstring(std::abs(whole)) + L"%";
        }

        // A chance: small, so with what comes after the point.
        std::wstring chance(double percent)
        {
            const int tenths = static_cast<int>(std::lround(percent * 10.0));
            return std::to_wstring(tenths / 10) + (Words::used() == 0 || Words::used() == 10 ? L"." : L",") + std::to_wstring(tenths % 10) + L"%";
        }

        std::wstring own(uint8_t what, int level, int hero)
        {
            const double l = level, h = std::max(hero, 1);
            // A merchant asks this much more than a thing is worth: 46% of one who knows nothing of trade.
            const auto more = [](double ratio) { return 1.0 - std::pow(1.0 + ratio, std::log(0.9) / std::log(1.5)); };
            switch (what)
            {
            case kBuying: return signedPercent(-100.0 * (1.0 - (1.0 + more(1.0 / l)) / (1.0 + more(10.0))));
            case kStock: return std::to_wstring(static_cast<int>(std::min(100.0, 105.0 * l / (h + 1.0)))) + L"%";
            case kSaddle: return std::to_wstring(static_cast<int>(67.0 + 33.0 * 2.0 * (l - 1.0) / (l - 1.0 + 30.0) + 0.5)) + L"%";
            case kHorse: return std::to_wstring(std::min(hero + level, static_cast<int>(1.25 * h + 0.5)));
            case kDisarmStrong: return chance(110.0 * l / (h + 1.0) / 100.0);
            case kDisarmWeak: return chance(110.0 * l / (h / 3.0 + 1.0) / 100.0);
            case kSun: return signedPercent(-100.0 * (1.0 - h * h / ((h + l) * (h + l))));
            case kForgeLevel: return std::to_wstring(static_cast<int>(h + 0.25 * l));
            case kForgeCost: return signedPercent(100.0 * (100.0 / (l + 79.0) - 1.0));
            case kForgeNext: return level < 180 ? std::to_wstring(40 * static_cast<int>(std::min(5.0, 1.5 + 0.025 * l)) - 20) : std::wstring(L"\u2212");
            default: return {};
            }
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
        case 1: return kHeaven;
        case 2: return kWeaponLore;
        case 3: case 4: case 5: case 13: return kWeapon;
        case 6: return kTwoWeapons;
        case 7: return kRanged;
        case 8: return kAgility;
        case 9: return kParrying;
        case 10: return kConstitution;
        case 11: return kArmor;
        case 12: return kMeditation;
        case 14: return kMagicLore;
        case 15: return kFire;
        case 16: return kWater;
        case 17: return kEarth;
        case 18: return kAir;
        case 19: return kMoon;
        case 20: return kVampirism;
        case 21: return kTrading;
        case 22: return kRiding;
        case 23: return kDisarming;
        case 24: return kBareHands;
        case 25: return kConcentration;
        case 26: return kBallistics;
        case 27: return kTrapLore;
        case 28: return kBloodlust;
        case 29: return kWeaponTechnology;
        case 31: return kDwarvenLore;
        case 32: return kHell;
        case 33: return kForging;
        default: return {};
        }
    }

    bool bends(int skill) { return skill != 22 && skill != 23 && skill != 33; }

    int at(const Effect& effect, int level)
    {
        return ready() ? static_cast<int>(std::floor(exact(effect.curve, level) + 1e-6)) : 0;
    }

    double more(int skill, int level)
    {
        const int curve = skill == 2 ? 0 : skill == 14 ? 1 : 22;
        return ready() ? exact(curve, level) / 100.0 : std::numeric_limits<double>::quiet_NaN();
    }

    double sooner(int skill, int level, int art)
    {
        const auto touches = std::find_if(std::begin(kTouches), std::end(kTouches), [&](const Touches& t) { return t.skill == skill; });
        if (touches == std::end(kTouches) || std::find(touches->arts.begin(), touches->arts.end(), art) == touches->arts.end())
        {
            return 0.0;
        }
        for (const Effect& e : of(skill))
        {
            if (e.what == Word::ArtRecharge || e.what == Word::OwnRecharge || e.what == Word::TheseRecharge)
            {
                return exact(e.curve, level);
            }
        }
        return 0.0;
    }

    std::wstring shown(const Effect& effect, int level, int hero)
    {
        return effect.curve >= kOwn ? own(effect.curve, level, hero) : L"+" + std::to_wstring(at(effect, level)) + L"%";
    }
}
