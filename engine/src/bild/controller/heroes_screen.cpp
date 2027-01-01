// The heroes' page in the place of the game's window (heroes_screen.h).
#include "controller/heroes_screen.h"
#include "controller/inject.h"
#include "ddraw9/smaa.h"
#include "ddrawrhi/smaa.h"
#include "ddrawrhi/texture_stream.h"
#include "ddrawrhi/world.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/language.h"
#include "game/savegames.h"
#include "log.h"
#include "overlay/overlay.h"
#include "patch.h"
#include "render/device_proxy.h"
#include "sacred/mouse.h"
#include "sacred/sound.h"
#include "sacred/ui.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"
#include "ui/heroes_page.h"

#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace
{
    using namespace Sacred;
    using HeroesPage::Answer;

    constexpr DWORD kCloseGraceMs = 750;
    constexpr float kTall = 72.0f;                  // the game's heroes, in the units of cUI_NetGranny::scale
    // HeroesPage's heroes by the game's numbers for them.
    constexpr uint32_t kKinds[HeroesPage::kHeroes] = {1, 2, 3, 4, 5, 6, 8, 9};
    // The way each of them is turned to look out of the page, in degrees.
    constexpr float kFaces[HeroesPage::kHeroes] = {70.0f, 75.0f, 40.0f, 55.0f, 25.0f, 75.0f, 75.0f, 70.0f};

    decltype(cUI_Window2::Vtable::render) g_origRender = nullptr;
    decltype(cUI_Window2::Vtable::render2) g_origRender2 = nullptr;
    decltype(cUI_Window2::Vtable::show) g_origShow = nullptr;
    decltype(cUI_Window2::Vtable::receiveEvent) g_origReceiveEvent = nullptr;

    std::atomic<cUI_Character*> g_window{nullptr};  // the game's, while the page stands in for it and a moment longer
    std::atomic<bool> g_screen{false};              // the page is up
    std::atomic<bool> g_refused{false};             // it couldn't be shown: the game's window until it closes
    std::atomic<DWORD> g_hideUntil{0}, g_openTick{0};
    std::atomic<int> g_hero{0};                     // the one chosen last

    // The heroes saved, as the game has them on its slots and the page shows them.
    struct Shown
    {
        HeroesPage::SavedOnes ones;
        int place = -1, difficulties = 1;
    };
    std::mutex g_lock;
    Shown g_shown;                                  // under it
    std::atomic<bool> g_saved{false};               // the page is theirs
    std::atomic<bool> g_only{false};                // and no other: back from it is back to the menu
    std::atomic<bool> g_busy{false};                // an answer of it is on its way to the game
    int g_place = -1;                               // the game's thread: whom the player looks at

    // The window makes a new hero now, it doesn't choose one that was saved.
    bool creates(const cUI_Character* w) { return w->mode == cUI_Character::creation || w->mode == cUI_Character::classPicked; }
    bool chooses(const cUI_Character* w) { return w->mode == cUI_Character::localChoice; }
    // Underworld makes no new heroes: its window comes with those saved (0070E9F5), and no button of it leads to the new ones (0070FCAA).
    bool onlySaved(const cUI_Character* w) { return chooses(w) && Addr::g_campaign.address && *Addr::g_campaign == 1; }

    int kindOf(uint32_t hero)
    {
        const auto* const at = std::find(std::begin(kKinds), std::end(kKinds), hero == 7 ? 6u : hero);      // the vampiress has two
        return at == std::end(kKinds) ? -1 : static_cast<int>(at - std::begin(kKinds));
    }

    const cUI_NetGranny* on(const cUI_Character* w, int place)
    {
        const cUI_NetGranny* const one = place >= 0 && place < cUI_Character::slotCount ? w->slots[place] : nullptr;
        return one && one->hero && kindOf(one->hero) >= 0 ? one : nullptr;
    }

    // Underworld takes nobody below that (0070CA7B).
    bool mayGo(const cUI_NetGranny* one) { return !Addr::g_campaign.address || *Addr::g_campaign != 1 || one->level >= 25; }

    int slotOf(const cUI_Character* w, int hero)
    {
        for (int slot = 0; slot < cUI_Character::slotCount; ++slot)
        {
            if (w->slots[slot] && w->slots[slot]->hero == kKinds[hero] && !cUI_Character::slotLocked(slot))
            {
                return slot;
            }
        }
        return -1;
    }

    // Of the list of difficulties: 40 bytes an entry.
    int difficulties(const cUI_Character* w)
    {
        const auto* const list = reinterpret_cast<const uint8_t*>(w->choiceControl);
        return list ? static_cast<int>((*reinterpret_cast<const uint32_t*>(list + 0x7C) - *reinterpret_cast<const uint32_t*>(list + 0x78)) / 40) : 0;
    }

    // The game puts its eight heroes back on the slots only as it draws the window, which it doesn't while the page stands in for it.
    void fill(cUI_Character* w)
    {
        if (w->fillSlots && creates(w))
        {
            Addr::cUI_Character_fill(w);
            w->fillSlots = 0;
        }
    }

    // The game's own choice follows, as far as it lets him go: his name and his difficulties come with it.
    void look(cUI_Character* w, int place)
    {
        g_place = place;
        if (const cUI_NetGranny* const one = on(w, place); one && mayGo(one))
        {
            Addr::cUI_Character_select(w, place);
        }
    }

    // The heroes saved are on the slots: the one at `place`, or whoever comes next. False: there is none.
    bool lookFrom(cUI_Character* w, int place)
    {
        for (int i = 0; i < cUI_Character::slotCount; ++i)
        {
            if (const int k = (std::max(place, 0) + i) % cUI_Character::slotCount; on(w, k))
            {
                look(w, k);
                return true;
            }
        }
        g_place = -1;
        return false;
    }

    void tell(const cUI_Character* w)
    {
        Shown now;
        for (int i = 0; i < cUI_Character::slotCount; ++i)
        {
            if (const cUI_NetGranny* const one = on(w, i))
            {
                const auto& name = w->names[i];
                now.ones[static_cast<size_t>(i)] = {kindOf(one->hero), one->level, mayGo(one), std::wstring(name.begin(), std::find(name.begin(), name.end(), L'\0'))};
            }
        }
        now.place = g_place;
        now.difficulties = difficulties(w);
        const std::scoped_lock lock(g_lock);
        g_shown = std::move(now);
    }

    // Where a bone of his is in the eight's scene since his last pose, and its axes; "__Root": where the game has put him. False: his model isn't there yet.
    bool placeOf(const cUI_NetGranny* one, const char* bone, float (&place)[3], float (*axes)[3] = nullptr)
    {
        using IndexFn = int(__stdcall*)(void* scene, void* sequence, const char* name, uint32_t* index);
        using StateFn = int(__stdcall*)(void* scene, void* sequence, uint32_t index, uint32_t what, void* state);
        static const auto s_index = reinterpret_cast<IndexFn>(Patch::importTarget("granny.dll", "_GrannyGetBoneIndexFromName@16"));
        static const auto s_state = reinterpret_cast<StateFn>(Patch::importTarget("granny.dll", "_GrannyGetBoneState@20"));
        if (!s_index || !s_state || !one->sequence)
        {
            return false;
        }
        constexpr uint32_t kPlace = 1, kAxes = 2, kOwn = 0x100;                 // render/saddle.cpp
        float state[0x100 / sizeof(float)] = {};
        uint32_t index = 0;
        const bool root = std::strcmp(bone, "__Root") == 0;
        if (s_index(one->scene, one->sequence, bone, &index) != 0 ||
            s_state(one->scene, one->sequence, index, root ? kPlace | kOwn : axes ? kPlace | kAxes : kPlace, state) != 0)
        {
            return false;
        }
        std::copy_n(state + 8, 3, place);
        if (axes)
        {
            std::copy_n(state + 11, 9, axes[0]);
        }
        return true;
    }

    // He looks out of the page, and `round` degrees farther; seen from the next step of the animations on.
    void turn(const cUI_NetGranny* one, float round)
    {
        using TurnFn = int(__stdcall*)(void* scene, void* sequence, const float* axes);
        static const auto s_turn = reinterpret_cast<TurnFn>(Patch::importTarget("granny.dll", "_GrannySetSequenceOrientationM@12"));
        if (s_turn)
        {
            const float angle = (kFaces[kindOf(one->hero)] + round) * 0.01745329f, c = std::cos(angle), si = std::sin(angle);
            const float axes[3][3] = {{c, si, 0.0f}, {-si, c, 0.0f}, {0.0f, 0.0f, 1.0f}};
            s_turn(one->scene, one->sequence, &axes[0][0]);
        }
    }

    // One of eight in a row, far away: for now the only one, near. `at` of their scene comes to (x, y) of the page, one of its units is `lines` long there.
    // What the game keeps it finds again, all but the way he is turned.
    void shoot(cUI_NetGranny* one, IDirect3DDevice7* device, const float (&at)[3], float x, float y, float lines)
    {
        const cUI_NetGranny::Camera before = one->camera;
        const uint8_t inScene = one->inScene;
        const uint32_t flags = one->flags;
        constexpr float kFar = 260.0f;
        const float sharp = lines * kFar / 384.0f;
        float (*const view)[4] = one->camera.view;
        float (*const back)[4] = one->camera.back;
        for (int k = 0; k < 3; ++k)
        {
            view[3][k] = (k == 2 ? kFar : 0.0f) - at[0] * view[0][k] - at[1] * view[1][k] - at[2] * view[2][k];
        }
        for (int k = 0; k < 3; ++k)
        {
            for (int r = 0; r < 3; ++r)
            {
                back[r][k] = view[k][r];
            }
            back[3][k] = -view[3][0] * view[k][0] - view[3][1] * view[k][1] - view[3][2] * view[k][2];
        }
        float (*const lens)[4] = one->camera.lens;
        lens[0][0] = sharp * 768.0f / 1024.0f;
        lens[1][1] = sharp;
        lens[2][0] = x / 512.0f - 1.0f;
        lens[2][1] = 1.0f - y / 384.0f;
        one->inScene = 1;
        one->flags |= cUI_Control2::visibleFlag;                // the window's own drawing hides whom it doesn't show
        D3DMATRIX was[2];
        device->GetTransform(D3DTRANSFORMSTATE_PROJECTION, &was[0]);
        device->GetTransform(D3DTRANSFORMSTATE_VIEW, &was[1]);
        device->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
        DeviceProxy::s_daylight = true;
        static_cast<const cUI_NetGranny::Vtable*>(one->vtable)->render2(one, nullptr, device, 1, 0);
        DeviceProxy::s_daylight = false;
        device->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &was[0]);
        device->SetTransform(D3DTRANSFORMSTATE_VIEW, &was[1]);
        one->camera = before;
        one->inScene = inScene;
        one->flags = flags;
    }

    void goesOn(cUI_NetGranny* one, float seconds) { static_cast<const cUI_NetGranny::Vtable*>(one->vtable)->advance(one, nullptr, seconds); }

    // Everything of him is there: nothing he was drawn with since `before` still lacked its picture.
    bool whole(uint32_t before)
    {
        if (DeviceProxy* const proxy = DeviceProxy::instance())
        {
            proxy->syncBatch();
        }
        return DDrawRhi::TextureStream::missing() == before;
    }

    // The small faces of the page are their heads, all of them at once as soon as they are asked for. First each is drawn aside: the game fetches his model then, and
    // only posed he tells where his head is and which way it looks. He is turned until that is out of the page, a little towards what is written there, and taken once
    // nothing of him is missing. True: some are still to come.
    bool faces(const cUI_Character* w, IDirect3DDevice7* device)
    {
        struct Posed
        {
            const cUI_NetGranny* one = nullptr;
            int steps = 0;
            float round = 0.0f;
        };
        static Posed s_posed[HeroesPage::kHeroes];
        constexpr int kReads = 2, kTakes = 4, kPatience = 240;  // frames
        const bool saved = g_saved.load();
        int slots[HeroesPage::kHeroes];
        uint32_t wanted = 0;
        for (int k = 0; k < HeroesPage::kHeroes; ++k)
        {
            slots[k] = saved ? (on(w, k) ? k : -1) : slotOf(w, k);
            wanted |= slots[k] >= 0 ? 1u << k : 0u;
        }
        const int wide = Resolution::width(), high = Resolution::height();
        uint32_t left = HeroesPage::faceless(saved, wanted, high);
        for (int k = 0; k < HeroesPage::kHeroes; ++k)
        {
            Posed& p = s_posed[k];
            if (!(left >> k & 1))
            {
                p = {};
                continue;
            }
            cUI_NetGranny* const one = w->slots[slots[k]];
            p = p.one == one ? p : Posed{one};
            goesOn(one, p.steps ? 0.001f : 0.02f);              // what turns him is seen from the next step of the animations on
            float at[3] = {}, axes[3][3] = {};
            if (p.steps == kReads && placeOf(one, "Bip01 Head", at, axes))
            {
                const float (*const view)[4] = one->camera.view;
                const float looks = std::atan2(-axes[1][1], -axes[1][0]) * 57.29578f, viewer = std::atan2(-view[1][2], -view[0][2]) * 57.29578f;
                const auto right = [&](float angle) { return std::cos(angle * 0.01745329f) * view[0][0] + std::sin(angle * 0.01745329f) * view[1][0]; };
                constexpr float kAside = 24.0f;
                p.round = viewer + (right(viewer + kAside) > right(viewer - kAside) ? kAside : -kAside) - looks;
            }
            if (placeOf(one, "__Root", at))
            {
                turn(one, p.round);
            }
            if (++p.steps <= kTakes || !placeOf(one, "Bip01 Head", at))
            {
                shoot(one, device, at, 1.0e5f, 0.0f, 1.0f);
                if (p.steps < kPatience)
                {
                    continue;
                }
            }
            constexpr float kHead = 17.0f, kOverTheNeck = 3.0f;     // how much of him the picture takes, and where its middle is
            at[2] += kOverTheNeck;
            if (HeroesPage::behindFace(wide, high))
            {
                const uint32_t before = DDrawRhi::TextureStream::missing();
                shoot(one, device, at, HeroesPage::kFaceSide * 0.5f, HeroesPage::kFaceSide * 0.5f, HeroesPage::kFaceSide / kHead);
                if (whole(before) || p.steps >= kPatience)
                {
                    HeroesPage::takeFace(saved, k, wide, high);
                    left &= ~(1u << k);
                }
            }
        }
        return left != 0;
    }

    // The narrator tells of the class the page shows. The game has him do it while it draws its window, once the mouse has rested on a statue for half a second
    // (0070F982), and it doesn't draw it while the page stands in for it. `hero`: one of the page's, -1: nobody, he falls silent. On the game's thread.
    void narrates(int hero)
    {
        constexpr DWORD kRests = 500;
        constexpr uint32_t kWhat = 9, kClass = 0x44;
        static int s_hero = -1;
        static DWORD s_since = 0;
        static bool s_told = false;
        cMSS* const sound = Addr::cMSS_event && Addr::g_pSound ? *Addr::g_pSound : nullptr;
        if (hero != s_hero)
        {
            if (std::exchange(s_told, false) && sound)
            {
                Addr::cMSS_event(sound, kWhat, kClass, 0, 0, 0, 0, 0, 0, 0, 0);
            }
            s_hero = hero;
            s_since = GetTickCount();
        }
        if (hero >= 0 && !s_told && sound && GetTickCount() - s_since > kRests)
        {
            s_told = true;
            Addr::cMSS_event(sound, kWhat, kClass, kKinds[hero], 1, 0, 0, 0, 0, 0, 0);
            LOG("Heroes' page: the narrator tells of hero {}{}", hero, sound->narrator() == 0xFFFF ? ", but nothing is to be heard" : "");
        }
    }

    // He as the game has him, with what he wears and carries, into the picture it is drawing.
    void stands(cUI_Character* w, IDirect3DDevice7* device)
    {
        const bool saved = g_saved.load(), shows = g_screen.load() && device && (saved ? chooses(w) : creates(w));
        narrates(shows && !saved ? g_hero.load() : -1);
        if (!shows)
        {
            return;
        }
        if (saved)
        {
            tell(w);
        }
        static DWORD s_last = 0;
        const DWORD now = GetTickCount();
        const float seconds = static_cast<float>(std::min<DWORD>(now - s_last, 100)) / 1000.0f;
        s_last = now;
        if (faces(w, device))
        {
            HeroesPage::behind(Resolution::width(), Resolution::height(), false);
            return;
        }
        const int slot = saved ? g_place : slotOf(w, g_hero.load());
        cUI_NetGranny* const one = on(w, slot) ? w->slots[slot] : nullptr;
        float place[3] = {};
        static const cUI_NetGranny* s_whole = nullptr;          // the one all of whom is there: before that he is drawn far aside
        bool there = false;
        if (one)
        {
            goesOn(one, seconds);
            there = placeOf(one, "__Root", place);
            if (there)
            {
                turn(one, HeroesPage::round());
            }
            there = there && one == s_whole;
        }
        if (!HeroesPage::behind(Resolution::width(), Resolution::height(), there) || !one)
        {
            return;
        }
        if (!there)
        {
            const uint32_t before = DDrawRhi::TextureStream::missing();
            shoot(one, device, place, 1.0e5f, 0.0f, 1.0f);
            s_whole = whole(before) && placeOf(one, "__Root", place) ? one : nullptr;
            return;
        }
        // His edges, as in the world, and drawn finer than the picture: the strands of his hair are thinner than a pixel. What the page writes comes on top of it later
        // and stays sharp.
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (Config::ddraw.nvrhi && proxy)
        {
            proxy->syncBatch();
            DDrawRhi::World::begin(proxy->real(), Resolution::height() > 1500 ? 1.5f : 2.0f);
        }
        shoot(one, device, place, HeroesPage::kStandsX, HeroesPage::kStandsY, HeroesPage::kStandsHigh / kTall);
        if (proxy)
        {
            if (Config::ddraw.nvrhi)
            {
                proxy->syncBatch();
                DDrawRhi::World::end(proxy->real());
                DDrawRhi::Smaa::apply(proxy->real(), 2, true);
            }
            else
            {
                DDraw9::Smaa::apply(proxy->real(), DDraw9::Smaa::Preset::High);
            }
        }
    }

    uint32_t offered(const cUI_Character* w)
    {
        uint32_t heroes = 0;
        for (int k = 0; k < HeroesPage::kHeroes; ++k)
        {
            heroes |= slotOf(w, k) >= 0 ? 1u << k : 0u;
        }
        return heroes;
    }

    // Back to the page of the new ones; it fills the slots itself (fill).
    void leaveSaved(cUI_Character* w)
    {
        g_saved = false;
        g_place = -1;
        Addr::cUI_Character_setMode(w, cUI_Character::creation);
        fill(w);
    }

    // The files of the heroes saved are read again, or for the first time.
    void enterSaved(cUI_Character* w, int place)
    {
        Addr::cUI_Character_setMode(w, cUI_Character::localChoice);
        HeroesPage::forgetFaces();
        if (!lookFrom(w, place) && !g_only.load())
        {
            leaveSaved(w);
            return;
        }
        tell(w);
        g_saved = true;
    }

    // On the game's thread: what doesn't close the page.
    void carryOnThePage(void* given)
    {
        const std::unique_ptr<const Answer> mine(static_cast<const Answer*>(given));
        cUI_Character* const w = g_window.load();
        g_busy = false;
        if (!w || !g_screen.load())
        {
            return;
        }
        if (mine->what == Answer::Import)
        {
            enterSaved(w, 0);
        }
        else if (!chooses(w))
        {
            return;
        }
        else if (mine->what == Answer::Pick)
        {
            look(w, mine->place);
            tell(w);
            return;
        }
        else if (mine->what == Answer::Erase)
        {
            g_busy = true;
            Savegames::eraseHeroAside(mine->place, [place = mine->place](bool) {
                Inject::call([](void* at) {
                    g_busy = false;
                    if (cUI_Character* const window = g_window.load(); window && g_screen.load() && chooses(window))
                    {
                        enterSaved(window, static_cast<int>(reinterpret_cast<intptr_t>(at)));
                    }
                }, reinterpret_cast<void*>(static_cast<intptr_t>(place)));
            });
        }
        else
        {
            leaveSaved(w);
        }
        LOG("Heroes' page: {}", mine->what == Answer::Import ? (g_saved.load() ? "the heroes saved" : "no hero saved can be read") : mine->what == Answer::Erase ? "one saved goes" : "the new ones again");
    }

    // On the game's thread.
    void carryOut(void* given)
    {
        const std::unique_ptr<const Answer> mine(static_cast<const Answer*>(given));
        const Answer& order = *mine;
        narrates(-1);
        cUI_Character* const w = g_window.load();
        if (!w)
        {
            return;
        }
        const char* why = nullptr;
        if (order.what == Answer::Start)
        {
            const bool saved = chooses(w);
            const int slot = saved ? (on(w, order.place) && mayGo(w->slots[order.place]) ? order.place : -1) : slotOf(w, order.hero);
            if (slot < 0)
            {
                why = ": the game doesn't have him";
                g_window = nullptr;
            }
            else
            {
                Addr::cUI_Character_select(w, slot);
                if (w->name && !order.name.empty())
                {
                    // Its letters are in the edit control itself, room for 512; the game takes up to 63.
                    auto* const letters = reinterpret_cast<wchar_t*>(reinterpret_cast<uint8_t*>(w->name) + 0x84);
                    const size_t n = std::min<size_t>(order.name.size(), 63);
                    std::copy_n(order.name.data(), n, letters);
                    letters[n] = L'\0';
                }
                if (order.difficulty < difficulties(w))
                {
                    *reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(w->choiceControl) + 0x84) = static_cast<uint16_t>(order.difficulty);
                }
                reinterpret_cast<uint32_t(__fastcall*)(cUI_Window2*, void*)>(w->vtbl()->enter)(w, nullptr);
            }
        }
        else
        {
            reinterpret_cast<uint32_t(__fastcall*)(cUI_Window2*, void*)>(w->vtbl()->escape)(w, nullptr);
        }
        LOG("Heroes' page: {}{}{}", order.what == Answer::Start ? order.place >= 0 ? "start with the one saved at " + std::to_string(order.place) + ", hero " : "start with hero " : "back",
            order.what == Answer::Start ? std::to_string(order.hero) + ", difficulty " + std::to_string(order.difficulty) + (order.name.empty() ? "" : ", a name of his own") : std::string(),
            why ? why : "");
    }

    bool draw()
    {
        if (!g_window.load() || !g_screen.load())
        {
            LOG("Heroes' page: closed (the game's window went)");
            g_screen = false;
            return false;
        }
        const bool saved = g_saved.load();
        if (saved)
        {
            Shown now;
            {
                const std::scoped_lock lock(g_lock);
                now = g_shown;
            }
            HeroesPage::saved(now.ones, now.place, now.difficulties);
        }
        else
        {
            HeroesPage::offer(offered(g_window.load()));
        }
        const Answer answer = HeroesPage::draw();
        g_hero = HeroesPage::hero();
        if (answer.what == Answer::None)
        {
            return true;
        }
        if (saved ? answer.what != Answer::Start && !(g_only.load() && answer.what == Answer::Back) : answer.what == Answer::Import)
        {
            if (!g_busy.exchange(true))
            {
                Inject::call(&carryOnThePage, new Answer(answer));
            }
            return true;
        }
        g_hideUntil = GetTickCount() + kCloseGraceMs;
        g_screen = false;
        Inject::call(&carryOut, new Answer(answer));
        return false;
    }

    void open(cUI_Character* window)
    {
        const bool only = onlySaved(window);
        fill(window);
        HeroesPage::Given given;
        given.language = Language::ofTheWords();
        given.there = only ? 0xFF : offered(window);
        given.hero = g_hero.load();
        given.import = window->newCharacter && window->newCharacter->visible() && window->newCharacter->enabled();
        if (!given.there)
        {
            return;
        }
        HeroesPage::open(given);
        g_busy = false;
        g_place = -1;
        g_only = only;
        g_saved = only;
        if (only)
        {
            HeroesPage::forgetFaces();
            LOG("Heroes' page: open, {}", lookFrom(window, 0) ? "the heroes saved" : "no hero saved");
            tell(window);
        }
        else
        {
            LOG("Heroes' page: open, heroes {:02X}{}", given.there, given.import ? ", some to bring in" : "");
        }
        g_window = window;
        g_openTick = GetTickCount();
        g_screen = true;
        Overlay::setGamepadNavigation(false);
        Overlay::open(&draw, true);
    }

    bool networkGame() { return Addr::g_hasAddon.address && *Addr::g_hasAddon; }

    bool hidden(cUI_Window2* self)
    {
        auto* const w = static_cast<cUI_Character*>(self);
        if (w == g_window.load())
        {
            if (g_screen.load())
            {
                if (Overlay::isOpen() || GetTickCount() - g_openTick.load() < 500)
                {
                    fill(w);
                    return true;
                }
                narrates(-1);
                g_screen = false;   // the overlay couldn't show the page: the game's own window it is
                g_saved = false;
                g_refused = true;
                LOG("Heroes' page: not shown, the game's window instead");
            }
            else if (static_cast<int>(GetTickCount() - g_hideUntil.load()) < 0)
            {
                return true;
            }
            g_window = nullptr;     // it is still there: it takes over
        }
        if (g_refused.load() || !w->visible() || !(creates(w) || onlySaved(w)) || networkGame() || !Overlay::available() || Overlay::isOpen() || !HeroesPage::available())
        {
            return false;
        }
        open(w);
        return g_window.load() == w;
    }

    // Only the game's own screen and the network menu's have this vtable; the latter shows in a network game only.
    uint32_t __fastcall hookRender(cUI_Control2* self, void* edx, IDirect3DDevice7* device)
    {
        if (!hidden(static_cast<cUI_Window2*>(self)))
        {
            return g_origRender(self, edx, device);
        }
        stands(static_cast<cUI_Character*>(self), device);
        return 0;
    }

    uint32_t __fastcall hookRender2(cUI_Window2* self, void* edx, IDirect3DDevice7* device, uint32_t a, uint32_t b)
    {
        if (!hidden(self))
        {
            return g_origRender2(self, edx, device, a, b);
        }
        stands(static_cast<cUI_Character*>(self), device);
        return 0;
    }

    // Gone by itself, and not by an answer of the page's: the page goes with it.
    uint32_t __fastcall hookShow(cUI_Window2* self, void* edx, uint32_t show)
    {
        const uint32_t result = g_origShow(self, edx, show);
        if (!(show & 0xFF))
        {
            g_refused = false;
            if (self == g_window.load())
            {
                narrates(-1);
                g_screen = false;
                g_window = nullptr;
            }
        }
        return result;
    }

    // While the page covers it, the game's window gets no events: the click that opened it would hit a statue.
    uint32_t __fastcall hookReceiveEvent(cUI_Control2* self, void* edx, cEvent* event)
    {
        return self == g_window.load() && g_screen.load() && cEventMouse::of(event) ? 0 : g_origReceiveEvent(self, edx, event);
    }

    template <class F>
    bool patchSlot(F& slot, F hook)
    {
        return Patch::value(reinterpret_cast<uintptr_t>(&slot), hook);
    }
}

void HeroesScreen::install()
{
    if (!Config::ddraw.own() || !Addr::cUI_Character_vtable || !Addr::cUI_Character_select || !Addr::cUI_Character_setMode ||
        !Addr::cUI_Character_fill || !Addr::g_characterSlotLocked.address)
    {
        return;
    }
    auto* const table = reinterpret_cast<cUI_Window2::Vtable*>(Addr::cUI_Character_vtable);
    g_origRender = table->render;
    g_origRender2 = table->render2;
    g_origReceiveEvent = table->receiveEvent;
    g_origShow = table->show;
    const bool ok = patchSlot(table->render, &hookRender) && patchSlot(table->render2, &hookRender2) && patchSlot(table->show, &hookShow) &&
        patchSlot(table->receiveEvent, &hookReceiveEvent);
    LOG("Heroes' page: the game's window {}", ok ? "wrapped" : "could not be wrapped");
}
