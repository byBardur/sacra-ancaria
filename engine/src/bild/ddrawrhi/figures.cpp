#include "ddrawrhi/figures.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "settings/config/render.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <string>

namespace DDrawRhi::Figures
{
    namespace
    {
        struct Word
        {
            std::string_view word;
            uint8_t hints;
        };
        // The game's names are German and English, shortened as it came. The first that fits counts.
        constexpr Word kWords[] = {
            // Not there to be touched.
            {"GHOST", kPlain}, {"GEIST", kPlain}, {"GLOW", kPlain}, {"FX", kPlain}, {"_ALPHA", kPlain}, {"OVL_", kPlain},
            // White with dark hems and patterns, bandages, stone, ice, gore: none of it metal.
            {"WUESTLING", kBare}, {"NOBLE_FEM", kBare}, {"BARONESS_CITY", kBare},
            {"MUMIE", 0}, {"MUMMY", 0},
            {"GARGOYLE_ICE", kScales}, {"ICEBERG", kScales}, {"ICICLE", kScales}, {"GIBS", kScales},
            {"GARGOYLE", 0}, {"GRANIT", 0}, {"RUPES", 0},
            // Clothes, with their buckles.
            {"LEATHER", kLeather | kMetal}, {"LEDER", kLeather | kMetal}, {"LHARNISCH", kLeather | kMetal}, {"KROTENHAUT", kLeather | kMetal},
            {"KHAUT", kLeather | kMetal}, {"SATTEL", kLeather | kMetal},
            {"ROPE", kMetal}, {"TUCH", kMetal}, {"HEMD", kMetal}, {"CLOTH", kMetal}, {"SKIRT", kMetal}, {"CLOAK", kMetal}, {"DRESS", kMetal},
            {"COWL", kMetal},
            {"KOSTUEM", kCoat},
            // Weapons, plates, the sets of armour (_SA).
            {"METAL", kArmour | kMetal}, {"EISEN", kArmour | kMetal}, {"PLATE", kArmour | kMetal}, {"FUERSTENGARDE", kArmour | kMetal},
            {"PANZER", kArmour | kMetal}, {"_SA", kArmour | kMetal}, {"SWORD", kArmour | kMetal}, {"SCHWERT", kArmour | kMetal},
            {"SABLE", kArmour | kMetal}, {"DAGGER", kArmour | kMetal}, {"DOLCH", kArmour | kMetal}, {"KNIFE", kArmour | kMetal},
            {"MESSER", kArmour | kMetal}, {"BLADE", kArmour | kMetal}, {"KLINGE", kArmour | kMetal}, {"AXE", kArmour | kMetal},
            {"AXT", kArmour | kMetal}, {"HAMMER", kArmour | kMetal}, {"LANZE", kArmour | kMetal}, {"SPEER", kArmour | kMetal},
            {"SPEAR", kArmour | kMetal}, {"SCYTHE", kArmour | kMetal}, {"SICHEL", kArmour | kMetal}, {"HELLEBARDE", kArmour | kMetal},
            {"PARTISANE", kArmour | kMetal}, {"PIKE", kArmour | kMetal}, {"DREIZACK", kArmour | kMetal}, {"MORGENSTERN", kArmour | kMetal},
            {"FLEGEL", kArmour | kMetal}, {"KEULE", kArmour | kMetal}, {"KOLBEN", kArmour | kMetal}, {"SCHLAGRING", kArmour | kMetal},
            {"MACHETE", kArmour | kMetal}, {"PISTOL", kArmour | kMetal}, {"MUSKETTE", kArmour | kMetal}, {"SAW_", kArmour | kMetal},
            {"WEAPON", kArmour | kMetal}, {"ANDERGAST", kArmour | kMetal}, {"FELSSPALT", kArmour | kMetal}, {"KUSLIK", kArmour | kMetal},
            {"KHUNCHOM", kArmour | kMetal}, {"RABENSCHN", kArmour | kMetal}, {"RONDRAK", kArmour | kMetal}, {"OGERF", kArmour | kMetal},
            {"OGERSCH", kArmour | kMetal}, {"ORKNASE", kArmour | kMetal}, {"SKRAJA", kArmour | kMetal}, {"SKLAVENT", kArmour | kMetal},
            {"WINDSLIC", kArmour | kMetal}, {"WINDWEAV", kArmour | kMetal}, {"ZWEILIL", kArmour | kMetal}, {"ZAHNSTOCH", kArmour | kMetal},
            {"AMAZONEN", kArmour | kMetal}, {"SHIELD", kArmour | kMetal}, {"SCHILD", kArmour | kMetal}, {"HELM", kArmour | kMetal},
            {"HORSE_ARMOR", kArmour | kMetal},
            {"BRIDLE", kLeather | kMetal},
            {"RUESTUNG", kMetal}, {"ARMOUR", kMetal}, {"ARMOR", kMetal}, {"GARDE", kMetal}, {"SHOULDER", kMetal}, {"MAGE_ARMS", kMetal},
            {"HEAD", kHead | kBare}, {"KOPF", kHead | kBare}, {"HAIR", kHead | kBare}, {"HAAR", kHead | kBare}, {"BART", kHead | kBare},
            {"BELT", kLeather | kMetal}, {"BOOTS", kLeather | kMetal}, {"GLOVE", kLeather | kMetal},
            {"SHOES", kLeather},
            // Animals.
            {"HORSE", kCoat}, {"UNICORN", kCoat}, {"BEAR", kCoat}, {"WOLF", kCoat}, {"BOAR", kCoat}, {"COW", kCoat}, {"BULL", kCoat},
            {"SHEEP", kCoat}, {"DEER", kCoat}, {"PIG", kCoat}, {"RABBIT", kCoat}, {"CHICKEN", kCoat}, {"CROW", kCoat}, {"VOGEL", kCoat},
            {"PAPAGEI", kCoat}, {"BAT", kCoat}, {"HARP", kCoat}, {"OCHSE", kCoat}, {"SERAWING", kCoat}, {"ZANNA", kCoat}, {"CORV", kCoat},
            {"DRAGON", kScales}, {"DRACHE", kScales}, {"LIZARD", kScales}, {"SNAKE", kScales},
            {"MEDUSA", kScales | kMetal}, {"SCARA", kScales | kMetal},
            {"SCORPION", kScales}, {"SPIDER", kScales}, {"KRABBE", kScales}, {"SCHRECK", kScales}, {"BASILISK", kScales}, {"HORNISSE", kScales},
            {"FLIEGE", kScales}, {"LARVE", kScales}, {"WURM", kScales}, {"FISCH", kScales}, {"WUERGER", kScales}, {"GEHIRNF", kScales},
            {"NEOPHYSTIS", kScales}, {"SPRINTER", kScales}, {"BRACE", kScales},
            // Monsters and bones; the demoness is people.
            {"EMONIA", kUnknown},
            {"DEMON", kHide}, {"DAEMON", kHide}, {"STACHELALB", kHide}, {"GLORB", kHide}, {"MINOTAUR", kHide}, {"SKEL", kHide}, {"SKULL", kHide},
            {"SCHAEDEL", kHide}, {"ZOMBIE", kHide}, {"ORC_", kHide}, {"GOBLIN", kHide}, {"TROLL", kHide}, {"GHUL", kHide}, {"GOLEM", kHide},
            {"OGRE", kHide}, {"RIESE", kHide}, {"TATZEL", kHide}, {"FETZER", kHide},
            // Things: wood has the color of skin.
            {"CHEST", kMetal}, {"BARREL", kMetal}, {"DOOR", kMetal}, {"CABINET", kMetal}, {"COFFIN", kMetal}, {"SHRINE", kMetal}, {"LEVER", kMetal},
            {"TOTEM", kMetal}, {"VASE", kMetal}, {"WEGWEISER", kMetal}, {"BOAT", kMetal}, {"CANNON", kMetal}, {"CANON", kMetal}, {"BOOK", kMetal},
            {"SCROLL", kMetal}, {"BOW", kMetal}, {"STAFF", kMetal}, {"STAB", kMetal}, {"TORCH", kMetal}, {"ARROW", kMetal}, {"INSTRUMENT", kMetal},
            {"RUCKSACK", kMetal}, {"STRAUCH", kMetal}, {"MUSHROOM", kMetal},
            // His beard is as grey as iron.
            {"DWARF", kBeard},
        };

