// The game's scripts, from here (script.h).
#include "game/script.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "sacred/object.h"
#include "sig.h"

#include <windows.h>

#include <cstring>

namespace
{
    using namespace Sacred;

    Thiscall<uint32_t(void* scripts, const void* line, int32_t* at, int32_t number, void* object, uint32_t a, uint32_t b)> g_interpret{};
    Global<uint8_t> g_net{};
    uintptr_t g_scripts = 0;

    const Sig::Entry kSigs[] = {
        {"cScripts", "B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 3B C7 74 ?? 83 F8 02 74 ?? 83 F8 03", 1, Sig::Take::Abs32, &g_scripts},              // 00AACF80
        {"cScripts interprets", "B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 3B C7 74 ?? 83 F8 02 74 ?? 83 F8 03", 6, Sig::Take::Rel32, &g_interpret},  // 00475680
        {"g_pNetPlayers", "A1 ?? ?? ?? ?? 55 3B C3 56 75 47 68 D0 3A 00 00", 1, Sig::Take::Abs32, &g_net},                              // 0182EBE8
    };
}

void GameScript::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        g_scripts = 0;
        LOG("Scripts: the game's interpreter was not found in this build");
    }
}

bool GameScript::there()
{
    return g_scripts && g_interpret.address;
}

bool GameScript::alone()
{
    return g_net.address && !*reinterpret_cast<const uint8_t*>(g_net.address + 4);
}

bool GameScript::run(const std::vector<uint8_t>& line, cObject* object, int32_t* end)
{
    // Before there is a world its lines reach for what is not there yet; its own buffer takes 2048 bytes.
    cObjectManager* const objects = Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
    if (!there() || !objects || !objects->hero() || line.size() < 4 || line.size() > 0x7F0)
    {
        return false;
    }
    int32_t at = 0;         // it goes on by as much as it has read; below 0 it would take the line for an open file
    const bool done = g_interpret(reinterpret_cast<void*>(g_scripts), line.data(), &at, -1, object, 0, 0) == 1;
    if (end)
    {
        *end = at;
    }
    return done;
}

bool GameScript::marked(const char* name, int32_t bit)
{
    // IF ...; nothing; ELSE; nothing: a condition that does not hold sends the game to behind the ELSE.
    std::vector<uint8_t> lines = {If, 0, 0, 0, IsVarBit};
    uint8_t b[4];
    std::memcpy(b, &bit, 4);
    lines.insert(lines.end(), b, b + 4);
    lines.insert(lines.end(), name, name + std::strlen(name) + 1);
    lines[2] = static_cast<uint8_t>(lines.size());
    const int32_t then = static_cast<int32_t>(lines.size());
    lines.insert(lines.end(), {Nothing, 0, 4, 0, Else, 0, 4, 0, Nothing, 0, 4, 0});
    int32_t at = 0;
    return run(lines, nullptr, &at) && at == then;
}

bool GameScript::mark(const char* name, int32_t bit)
{
    return Line(SetVarBit).text(Name, name).number(Number, bit).run() && marked(name, bit);
}

bool GameScript::value(const char* name, int32_t& out)
{
    struct Variable                             // cScripts keeps them in a vector (0049B2B0, SetVar)
    {
        char name[32];
        int32_t value;
    };
    static_assert(sizeof(Variable) == 0x24);
    constexpr size_t kVariables = 0x7550;
    if (!there())
    {
        return false;
    }
    __try
    {
        const auto* const* const all = reinterpret_cast<const Variable* const*>(g_scripts + kVariables);
        const Variable *first = all[0], *const last = all[1];
        if (!first || last < first || last - first > 0x10000)
        {
            return false;
        }
        for (; first != last; ++first)
        {
            if (std::strncmp(first->name, name, sizeof(first->name)) == 0)
            {
                out = first->value;
                return true;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return false;
}

bool GameScript::keep(const char* name, int32_t number)
{
    int32_t now = 0;
    return Line(SetVar).text(Name, name).number(Number, number).run() && value(name, now) && now == number;
}

GameScript::Line::Line(uint16_t command)
{
    m_bytes = {static_cast<uint8_t>(command), static_cast<uint8_t>(command >> 8), 0, 0};
}

GameScript::Line& GameScript::Line::alone(uint8_t label)
{
    m_bytes.push_back(label);
    return *this;
}

GameScript::Line& GameScript::Line::byte(uint8_t label, uint8_t value)
{
    m_bytes.insert(m_bytes.end(), {label, value});
    return *this;
}

GameScript::Line& GameScript::Line::half(uint8_t label, uint16_t value)
{
    m_bytes.insert(m_bytes.end(), {label, static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8)});
    return *this;
}

GameScript::Line& GameScript::Line::number(uint8_t label, int32_t value)
{
    uint8_t b[4];
    std::memcpy(b, &value, 4);
    m_bytes.push_back(label);
    m_bytes.insert(m_bytes.end(), b, b + 4);
    return *this;
}

GameScript::Line& GameScript::Line::tile(uint8_t label, int32_t column, int32_t row, int32_t layer)
{
    const int32_t where[3] = {column, row, layer};
    uint8_t b[12];
    std::memcpy(b, where, 12);
    m_bytes.push_back(label);
    m_bytes.insert(m_bytes.end(), b, b + 12);
    return *this;
}

GameScript::Line& GameScript::Line::text(uint8_t label, const char* value)
{
    m_bytes.push_back(label);
    m_bytes.insert(m_bytes.end(), value, value + std::strlen(value) + 1);
    return *this;
}

bool GameScript::Line::run(cObject* object)
{
    m_bytes[2] = static_cast<uint8_t>(m_bytes.size());
    m_bytes[3] = static_cast<uint8_t>(m_bytes.size() >> 8);
    return GameScript::run(m_bytes, object);
}
