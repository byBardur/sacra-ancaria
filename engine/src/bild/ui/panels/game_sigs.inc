// Generated out of src/gear/engine/gear_sigs.inc: the same signatures, checked there against both builds (the addresses behind them: English, German).
const Sig::Entry kGameSigs[] = {
    {"g_pTypeManager", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &Panels::Addr::g_pTypeManager}, // 00AAB5E4, 00AA9564
    {"g_pInventory", "64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 65", 9, Sig::Take::Abs32, &Panels::Addr::g_pInventory}, // 00AD4448, 00AD23C8
    {"cItemType_size", "8B 44 24 04 53 56 3D 60 7E 00 00 57 7D 36", 0, Sig::Take::Match, &Panels::Addr::cItemType_size}, // 00428D60, 00428C30
    {"cCreature_equipSlot", "56 57 8B 7C 24 0C 8B F1 81 FF 00 16 00 00", 0, Sig::Take::Match, &Panels::Addr::cCreature_equipSlot}, // 0054ACC0, 0054AB30
    {"engine_alloc", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 08 8B 44 24 18 53 48", 0, Sig::Take::Match, &Panels::Addr::engine_alloc}, // 008321A0, 00830F60
    {"engine_free", "8B 4C 24 04 85 C9 74 23 8B 44 24 08", 0, Sig::Take::Match, &Panels::Addr::engine_free}, // 0041D3B0, 0041D390
    {"modelRenderer_instance", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 3F 68 FC 00 00 00", 0, Sig::Take::Match, &Panels::Addr::modelRenderer_instance}, // 00401660, 00401660
    {"modelRenderer_drawItem", "81 EC 64 03 00 00 56 8B F1 57 8D 8C 24 2C 03 00 00", 0, Sig::Take::Match, &Panels::Addr::modelRenderer_drawItem}, // 0040E9C0, 0040EA00
    {"renderFlags_instance", "A1 ?? ?? ?? ?? 85 C0 75 28 6A 08 E8 ?? ?? ?? ?? 83 C4 04 85 C0", 0, Sig::Take::Match, &Panels::Addr::renderFlags_instance}, // 00643110, 00643240
    {"renderFlags_set", "8B 44 24 04 8B 54 24 08 56 8B 71 04", 0, Sig::Take::Match, &Panels::Addr::renderFlags_set}, // 00643430, 00643560
    {"modelLoader_instance", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 44 68 38 A3 01 00", 0, Sig::Take::Match, &Panels::Addr::modelLoader_instance}, // 004115D0, 00411610
    {"modelLoader_load", "A0 ?? ?? ?? ?? 83 EC 20 84 C0 53 56 8B F1 B3 01", 0, Sig::Take::Match, &Panels::Addr::modelLoader_load}, // 00412590, 004125D0
    {"cTypeManager_modelName", "8B 44 24 04 85 C0 74 11 3D 60 7E 00 00", 0, Sig::Take::Match, &Panels::Addr::cTypeManager_modelName}, // 00426250, 00426120
    {"cTypeManager_modelDescription", "8B 44 24 04 85 C0 7E 11 3D 60 7E 00 00 7D 0A C1 E0 07 8B 44 08 08", 0, Sig::Take::Match, &Panels::Addr::cTypeManager_modelDescription}, // 004262B0, 00426180
    {"modelRenderer_free", "51 8B 44 24 08 56 85 C0 8B F1 74 7A", 0, Sig::Take::Match, &Panels::Addr::modelRenderer_free}, // 00403E10, 00403E10
    {"abilityTable1First", "B8 ?? ?? ?? ?? 66 39 10 74 0E 83 C0 78 41 3D ?? ?? ?? ?? 72 F0", 1, Sig::Take::Abs32, &Panels::Addr::abilityTable1First}, // 0094FE28, 0094DE28
    {"abilityTable1End", "3D ?? ?? ?? ?? 72 F0 33 C0 C3 8D 04 49 8D 04 80", 1, Sig::Take::Abs32, &Panels::Addr::abilityTable1End}, // 00952A38, 00950A38
    {"abilityTable2First", "B8 ?? ?? ?? ?? 66 39 10 74 10 05 94 00 00 00 41", 1, Sig::Take::Abs32, &Panels::Addr::abilityTable2First}, // 00952ACC, 00950ACC
    {"abilityTable2End", "3D ?? ?? ?? ?? 72 EE 33 C0 C3 8D 04 C9 8D 0C 81", 1, Sig::Take::Abs32, &Panels::Addr::abilityTable2End}, // 00955344, 00953344
    {"masterPriceTable", "8B 04 95 ?? ?? ?? ?? C3 90 90 90 90 90 90 90 56", 3, Sig::Take::Abs32, &Panels::Addr::masterPriceTable}, // 00AD4B2C, 00AD2AAC
    {"guiImages", "8D 04 85 ?? ?? ?? ?? 8D 14 95 ?? ?? ?? ?? 89 B1 80 00 00 00", 3, Sig::Take::Abs32, &Panels::Addr::guiImages}, // 009ECEB0
    {"particleSystems", "A1 ?? ?? ?? ?? 85 C0 75 44 68 24 0C 00 00", 1, Sig::Take::Abs32, &Panels::Addr::particleSystems}, // 017EEBCC; ours
    {"cStats_artKey", "8B 91 06 01 00 00 53 56 8B B1 02 01 00 00 2B D6 B8 E9 A2 8B 2E F7 EA 8B 5C 24 10 57", 0, Sig::Take::Match, &Panels::Addr::cStats_artKey}, // 00580D00; ours
};
