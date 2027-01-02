#include "build.h"
#include "controller/click_walk.h"
#include "controller/key_play.h"
#include "controller/ready.h"
#include "display/zoom.h"
#include "controller/controller.h"
#include "diag/d3d_stats.h"
#include "perf/fast_math.h"
#include "perf/granny_simd.h"
#include "perf/fast_inflate.h"
#include "perf/texture_loader.h"
#include "render/endings.h"
#include "render/flights.h"
#include "render/font_shadow.h"
#include "perf/read_cache.h"
#include "perf/file_cache.h"
#include "diag/file_io_stats.h"
#include "diag/silence.h"
#include "sacred_addr.h"
#include "thread_flags.h"
#include "display/focus.h"
#include "display/window_fit.h"
#include "render/frame_hooks.h"
#include "game/movie.h"
#include "controller/options_screen.h"
#include "controller/heroes_screen.h"
#include "controller/saves_screen.h"
#include "render/gpu_skin.h"
#include "render/hidden_star.h"
#include "render/mounts.h"
#include "render/idlers.h"
#include "render/saddle.h"
#include "render/granny_async.h"
#include "render/granny_lock.h"
#include "render/granny_parallel.h"
#include "render/ground_mesh.h"
#include "render/ground_quads.h"
#include "game/beasts.h"
#include "game/caravan.h"
#include "game/carryover.h"
#include "game/arena.h"
#include "game/arts.h"
#include "game/balance.h"
#include "game/garrison.h"
#include "game/invasions.h"
#include "game/returns.h"
#include "game/saddlebags.h"
#include "game/shared_chest.h"
#include "game/stables.h"
#include "game/steeds.h"
#include "game/doors.h"
#include "game/saving.h"
#include "game/fishing.h"
#include "game/treasures.h"
#include "game/bestiary.h"
#include "game/lost_quest.h"
#include "game/quest_things.h"
#include "game/quest_log.h"
#include "game/script.h"
#include "game/language.h"
#include "game/lasting_arts.h"
#include "diag/layout_check.h"
#include "perf/map_cache.h"
#include "perf/sector_list.h"
#include "display/resolution.h"
#include "game/screenshot.h"
#include "diag/skin_check.h"
#include "perf/sound_lock.h"
#include "sound/space.h"
#include "render/sprite_quads.h"
#include "render/static_placeholders.h"
#include "render/world_statics.h"
#include "render/world_labels.h"
#include "render/world_light.h"
#include "render/menu_pages.h"
#include "render/world_map.h"
#include "render/title_page.h"
#include "ui/ui_anchor.h"
#include "ui/ui_windows.h"
#include "ui/ui_canvas.h"
#include "ui/panels/panels.h"
#include "game/area_sectors.h"
#include "game/view_edge.h"
#include "game/pets.h"
#include "diag/world_passes.h"
#include "net/connection.h"
#include "net/lan_client.h"
#include "net/matchmaker.h"
#include "net/object_refs.h"
#include "net/tincat_shim.h"
#include "net/udp_transport.h"
#include "overlay/overlay.h"
#include "settings/config/debug.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <windows.h>
#include <cstdint>
#include <iterator>

namespace
{
#include "sacred_sigs.inc"

    // Builds the signatures were checked against (tools/sigs/gen_sigs.py); others work if their code is the same.
    struct KnownBuild
    {
        uint32_t timestamp;
        const char* name;
    };
    constexpr KnownBuild kKnownBuilds[] = {
        {0x451BBE74, "sacred.exe, German"},
        {0x452F85C7, "Sacred.exe, English (GOG; Steam: the same exe wrapped by SteamStub)"},
        {0x451BBDBF, "gameserver.exe, German"},
        {0x45462A42, "SacredReborn Gameserver.exe"},
        {0x452F8580, "GameServer.exe, English (GOG, Steam)"},
        {0x43146D12, "SacredClosedNet.exe, third-party build from Aug 2005 (Sacred Gear never runs in it)"},
    };

    // ReBorn's jump from the object culling code into the code it appended to the exe (what makes it handle the
    // screen size itself); the German and English builds do not have it.
    constexpr char kReBornMarker[] = "0F BF 54 24 68 E9 ?? ?? ?? ?? 90 90 90 90 90 90 03 D7 89 7C 24 60";
    bool g_reBorn = false;

    bool findReBorn()
    {
        uintptr_t found = 0;
        const Sig::Entry marker[] = {{"ReBorn marker (only in ReBorn)", kReBornMarker, 0, Sig::Take::Match, &found}};
        return Sig::resolve(marker) == 0;
    }
}

