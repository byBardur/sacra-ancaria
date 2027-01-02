// What the characters hold in their hands (arms.h).
#include "pch.h"
#include "render/arms.h"
#include "engine/sacred_addr.h"
#include "game/things.h"
#include "log.h"
#include "mem.h"
#include "render/granny_async.h"
#include "render/trails.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
    using namespace Sacred;
    using Mem::field;

    // Items.pak's record of a type: what kind of thing it is, and its model's name.
    constexpr size_t kType = 0x80, kCategory = 0x2E, kModel = 0x37, kModelLetters = 40;
    constexpr uint8_t kWeapon = 5;
    // A thing: whether somebody has it on, how rare it is, and a word each for the least and for the most of the four kinds of damage: blows, fire, magic, poison.
    constexpr size_t kFlags = 0x14, kRare = 0x11C, kLeast = 0x134, kMost = 0x13C;
    constexpr uint32_t kWorn = 0x400, kOneOfAKind = 0x000F0000;
    // granny.dll's skeletons and bones, as in footprints.cpp; the skeleton one hangs on.
    constexpr size_t kBones = 0x10, kBoneList = 0x18, kHangsOn = 0x74, kBone = 0x12C, kAxes = 0xCC, kPlace = 0xFC;

    Global<uint8_t*> g_types{};
    const Sig::Entry kSigs[] = {
        {"the types, for the arms", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &g_types},      // 00AAB5E4
    };

    enum : uint8_t { kIsWeapon = 1, kStrikes = 2 };
    std::unordered_map<uint32_t, uint8_t> g_kinds;      // by type

    // A weapon's mesh, in its own space: where the hand holds it, its point (the farthest from there) and how far it goes on the other side.
    struct Shape
    {
        const float* positions = nullptr;
        uint32_t vertices = 0;
        float grip[3] = {}, point[3] = {}, end[3] = {};
        uint8_t binding = 0;
        int agreed = 0, tried = 0;
        bool known = false, both = false;       // both: a staff or a flail, held in its middle
    };
    std::unordered_map<const void*, Shape> g_shapes;

    struct
    {
        bool found = false;
        uint32_t id = 0;            // of the weapon that is drawn
        bool strikes = false, posed = false;
        uint32_t color = 0;
        const Shape* shape = nullptr;
        float hilt[3] = {}, point[3] = {}, end[3] = {};     // from where its bearer stands
        float root[3] = {}, axes[3][3] = {};
        int logged = 0;
    } g;

    uint8_t kindOf(uint32_t type)
    {
        const auto known = g_kinds.find(type);
        if (known != g_kinds.end())
        {
            return known->second;
        }
        uint8_t kind = 0;
        const uint8_t* const record = *g_types ? *g_types + type * kType : nullptr;
        if (record && record[kCategory] == kWeapon)
        {
            std::string name(reinterpret_cast<const char*>(record + kModel), strnlen(reinterpret_cast<const char*>(record + kModel), kModelLetters));
            std::ranges::transform(name, name.begin(), [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
            // Those that shoot, those that are thrown, what is no weapon at all, and the gladiator's claws, which are a pair of gloves.
            static constexpr const char* kOthers[] = {"BOW", "MUSKET", "PISTOL", "BFG", "SCHLEUDER", "THROW", "WURFMESSER", "TORCH", "BOOK", "CUP", "DOLL", "GLOVES"};
            kind = kIsWeapon | (std::ranges::any_of(kOthers, [&](const char* word) { return name.find(word) != std::string::npos; }) ? 0 : kStrikes);
        }
        g_kinds.emplace(type, kind);
        return kind;
    }

    int shineOf(const uint8_t* o)
    {
        uint32_t does[4], all = 0;
        for (size_t i = 0; i < 4; ++i)
        {
            does[i] = field<uint16_t>(o, kLeast + 2 * i) + field<uint16_t>(o, kMost + 2 * i);
            all += does[i];
        }
        const size_t most = std::max_element(does + 1, does + 4) - does;
        if (all && 4 * does[most] >= all)
        {
            return static_cast<int>(most);      // Fire, Magic, Poison
        }
        return (field<uint32_t>(o, kRare) & kOneOfAKind) == kOneOfAKind ? Arms::Gold : Arms::Plain;
    }

    // Where the hand holds a weapon is a bone of it: the right hand's, or the other's (the great axes have that one alone).
    bool gripOf(const uint8_t* skeleton, float (&at)[3])
    {
        __try
        {
            const uint32_t count = field<uint32_t>(skeleton, kBones);
            const auto* const bones = field<const uint8_t*>(skeleton, kBoneList);
            if (!bones || count > 512)
            {
                return false;
            }
            const uint8_t* other = nullptr;
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint8_t* const bone = bones + i * kBone;
                const auto* const called = field<const uint8_t*>(bone, 0);
                const char* const name = called ? field<const char*>(called, 8) : nullptr;
                if (name && _stricmp(name, "Bone_weapon_01") == 0)
                {
                    std::memcpy(at, bone + kPlace, sizeof(at));
                    return true;
                }
                other = name && _stricmp(name, "Bone_weapon_02") == 0 ? bone : other;
            }
            if (other)
            {
                std::memcpy(at, other + kPlace, sizeof(at));
            }
            return other != nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // Where whoever holds it stands, and how he is turned.
    bool bearerOf(const uint8_t* skeleton, float (&at)[3], float (&axes)[3][3])
    {
        __try
        {
            const auto* const bearer = field<const uint8_t*>(skeleton, kHangsOn);
            const auto* const bones = bearer && field<uint32_t>(bearer, kBones) - 1 < 512 ? field<const uint8_t*>(bearer, kBoneList) : nullptr;
            if (!bones)
            {
                return false;
            }
            std::memcpy(at, bones + kPlace, sizeof(at));
            for (size_t i = 0; i < 3; ++i)
            {
                std::memcpy(axes[i], bones + kAxes + 16 * i, sizeof(axes[i]));
            }
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void through(const float* m, const float (&p)[3], float (&out)[3])
    {
        for (size_t r = 0; r < 3; ++r)
        {
            out[r] = m[3 * r] * p[0] + m[3 * r + 1] * p[1] + m[3 * r + 2] * p[2] + m[9 + r];
        }
    }

    // ... and back.
    bool back(const float* m, const float (&p)[3], float (&out)[3])
    {
        const float x = p[0] - m[9], y = p[1] - m[10], z = p[2] - m[11];
        const float a = m[4] * m[8] - m[5] * m[7], b = m[5] * m[6] - m[3] * m[8], c = m[3] * m[7] - m[4] * m[6], whole = m[0] * a + m[1] * b + m[2] * c;
        if (!(std::abs(whole) > 1e-6f))
        {
            return false;
        }
        out[0] = (a * x + (m[2] * m[7] - m[1] * m[8]) * y + (m[1] * m[5] - m[2] * m[4]) * z) / whole;
        out[1] = (b * x + (m[0] * m[8] - m[2] * m[6]) * y + (m[2] * m[3] - m[0] * m[5]) * z) / whole;
        out[2] = (c * x + (m[1] * m[6] - m[0] * m[7]) * y + (m[0] * m[4] - m[1] * m[3]) * z) / whole;
        return true;
    }

    void measure(Shape& s, const uint8_t* bindings, uint32_t each)
    {
        float far2 = -1.0f;
        uint32_t at = 0;
        for (uint32_t v = 0; v < s.vertices; ++v)
        {
            const float* const p = s.positions + 3 * static_cast<size_t>(v);
            const float x = p[0] - s.grip[0], y = p[1] - s.grip[1], z = p[2] - s.grip[2], r2 = x * x + y * y + z * z;
            if (r2 > far2)
            {
                far2 = r2;
                at = v;
            }
        }
        std::memcpy(s.point, s.positions + 3 * static_cast<size_t>(at), sizeof(s.point));
        s.binding = bindings[static_cast<size_t>(at) * each];
        const float length = std::sqrt(std::max(far2, 1e-6f));
        float way[3], behind = 0.0f;
        for (size_t i = 0; i < 3; ++i)
        {
            way[i] = (s.point[i] - s.grip[i]) / length;
        }
        for (uint32_t v = 0; v < s.vertices; ++v)
        {
            const float* const p = s.positions + 3 * static_cast<size_t>(v);
            behind = std::max(behind, -((p[0] - s.grip[0]) * way[0] + (p[1] - s.grip[1]) * way[1] + (p[2] - s.grip[2]) * way[2]));
        }
        for (size_t i = 0; i < 3; ++i)
        {
            s.end[i] = s.grip[i] - way[i] * behind;
        }
        s.both = behind > 0.42f * length;
        s.known = true;
    }

    // For the log: the first weapons that are seen, and what they shine with.
    void tell(const cObject* object, int shine)
    {
        static std::unordered_set<uint32_t> s_told;
        if (s_told.size() >= 16 || !s_told.insert(object->id).second)
        {
            return;
        }
        const auto* const o = reinterpret_cast<const uint8_t*>(object);
        const char* const name = reinterpret_cast<const char*>(*g_types + object->type * kType + kModel);
        const auto least = [o](size_t i) { return field<uint16_t>(o, kLeast + 2 * i); };
        const auto most = [o](size_t i) { return field<uint16_t>(o, kMost + 2 * i); };
        static constexpr const char* kShines[] = {"nothing", "fire", "magic", "poison", "lightning", "gold", "green"};
        LOG("Arms: weapon {} is a {}: blows {}-{}, fire {}-{}, magic {}-{}, poison {}-{}, rarity {}; it shines with {}", object->id, std::string(name, strnlen(name, kModelLetters)), least(0), most(0), least(1),
            most(1), least(2), most(2), least(3), most(3), (field<uint32_t>(o, kRare) & kOneOfAKind) >> 16, kShines[std::clamp(shine, 0, 6)]);
    }

    double secondsNow()
    {
        const double walked = GrannyAsync::advanced();      // what the poses have gone on by
        return walked >= 0.0 ? walked : 0.001 * static_cast<double>(GetTickCount64());
    }
}

uint32_t Arms::color(int shine)
{
    static constexpr uint32_t kColors[7] = {0xC4D6F0, 0xFF8A3C, 0x6FB4FF, 0x86E05A, 0xE8F0FF, 0xFFD070, 0x8CF0B0};
    return kColors[std::clamp(shine, 0, 6)];
}

void Arms::install()
{
    g.found = Sig::resolve(kSigs) == 0;
}

void Arms::begin()
{
    Trails::begin();
    if (g_shapes.size() > 512)
    {
        g_shapes.clear();
    }
    g.id = 0;
    g.strikes = false;
}

int Arms::drawn(const cObject* object)
{
    g.id = 0;
    g.strikes = g.posed = false;
    g.shape = nullptr;
    if (!object || !g.found || Config::render.figureLight <= 0 || !(Config::render.blades || Config::render.trails))
    {
        return Plain;
    }
    const auto* const o = reinterpret_cast<const uint8_t*>(object);
    const uint8_t kind = field<uint32_t>(o, kFlags) & kWorn ? kindOf(object->type) : 0;
    if (!kind || Things::kindOf(object) >= 0)
    {
        return Plain;
    }
    const int shine = shineOf(o);
    tell(object, shine);
    g.id = object->id;
    g.strikes = Config::render.trails && (kind & kStrikes);
    g.color = color(shine);
    return Config::render.blades ? shine : Plain;
}

bool Arms::waits()
{
    return g.strikes && !g.posed;
}

void Arms::posed(const void* skeleton, const void* mesh, const float* positions, uint32_t vertices, const uint8_t* bindings, uint32_t each, const float* palette)
{
    if (!skeleton || !positions || !vertices)
    {
        return;
    }
    Shape& s = g_shapes[mesh];
    if (s.positions != positions || s.vertices != vertices)
    {
        s = Shape();
        s.positions = positions;
        s.vertices = vertices;
    }
    const auto* const bones = static_cast<const uint8_t*>(skeleton);
    if (!s.known)
    {
        // The bones may be a frame ahead of what is drawn: where the hand is counts when it is the same three times.
        float hand[3], grip[3];
        if (s.tried > 600 || !gripOf(bones, hand) || !back(palette + 12 * static_cast<size_t>(bindings[0]), hand, grip))
        {
            return;
        }
        ++s.tried;
        const float off = std::hypot(grip[0] - s.grip[0], grip[1] - s.grip[1], grip[2] - s.grip[2]);
        std::memcpy(s.grip, grip, sizeof(grip));
        s.agreed = off < 0.3f ? s.agreed + 1 : 0;
        if (s.agreed < 3)
        {
            return;
        }
        measure(s, bindings, each);
        if (g.logged < 16)
        {
            ++g.logged;
            LOG("Arms: a weapon ({}) is held at {:.1f} {:.1f} {:.1f}, its point is at {:.1f} {:.1f} {:.1f}{}", g.id, s.grip[0], s.grip[1], s.grip[2], s.point[0], s.point[1],
                s.point[2], s.both ? ", and it has two ends" : "");
        }
    }
    const float* const m = palette + 12 * static_cast<size_t>(s.binding);
    through(m, s.grip, g.hilt);
    through(m, s.point, g.point);
    through(m, s.end, g.end);
    if (!bearerOf(bones, g.root, g.axes))
    {
        return;
    }
    for (size_t i = 0; i < 3; ++i)
    {
        g.hilt[i] -= g.root[i];
        g.point[i] -= g.root[i];
        g.end[i] -= g.root[i];
    }
    g.shape = &s;
    g.posed = true;
}

void Arms::piece(IDirect3DDevice7* device)
{
    if (!g.strikes || !g.posed || !g.shape)
    {
        return;
    }
    const double now = secondsNow();
    const float much = 0.01f * static_cast<float>(Config::render.figureLight);
    for (int i = 0; i < (g.shape->both ? 2 : 1); ++i)
    {
        const float (&point)[3] = i ? g.end : g.point;
        // How it turns in the eyes of whoever holds it: one who turns around with it strikes nobody.
        float way[3];
        for (size_t k = 0; k < 3; ++k)
        {
            way[k] = (point[0] - g.hilt[0]) * g.axes[k][0] + (point[1] - g.hilt[1]) * g.axes[k][1] + (point[2] - g.hilt[2]) * g.axes[k][2];
        }
        const uint64_t who = static_cast<uint64_t>(g.id) << 1 | static_cast<uint64_t>(i);
        Trails::swing(who, now, g.hilt, point, way, g.color);
        Trails::draw(device, who, now, g.root, much);
    }
    g.strikes = false;      // its other pieces have nothing to add
}