        // How much of what is no skin there is hair; below 0: of what is grey; above 1: the rest of it, and of all there is: most coats are as brown as skin.
        float hairOf(uint8_t hints) { return hints == kBeard ? -1.0f : hints & kHead ? 1.0f : hints & kCoat ? 1.8f : 0.0f; }

        struct Constants
        {
            float texel[4];
            float wears[4];
        };

        struct State
        {
            int ready = 0;      // 0 not tried, 1 ready, -1 unavailable
            nvrhi::ShaderHandle vs, ps;
            nvrhi::BindingLayoutHandle layout;
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle samp;
            nvrhi::GraphicsPipelineHandle pipeline;
            int left = 0;       // to be made in this frame
        };
        State g;
        constexpr int kEachFrame = 12;

        bool init()
        {
            if (g.ready)
            {
                return g.ready > 0;
            }
            g.ready = -1;
            nvrhi::IDevice* dev = Context::device();
            g.vs = Rhi::createShader(nvrhi::ShaderType::Vertex, "vsFigure", kFigureVSDxil, kFigureVSSpirv);
            g.ps = Rhi::createShader(nvrhi::ShaderType::Pixel, "psFigure", kFigurePSDxil, kFigurePSSpirv);
            nvrhi::BindingLayoutDesc layout;
            layout.visibility = nvrhi::ShaderType::All;
            layout.bindings = {nvrhi::BindingLayoutItem::VolatileConstantBuffer(0), nvrhi::BindingLayoutItem::Texture_SRV(0), nvrhi::BindingLayoutItem::Sampler(0)};
            g.layout = dev->createBindingLayout(layout);
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Constants), "figures", 256));
            g.samp = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            if (!g.vs || !g.ps || !g.layout || !g.constants || !g.samp)
            {
                LOG("Figures: creating their shaders failed: the characters have the light of before");
                return false;
            }
            g.ready = 1;
            return true;
        }

        // Its strength, what bare skin loses of it (below 0: nothing, it is a hide or bones, but it is no metal either), how it shines where there is no
        // metal, how much metal there is (over 1: it needn't be painted with hard lights).
        void wearsOf(uint8_t hints, float (&out)[4])
        {
            out[0] = hints & kPlain ? 0.0f : hints & kCoat ? 0.35f : hints & kHead ? 0.35f : hints & kArmour ? 1.25f : hints & (kLeather | kScales) ? 1.1f : 1.0f;
            out[1] = (hints & kHide) == kHide ? -1.0f : hints & kBare ? 0.92f : 0.0f;
            out[2] = hints & kPlain ? 0.0f : (hints & kHide) == kHide ? 0.14f : hints & kLeather ? 0.28f : hints & kScales ? 0.30f : hints & kArmour ? 0.25f : hints & (kCoat | kHead) ? 0.10f : 0.06f;
            out[3] = hints & kArmour ? 2.0f : hints & kMetal ? 1.0f : 0.0f;
        }
    }

    uint8_t hintsOf(std::string_view name)
    {
        std::string upper(name);
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        // The names of some weapons and shields are a letter and a number.
        const size_t length = std::min(upper.find('.'), upper.size());
        if (length == 3 && (upper[0] == 'W' || upper[0] == 'S') && std::isdigit(static_cast<unsigned char>(upper[1])) && std::isdigit(static_cast<unsigned char>(upper[2])))
        {
            return kArmour | kMetal;
        }
        for (const Word& w : kWords)
        {
            if (upper.find(w.word) != std::string::npos)
            {
                return w.hints;
            }
        }
        return kUnknown;
    }

    bool on()
    {
        return Config::render.figures > 0;
    }

    void newFrame()
    {
        g.left = kEachFrame;
    }

    bool make(nvrhi::ITexture* picture, uint8_t hints, nvrhi::ITexture* into)
    {
        if (g.left <= 0 || !init())
        {
            return false;
        }
        nvrhi::IFramebuffer* fb = Context::framebuffer(into, nullptr);
        if (!fb)
        {
            return false;
        }
        if (!g.pipeline)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = g.vs;
            desc.PS = g.ps;
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.bindingLayouts = {g.layout};
            desc.renderState.rasterState.setCullNone();
            desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false).setStencilEnable(false);
            g.pipeline = Pipelines::get(desc, fb->getFramebufferInfo());
            if (!g.pipeline)
            {
                g.ready = -1;
                return false;
            }
        }
        --g.left;
        const nvrhi::TextureDesc& p = picture->getDesc();
        const nvrhi::TextureDesc& d = into->getDesc();
        nvrhi::BindingSetDesc set;
        set.bindings = {nvrhi::BindingSetItem::ConstantBuffer(0, g.constants), nvrhi::BindingSetItem::Texture_SRV(0, picture), nvrhi::BindingSetItem::Sampler(0, g.samp)};
        const nvrhi::BindingSetHandle bindings = Context::device()->createBindingSet(set, g.layout);
        if (!bindings)
        {
            return false;
        }
        Constants c = {};
        c.texel[0] = 1.0f / static_cast<float>(d.width);
        c.texel[1] = 1.0f / static_cast<float>(d.height);
        c.texel[2] = std::log2(static_cast<float>(p.width) / static_cast<float>(d.width));
        c.texel[3] = hairOf(hints);
        wearsOf(hints == kBeard ? kBare : hints, c.wears);
        c.wears[0] *= 0.01f * static_cast<float>(Config::render.figures);
        Context::Cmd* cmd = Context::commands();
        cmd->writeBuffer(g.constants, &c, sizeof(c));
        nvrhi::GraphicsState state;
        state.pipeline = g.pipeline;
        state.framebuffer = fb;
        state.bindings = {bindings};
        state.viewport.addViewportAndScissorRect(nvrhi::Viewport(static_cast<float>(d.width), static_cast<float>(d.height)));
        cmd->setGraphicsState(state);
        cmd->draw(nvrhi::DrawArguments().setVertexCount(3));
        Context::mipDown(into, RECT{0, 0, static_cast<LONG>(d.width), static_cast<LONG>(d.height)});
        return true;
    }
}
