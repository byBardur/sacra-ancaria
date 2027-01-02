#pragma once
#include <cstdint>
#include <string>
#include <string_view>

// What Ancaria's windows (panels.h) say of their own, in the eleven languages of the options page. Everything the game has a word for is asked of the
// game instead (Source::word, Game:: below).
namespace Panels
{
    enum class Word : uint8_t
    {
        // the shelf under the backpack
        Sort, Search, Weapons, Armor, Jewels, Potions, Runes,
        // the cards of things
        InPack, InChest, OnSale, Worn, NothingWorn, FreeSlots, InSlots, Base, SellsFor, WorthOf, YourGold, GoldLeft, GoldShort, BuyNow, NotEnough, PutOn, Wield, PutOnMount, NotYours, InPlaceOf, ToExchange,
        // the hero's sheet and the cards of skills
        Now, OneMorePoint, AtLevel, Level, LevelFrom, ForYou, FromTo, PointsToSpend, ClickOn, AllSpent, PickOne, Back, InBook, PhysicalRegen, MentalRegen, NextLevel, Arts, Resistances,
        // what a skill raises, as it stands within a sentence
        Attack, Defense, Damage, WeaponDamage, SpellDamage, SpellRecharge, ArtRecharge, OwnRecharge, Speed, Health, Healing, PhysicalArmor, OtherArmor, ShieldDefense,
        CastSpeed, TheseRecharge, TheseSpeed, TrapDamage, SunDamage, Buying, Stock, Saddle, HorseLevel, DisarmStrong, DisarmWeak, ForgeLevel, ForgeCost, ForgeNext,
        // the arts
        HaveRune, IfRead, IfSocketed, OneRune, TwoRunes, ThreeRunes, Recharge, Also, AttackDefense, AllResistances, RuneKnown, FreeSockets, NoRuneKnown, RuneUnknown, NoRuneUnknown,
        ImprovedBy, FitsCombo, KeyHere,
        // the book
        YourSkills, InBattle, NextPoint, CurveBends, YourRune, ReadIt, ReadLearns, SocketIt,
        // the smith, the combos and their master, the horses
        AtSmith, ComboFree, ComboTake, ComboReady, ComboLeft, StepSymbol, StepArts, StepStrengthens, StepButton, TwoGive,
        ThreeGive, FourGive, Adds, NoFreeSlot, SmithDrag, FillsSlot, SlotsTake, PutHere, YourMount, NoMount,
        // the quests at the left of the screen
        QuestHead, QuestStory, QuestSide, QuestEvent, QuestMore, QuestDone, QuestFailed, QuestUntil,
        GoldDrop,
        // the book of beasts
        KinAnimals, KinBeasts, KinInsects, KinOrcs, KinUndead, KinGhosts, KinPeople, KinSoldiers, KinElves, KinDemons, KinDragons, KinDrawings, BestiaryTitle, NewBeast,
        NewRank, KnownOf, SheetsFound, UnknownBeast, UnknownSays, HighestLevel, Slain, RankFrom, HarderOn, StillTo, StillToEnd, Mastered, OffMap, SheetName, SheetMissing,
        SheetMissingSays, SheetNear, SheetDug, SheetFind,
        // the marks on the world map
        LairAway, LairHere,
        // the mount
        SteedTitle, SteedNameIt, SteedKeep, SteedOf, SteedSteps, SteedLearned, SteedFaster, SteedDown, SteedGear,
        SteedNoGear, SteedBags, SteedNoBags, SteedAll, SteedHere, SteedAway, SteedStable, SteedTurn, SteedUnseen,
        SteedCommon, SteedGood, SteedRare, SteedLegend, SteedRoom, SteedInside, SteedOpen, SteedOff, SteedReach, InBags, BagsOf,
        // the chest in the towns, which has two sides
        ChestMine, ChestShared, ChestSays, ChestWaits,
        // a stable
        StableTitle, StableSays, StableCosts, StableBuy, StableEmpty, StableNone, StableFar, StableLeave, StableTake, StableSwap, SoldGear, SoldBags,
        // the player's own layout
        ArrangeTitle, ArrangeAlways, ArrangeWindows, ArrangeHelp, ArrangeHelpWindows, ArrangeHidden, ArrangeReset, ArrangeDone, ArrangeBar,
        ArrangePortraits, ArrangeMap, ArrangeDiscs, ArrangeLasting, ArrangeFight, ArrangeNotes, ArrangePack, ArrangeStall, ArrangeSheet,
        count
    };

    namespace Words
    {
        // 0 English, 1 Italian, ...: Source::language.
        void use(int language);
        int used();
        const wchar_t* of(Word word);
        // With %1, %2, %3 filled in.
        std::wstring span(int minutes);         // as "1 h 20 min"
        std::wstring with(Word word, std::wstring_view one, std::wstring_view two = {}, std::wstring_view three = {});
        // The first letter a capital, to begin a line with; or a small one, to go on within it.
        std::wstring capital(std::wstring_view text);
        std::wstring lower(std::wstring_view text);
        // A small one, but for German: its nouns keep theirs.
        std::wstring within(std::wstring_view text);
    }

    // The game's own words, by the numbers of their texts.
    namespace Game
    {
        // Below kNamed the numbers its code asks for; the others are the names of its texts (UI_COMBO_MAKE) as the table of them has them.
        constexpr uint32_t kNamed = 0x100000;
        constexpr uint32_t Price = 1055, Level = 1070, NextLevel = 1072, Current = 1109, Health = 1073, Attack = 1074, Defense = 1075, Damage = 1076, Resistance = 1077, Physical = 1078, Spell = 1088,
            Gold = 1082, Hit = 1117, Merchant = 1197, HorseHealth = 1929650257, HorseResistance = 1453532280,
            Weapon = 1087, Strength = 1090, Endurance = 1091, Dexterity = 1092, PhysicalRegeneration = 1093, MentalRegeneration = 1094, Charisma = 1095, Skills = 1096,
            Duration = 1097, NewSkill = 1099, AttackSpeed = 1100, MoveSpeed = 1101, Radius = 1104, Regeneration = 1107, Attributes = 1145, WeaponDamage = 1154,
            Backpack = 1155, CombatArts = 1156, Combo = 1157, BookArts = 9031, BookSpells = 9032, Weapons = 1057, Armor = 1058, Miscellaneous = 1059, RightToUse = 1012, RightToLearn = 1010, LowestLevel = 368552143, SkillName = 0x24B7, SkillText = 0x24E9,
            SkillShort = 0x251B, ComboMaster = 1198, Smith = 1199, SmithTitle = 558815527, SmithPut = 9948, SmithMake = 9944, ComboMake = 9939, ExchangeMake = 9975, CombineArts = 224427219, ExchangeRunes = 82979225, Exchange = 1419028712, To = 1110,
            ChargeRecharge = 1481169429, Riding = 9421, Buy = 9050, Sell = 9051, Leave = 9053, GoOn = 1053, Heal = 9066, StablePrice = 9067, HealingCosts = 9068;
        constexpr int kSkills = 33;         // SkillName + 1 to that
    }
}
