// The pieces of Ancaria's windows in the pictures of ancaria\finestre.anc: x, y, width, height; one pixel for one of the 1440 lines the windows are drawn for.
// Written by agenti\finestre\strumenti\pacco.py.
enum class Piece : uint8_t
{
    SilverTopLeft,
    SilverTopRight,
    SilverBottomLeft,
    SilverBottomRight,
    SilverTop,
    SilverBottom,
    SilverLeft,
    SilverRight,
    SilverCrown,
    SteelTopLeft,
    SteelTopRight,
    SteelBottomLeft,
    SteelBottomRight,
    SteelTop,
    SteelBottom,
    SteelLeft,
    SteelRight,
    ChainLeft,
    ChainRight,
    CloseCorner,
    DamagePhysical,
    DamageFire,
    DamageMagic,
    DamagePoison,
    ResistPhysical,
    ResistFire,
    ResistMagic,
    ResistPoison,
    PlusLit,
    PlusDark,
    Booklet,
    DiscRing,
    SocketBronze,
    SocketSilver,
    SocketGold,
    ItemMark,
    TitleBar,
    BarLeft,
    BarRight,
    Bar,
    SortButton,
    FilterWeapons,
    FilterWeaponsLit,
    FilterArmor,
    FilterArmorLit,
    FilterJewels,
    FilterJewelsLit,
    FilterPotions,
    FilterPotionsLit,
    FilterRunes,
    FilterRunesLit,
    SlotHelmet,
    SlotArms,
    SlotShoulders,
    SlotWings,
    SlotArmor,
    SlotAmulet,
    SlotRing,
    SlotBelt,
    SlotBeltWide,
    SlotGloves,
    SlotLegs,
    SlotBoots,
    Merchant,
    BookFlourish,
    BookNext,
    BookSkill,
    BookNewSkill,
    BookTabHero,
    BookTabLeft,
    BookTabMiddle,
    BookTabRight,
    MarkHero,
    MarkHeroUp,
    MarkSkills,
    MarkSkillsUp,
    MarkArts,
    MarkArtsUp,
    MarkPack,
    MarkPackUp,
    TabLeft,
    TabMiddle,
    TabRight,
    Card,
    Pack,
    Shelf,
    Sheet1,
    Sheet2,
    Sheet3,
    Grid,
    GridFrame,
    Page2,
    Page3,
    Page4,
    SlotSmith,
    SlotMaster,
    SlotMasterDark,
    MasterArrow,
    MasterButton,
    MasterButtonDark,
    SmithFace,
    MasterFace,
    WandererFace,
    Combo1,
    Combo2,
    Combo3,
    Combo4,
    Combo1Dark,
    Combo2Dark,
    Combo3Dark,
    Combo4Dark,
    count
};
struct PieceAt
{
    uint8_t picture;    // 0: pezzi, 1: fondi, 2: libro, 3: mestieri
    float x, y, w, h;
};
constexpr float kPictureWide[] = {1024.0f, 2560.0f, 2304.0f, 1024.0f}, kPictureHigh[] = {1060.0f, 1824.0f, 976.0f, 636.0f};
constexpr PieceAt kPieces[] = {
    {0, 160, 824, 50, 50},     // SilverTopLeft
    {0, 228, 824, 50, 50},     // SilverTopRight
    {0, 296, 824, 50, 50},     // SilverBottomLeft
    {0, 364, 824, 50, 50},     // SilverBottomRight
    {0, 632, 1020, 44, 16},     // SilverTop
    {0, 692, 1020, 44, 16},     // SilverBottom
    {0, 440, 900, 16, 44},     // SilverLeft
    {0, 472, 900, 16, 44},     // SilverRight
    {0, 392, 1020, 44, 24},     // SilverCrown
    {0, 8, 900, 75, 45},     // SteelTopLeft
    {0, 100, 900, 75, 45},     // SteelTopRight
    {0, 192, 900, 75, 45},     // SteelBottomLeft
    {0, 284, 900, 75, 45},     // SteelBottomRight
    {0, 376, 900, 15, 45},     // SteelTop
    {0, 408, 900, 15, 45},     // SteelBottom
    {0, 752, 1020, 45, 15},     // SteelLeft
    {0, 816, 1020, 45, 15},     // SteelRight
    {0, 356, 964, 188, 34},     // ChainLeft
    {0, 560, 964, 188, 32},     // ChainRight
    {0, 548, 732, 64, 62},     // CloseCorner
    {0, 764, 964, 32, 30},     // DamagePhysical
    {0, 812, 964, 32, 30},     // DamageFire
    {0, 860, 964, 32, 30},     // DamageMagic
    {0, 56, 1020, 30, 30},     // DamagePoison
    {0, 908, 964, 32, 30},     // ResistPhysical
    {0, 956, 964, 32, 30},     // ResistFire
    {0, 8, 1020, 32, 30},     // ResistMagic
    {0, 104, 1020, 30, 30},     // ResistPoison
    {0, 152, 1020, 30, 30},     // PlusLit
    {0, 200, 1020, 30, 30},     // PlusDark
    {0, 588, 1020, 26, 21},     // Booklet
    {0, 144, 264, 120, 120},     // DiscRing
    {0, 880, 1020, 15, 15},     // SocketBronze
    {0, 912, 1020, 15, 15},     // SocketSilver
    {0, 944, 1020, 15, 15},     // SocketGold
    {0, 248, 1020, 30, 30},     // ItemMark
    {0, 504, 900, 381, 39},     // TitleBar
    {0, 144, 964, 193, 38},     // BarLeft
    {0, 8, 964, 120, 39},     // BarRight
    {0, 452, 1020, 120, 21},     // Bar
    {0, 468, 732, 64, 64},     // SortButton
    {0, 504, 596, 76, 76},     // FilterWeapons
    {0, 596, 596, 76, 76},     // FilterWeaponsLit
    {0, 688, 596, 76, 76},     // FilterArmor
    {0, 780, 596, 76, 76},     // FilterArmorLit
    {0, 872, 596, 76, 76},     // FilterJewels
    {0, 8, 732, 76, 76},     // FilterJewelsLit
    {0, 100, 732, 76, 76},     // FilterPotions
    {0, 192, 732, 76, 76},     // FilterPotionsLit
    {0, 284, 732, 76, 76},     // FilterRunes
    {0, 376, 732, 76, 76},     // FilterRunesLit
    {0, 280, 264, 120, 120},     // SlotHelmet
    {0, 416, 264, 120, 120},     // SlotArms
    {0, 552, 264, 120, 120},     // SlotShoulders
    {0, 748, 8, 180, 180},     // SlotWings
    {0, 8, 264, 120, 180},     // SlotArmor
    {0, 900, 732, 60, 60},     // SlotAmulet
    {0, 8, 824, 60, 60},     // SlotRing
    {0, 628, 732, 120, 60},     // SlotBelt
    {0, 688, 264, 120, 120},     // SlotBeltWide
    {0, 764, 732, 120, 60},     // SlotGloves
    {0, 824, 264, 120, 120},     // SlotLegs
    {0, 8, 460, 120, 120},     // SlotBoots
    {0, 8, 8, 180, 240},     // Merchant
    {0, 432, 824, 566, 48},     // BookFlourish
    {0, 84, 824, 60, 60},     // BookNext
    {0, 296, 1020, 30, 30},     // BookSkill
    {0, 344, 1020, 30, 30},     // BookNewSkill
    {0, 476, 8, 120, 191},     // BookTabHero
    {0, 204, 8, 120, 193},     // BookTabLeft
    {0, 340, 8, 120, 193},     // BookTabMiddle
    {0, 612, 8, 120, 191},     // BookTabRight
    {0, 144, 460, 120, 120},     // MarkHero
    {0, 280, 460, 120, 120},     // MarkHeroUp
    {0, 416, 460, 120, 120},     // MarkSkills
    {0, 552, 460, 120, 120},     // MarkSkillsUp
    {0, 688, 460, 120, 120},     // MarkArts
    {0, 824, 460, 120, 120},     // MarkArtsUp
    {0, 8, 596, 120, 120},     // MarkPack
    {0, 144, 596, 120, 120},     // MarkPackUp
    {0, 280, 596, 92, 81},     // TabLeft
    {0, 484, 596, 4, 81},     // TabMiddle
    {0, 388, 596, 79, 81},     // TabRight
    {1, 524, 8, 700, 700},     // Card
    {1, 1284, 744, 1240, 520},     // Pack
    {1, 1040, 1296, 840, 90},     // Shelf
    {1, 8, 8, 500, 720},     // Sheet1
    {1, 8, 1296, 500, 520},     // Sheet2
    {1, 524, 1296, 500, 240},     // Sheet3
    {1, 1240, 8, 1260, 536},     // Grid
    {1, 8, 744, 1260, 536},     // GridFrame
    {2, 8, 8, 720, 960},     // Page2
    {2, 744, 8, 720, 960},     // Page3
    {2, 1480, 8, 720, 960},     // Page4
    {3, 8, 8, 180, 300},     // SlotSmith
    {3, 792, 8, 167, 165},     // SlotMaster
    {3, 8, 324, 167, 165},     // SlotMasterDark
    {3, 544, 508, 24, 39},     // MasterArrow
    {3, 280, 508, 114, 112},     // MasterButton
    {3, 412, 508, 114, 112},     // MasterButtonDark
    {3, 204, 8, 180, 240},     // SmithFace
    {3, 400, 8, 180, 240},     // MasterFace
    {3, 596, 8, 180, 240},     // WandererFace
    {3, 192, 324, 120, 120},     // Combo1
    {3, 328, 324, 120, 120},     // Combo2
    {3, 464, 324, 120, 120},     // Combo3
    {3, 600, 324, 120, 120},     // Combo4
    {3, 736, 324, 120, 120},     // Combo1Dark
    {3, 872, 324, 120, 120},     // Combo2Dark
    {3, 8, 508, 120, 120},     // Combo3Dark
    {3, 144, 508, 120, 120},     // Combo4Dark
};
static_assert(std::size(kPieces) == static_cast<size_t>(Piece::count));

