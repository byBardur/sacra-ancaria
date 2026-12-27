#include "game/beasts.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "sacred/text.h"

namespace
{
    using namespace Sacred;

    // The numbers of the texts: "Horse Class", after it its nine classes, and the one after those, which only Sacra Ancaria has.
    constexpr uint32_t kHorseClass = 9069;
    constexpr uint32_t kMount = 9079;

    decltype(Addr::cCreature_horseTip)::Ptr g_origTip = nullptr;
    decltype(Addr::cUI_Horse_show)::Ptr g_origShow = nullptr;
    decltype(Addr::horseClassText)::Ptr g_origClass = nullptr;
    decltype(Addr::textResources_get)::Ptr g_origText = nullptr;

    // The beast the box is being written for: its type, whose number is that of its name too. 0: a horse, or no box.
    uint32_t g_beast = 0;
    uint32_t g_shown = 0;

    uint32_t beast(const cCreature* creature)
    {
        // The coats of the stables are 550 to 558, 261 is the horse of the black rider.
        if (!creature || (creature->type >= 550 && creature->type <= 558) || creature->type == 261)
        {
            return 0;
        }
        const wchar_t* const* const mount = cTextResources::instance()->text(kMount);
        const wchar_t* const* const name = cTextResources::instance()->text(creature->type);
        return mount && mount[0] != mount[1] && name && name[0] != name[1] ? creature->type : 0;
    }

    uint32_t __fastcall hookTip(cCreature* creature, void* edx, void* out)
    {
        g_beast = beast(creature);
        const uint32_t result = g_origTip(creature, edx, out);
        g_beast = 0;
        return result;
    }

    uint32_t __fastcall hookShow(void* window, void* edx, uint32_t id)
    {
        cObjectManager* const objects = cObjectManager::instance();
        g_shown = id;
        g_beast = objects ? beast(objects->creature(id)) : 0;
        const uint32_t result = g_origShow(window, edx, id);
        g_beast = 0;
        return result;
    }

    uint32_t __fastcall hookClass(void* self, void* edx, uint32_t horseClass)
    {
        return g_beast ? g_beast : g_origClass(self, edx, horseClass);
    }

    const wchar_t* const* __fastcall hookText(cTextResources* self, void* edx, uint32_t id)
    {
        return g_origText(self, edx, g_beast && id == kHorseClass ? kMount : id);
    }
}

uint32_t Beasts::shown()
{
    return g_shown;
}

void Beasts::install()
{
    if (!Addr::cCreature_horseTip.address || !Addr::cUI_Horse_show.address || !Addr::horseClassText.address || !Addr::textResources_get.address)
    {
        LOG("Beasts: the box of the horses was not found in this build, it stays the game's");
        return;
    }
    Patch::hook(g_origTip, Addr::cCreature_horseTip, &hookTip, "cCreature_horseTip");
    Patch::hook(g_origShow, Addr::cUI_Horse_show, &hookShow, "cUI_Horse_show");
    Patch::hook(g_origClass, Addr::horseClassText, &hookClass, "horseClassText");
    Patch::hook(g_origText, Addr::textResources_get, &hookText, "textResources_get");
}