bool Sacred::reBorn() { return g_reBorn; }

void Sacred::logHostExe()
{
    const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto ts = nt->FileHeader.TimeDateStamp;
    const char* name = "unknown build";
    for (const KnownBuild& b : kKnownBuilds)
    {
        if (b.timestamp == ts)
        {
            name = b.name;
        }
    }
    if (g_reBorn)
    {
        name = "SacredReborn.exe, Sacred ReBorn (the German build, patched)";
    }
    LOG("Host exe: timestamp={:08x} sizeOfImage={:08x} ({})", ts, nt->OptionalHeader.SizeOfImage, name);
}

bool Sacred::resolveAddresses()
{
    g_reBorn = findReBorn();
    logHostExe();
    size_t missing = Sig::resolve(kAddressSigs);
    if (g_reBorn)
    {
        LOG("Sacred ReBorn: it patched the resolution code itself and loads the language files itself");
    }
    else
    {
        // Only the language, the names of the beasts, the volume that is heard while it is set, the snow a gust raises and the savegame made when the card is lost
        // (diag/rescue.cpp) use these; a build without them (SacredClosedNet.exe) just does not get it.
        const size_t optionalMissing = Sig::resolve(kOptionalAddressSigs);
        if (optionalMissing)
        {
            LOG("{} optional addresses not found: the language setting, the names of the beasts, the volume while it is set, the page of the savegames, the snow a gust raises or the savegame when the card is lost stay off", optionalMissing);
        }
    }
    if (missing)
    {
        LOG("{} of {} game addresses not found", missing, std::size(kAddressSigs));
    }
    Layout::check();
    return missing == 0;
}

void Sacred::installHooks()
{
    D3DStats::setTiming(Config::debug.d3dStats);
    ThreadFlags::install();     // before anything is hooked: the bytes are still the game's
    FileCache::install();
    GrannyLock::install();
    GrannyAsync::install();
    Saddle::install();          // after it: it takes the imports as they are now
    GroundMesh::install();     // its own transaction first: its renderTileRow hook runs inside Resolution's
    WorldStatics::installWater();   // likewise: Resolution's drawWaterTiles hook runs around it
    FastMath::install();
    Patch::begin();
    FrameHooks::install();
    Resolution::install();
    Focus::install();
    WindowFit::install();
    UiCanvas::install();
    UiWindows::install();
    UiAnchor::install();
    Overlay::install();
    Controller::install();
    ClickWalk::install();
    KeyPlay::install();
    Ready::install();
    Zoom::install();
    WorldLabels::install();
    OptionsScreen::install();
    SavesScreen::install();
    Saving::install();
    HeroesScreen::install();
    Movie::install();
    FastInflate::install();
    TextureLoader::install();
    FontShadow::install();
    Screenshot::install();
    MapCache::install();
    SectorList::install();
    StaticPlaceholders::install();   // after MapCache: hooks recordCache itself only without it
    SoundLock::install();
    Space::install();
    Silence::install();
    GroundQuads::install();
    SpriteQuads::install();
    WorldStatics::install();
    GrannySimd::install();
    GpuSkin::install();
    GrannyParallel::install();
    Idlers::install();
    SkinCheck::install();
    Language::install();
    Beasts::install();
    Caravan::install();
    Returns::install();
    Invasions::install();
    Garrison::install();
    Arena::install();
    Arts::install();
    Balance::install();
    Mounts::install();
    Flights::install();
    Endings::install();
    if (Patch::commit())
    {
        LOG("Game hooks installed");
    }
    LastingArts::install();
    AreaSectors::install();
    ViewEdge::install();
    HiddenStar::install();
    Pets::install();
    WorldLight::install();      // after the ground's, the static objects' and the water's
    GameScript::install();
    Doors::install();
    Treasures::install();
    Fishing::install();
    Steeds::install();
    Stables::install();
    Carryover::install();
    Saddlebags::install();
    SharedChest::install();
    Bestiary::install();
    LostQuest::install();
    QuestThings::install();
    QuestLog::install();
    TitlePage::install();
    MenuPages::install();
    WorldMap::install();
    Panels::install();
    if (Config::debug.d3dStats)
    {
        WorldPasses::install();
        FileIoStats::install();
    }
    ReadCache::install();       // after FileIoStats: in front of its hooks, which then time only what reaches Windows
    Connection::install(false);
    ObjectRefs::install();
    UdpTransport::install(false);
    Matchmaker::install(false);
    TincatShim::install(false);
    LanClient::install();
}