// The discs of the arts, a picture for every hero ("arti1" ..): cells of 128 with the disc of 120 in the middle, 8 in a row, an art's own colours and then its grey.
struct ArtSheet
{
    float high;
    std::initializer_list<int16_t> arts;
};
inline const ArtSheet kArtSheets[10] = {
    {0.0f, {}},
    {640.0f, {13, 15, 17, 18, 19, 20, 21, 22, 1017, 1018, 1019, 1020, 1054, 1069, 1070, 1071, 1072}},
    {384.0f, {1003, 1010, 1012, 1013, 1014, 1015, 1016, 1057, 1058, 1059, 1060}},
    {640.0f, {1, 2, 4, 5, 7, 11, 16, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35}},
    {512.0f, {1042, 1043, 1044, 1045, 1046, 1047, 1048, 1049, 1050, 1051, 1052, 1053, 1065, 1066, 1067, 1068}},
    {640.0f, {3, 36, 37, 38, 39, 40, 41, 42, 1004, 1005, 1006, 1007, 1008, 1061, 1062, 1063, 1064}},
    {768.0f, {1022, 1023, 1024, 1025, 1026, 1027, 1028, 1029, 1030, 1031, 1032, 1033, 1034, 1035, 1036, 1037, 1038, 1039, 1040, 1041, 1073, 1074, 1075, 1076}},
    {0.0f, {}},
    {512.0f, {55, 56, 57, 58, 59, 1078, 1079, 1080, 1082, 1083, 1084, 1085, 1086, 1087, 1089}},
    {640.0f, {60, 62, 63, 64, 65, 66, 67, 1091, 1092, 1094, 1097, 1098, 1099, 1100, 1101, 1102, 1103}},
};
