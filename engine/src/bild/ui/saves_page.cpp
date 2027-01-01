// The savegames on one page (saves_page.h).
#include "ui/saves_page.h"
#include "ui/page_kit.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "game/language.h"
#include "game/savegames.h"
#include "log.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"

#include <imgui.h>

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
    using namespace PageKit;
    using Savegames::Save;
    using SavesPage::Answer;

    enum Text { Heroes, AllOfThem, Games, Level, Day, Today, Yesterday, Quick, Auto, NewOne, LoadIt, SaveIt, EraseIt, BackTo, CancelIt, Overwrite, EraseSure, LoadSure, NameOf,
        NoneYet, OtherVersion, Damaged, OthersStay, OverwriteIt, SaveAsNew, OldGoes, Played, Hours, Minutes, Texts };
    constexpr int kLanguages = 11;
#include "ui/saves_texts.inc"

    // How the game calls them: the names it gives a new hero, by his kind.
    struct Class
    {
        const char *key, *english;
    };
    constexpr Class kClasses[] = {{"UI_DEFAULT_SERAPHIM", "Seraphim"}, {"UI_DEFAULT_GLADIATOR", "Gladiator"}, {"UI_DEFAULT_KAMPFMAGIER", "Battle Mage"},
        {"UI_DEFAULT_DUNKELELF", "Dark Elf"}, {"UI_DEFAULT_WALDELFIN", "Wood Elf"}, {"UI_DEFAULT_VAMPIRIN", "Vampiress"}, {"UI_DEFAULT_ZWERG", "Dwarf"},
        {"UI_DEFAULT_DAEMONIN", "Daemon"}};
    constexpr int kKinds = static_cast<int>(std::size(kClasses));

    constexpr float kHeroes = 236.0f, kList = 280.0f, kListWide = 716.0f;
    constexpr float kHeroRow = 33.0f, kSaveRow = 72.0f, kPictureHigh = 63.0f, kPictureWide = 84.0f;
    constexpr int kRows = 8;
    constexpr int kIdHero = 0, kIdRow = 20, kIdButton = 60, kIdAsk = 70;        // of the mouse's glow
    constexpr size_t kPictures = 20;                                            // kept on the card
    constexpr size_t kLongest = 60;                                             // letters of a name, the game's own

    struct Files
    {
        std::atomic<bool> read{false};
        std::vector<Save> all;
    };

    struct Thumb
    {
        nvrhi::TextureHandle texture;
        uint64_t used = 0;
        float shown = 0.0f;
    };

    enum class Asks { Nothing, Name, Erase, Load };

    struct
    {
        int language = 0;
        bool saving = false;
        std::string newName;
        std::array<std::string, kKinds> classes;
        std::shared_ptr<Files> files;
        std::vector<int> shown;                 // of files->all, those of the chosen hero; -1: a new one
        int hero = -1;                          // of kClasses; -1: all of them
        int chosen = 0;                         // of `shown`
        float first = 0.0f, scroll = 0.0f;      // rows above the first one, and where the list is on its way there
        uint32_t keep = 0;                      // where to be after the files have been read again
        bool listed = false;
        Asks asks = Asks::Nothing;
        std::string typed;                      // UTF-8
        size_t caret = 0;
        int answer = 0;                         // the question's button that Enter takes
        double blink = 0.0;
        double clicked = -1.0;                  // when the chosen row was clicked last
        bool pictured = false;                  // one picture has been made in this frame
    } g;

    // Only the presenting thread's.
    std::unordered_map<uint32_t, Thumb> g_thumbs;
    uint64_t g_frame = 0;
    std::atomic<bool> g_stale{false};           // the files may be others by now

    const char* text(Text t) { return kTexts[t][g.language]; }

    std::string with(Text t, int number)
    {
        std::string s = text(t);
        if (const size_t at = s.find("{}"); at != std::string::npos)
        {
            s.replace(at, 2, std::to_string(number));
        }
        return s;
    }

    std::string narrow(const std::wstring& w, unsigned page = CP_UTF8)
    {
        std::string s(static_cast<size_t>(std::max(WideCharToMultiByte(page, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), 0)), '\0');
        WideCharToMultiByte(page, 0, w.c_str(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
        return s;
    }

    std::wstring widen(const std::string& s)
    {
        std::wstring w(static_cast<size_t>(std::max(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0), 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
        return w;
    }

    // In the letters the game keeps names in.
    std::string gameLetters(const std::string& s) { return narrow(widen(s), Savegames::codePage(g.language)); }

    // Of kClasses: the vampiress has two kinds, by day and by night.
    int classOf(uint32_t kind) { return kind >= 1 && kind <= 6 ? static_cast<int>(kind) - 1 : kind >= 7 && kind <= 9 ? static_cast<int>(kind) - 2 : -1; }

    bool isAuto(const Save& s) { return s.automatic; }

    std::string title(const Save& s)
    {
        if (!s.name.empty() && !isAuto(s) && s.number != Savegames::kQuick)
        {
            return s.name;
        }
        const int c = classOf(s.kind);
        return !s.hero.empty() ? s.hero : c >= 0 ? g.classes[static_cast<size_t>(c)] : std::format("GAME{:02}.PAK", s.number);
    }

    std::string below(const Save& s)
    {
        std::string out;
        const auto add = [&out](const std::string& part) {
            if (!part.empty())
            {
                out += (out.empty() ? "" : g.language == 10 ? "、" : ", ") + part;
            }
        };
        const std::string first = title(s);
        const int c = classOf(s.kind);
        const std::string kind = c >= 0 ? g.classes[static_cast<size_t>(c)] : std::string();
        if (s.hero != first)
        {
            add(s.hero);
        }
        if (kind != first && kind != s.hero)
        {
            add(kind);
        }
        if (s.level)
        {
            add(with(Level, static_cast<int>(s.level)));
        }
        if (s.day > 0)
        {
            add(with(Day, s.day));
        }
        if (s.played > 0)
        {
            const std::string minutes = with(Minutes, s.played % 60), took = s.played < 60 ? minutes : with(Hours, s.played / 60) + (g.language == 10 ? "" : " ") + minutes;
            add(std::vformat(text(Played), std::make_format_args(took)));
        }
        return out;
    }

    std::string when(const Save& s)
    {
        SYSTEMTIME t = {}, now = {};
        const FILETIME f = {static_cast<DWORD>(s.saved), static_cast<DWORD>(s.saved >> 32)};
        FileTimeToSystemTime(&f, &t);
        GetLocalTime(&now);
        FILETIME n = {};
        SystemTimeToFileTime(&now, &n);
        constexpr uint64_t kDay = 864000000000ull;
        const uint64_t today = (static_cast<uint64_t>(n.dwHighDateTime) << 32 | n.dwLowDateTime) / kDay, day = s.saved / kDay;
        char date[48], time[16];
        constexpr const char* kOrder[kLanguages] = {"%d/%d/%d", "%d/%d/%d", "%d.%d.%d", "%d/%d/%d", "%d/%d/%d", "%d.%02d.%d", "%d. %02d. %02d.", "%d.%02d.%d", "%d. %d. %d", "%d/%d/%d",
            "%d/%d/%d"};
        const bool yearFirst = g.language == 6 || g.language == 10;
        sprintf_s(date, kOrder[g.language], yearFirst ? t.wYear : t.wDay, t.wMonth, yearFirst ? t.wDay : t.wYear);
        sprintf_s(time, "%d:%02d", t.wHour, t.wMinute);
        return std::string(day == today ? text(Today) : day + 1 == today ? text(Yesterday) : date) + "  " + time;
    }

    // ---- What is shown ----

    const Save* saveAt(int row) { return row >= 0 && row < static_cast<int>(g.shown.size()) && g.shown[static_cast<size_t>(row)] >= 0 ? &g.files->all[static_cast<size_t>(g.shown[static_cast<size_t>(row)])] : nullptr; }
    bool isNew(int row) { return row >= 0 && row < static_cast<int>(g.shown.size()) && g.shown[static_cast<size_t>(row)] < 0; }
    float furthest() { return static_cast<float>(std::max(static_cast<int>(g.shown.size()) - kRows, 0)); }

    void see(int row)
    {
        g.chosen = std::clamp(row, 0, std::max(static_cast<int>(g.shown.size()) - 1, 0));
        g.first = std::clamp(g.first, static_cast<float>(g.chosen - kRows + 1), static_cast<float>(g.chosen));
        g.first = std::clamp(g.first, 0.0f, furthest());
    }

    void list(int hero)
    {
        g.hero = hero;
        g.shown.clear();
        if (g.saving)
        {
            g.shown.push_back(-1);
        }
        for (size_t i = 0; i < g.files->all.size(); ++i)
        {
            if (hero < 0 || classOf(g.files->all[i].kind) == hero)
            {
                g.shown.push_back(static_cast<int>(i));
            }
        }
    }

    void read()
    {
        g_stale = true;
        g.files = std::make_shared<Files>();
        g.listed = false;
        std::thread([files = g.files, page = Savegames::codePage(g.language)] {
            files->all = Savegames::read(page);
            files->read = true;
        }).detach();
    }

    // The game's little picture has sixteen shades a colour: twice as large, by a filter that also rounds them off (Mitchell's).
    nvrhi::TextureHandle larger(const Save& s)
    {
        constexpr int kTimes = 2, W = Savegames::kWide, H = Savegames::kHigh, w = W * kTimes, h = H * kTimes;
        std::array<std::array<float, 4>, kTimes> weights;
        for (int k = 0; k < kTimes; ++k)
        {
            const float t = (static_cast<float>(k) + 0.5f) / kTimes - 0.5f;
            for (int i = 0; i < 4; ++i)
            {
                const float x = std::abs(static_cast<float>(i - 1) - (t < 0.0f ? t + 1.0f : t));
                weights[static_cast<size_t>(k)][static_cast<size_t>(i)] = x < 1.0f ? (7.0f * x * x * x - 12.0f * x * x + 16.0f / 3.0f) / 6.0f
                    : x < 2.0f ? (-7.0f / 3.0f * x * x * x + 12.0f * x * x - 20.0f * x + 32.0f / 3.0f) / 6.0f : 0.0f;
            }
        }
        const auto from = [](int k) { return (static_cast<float>(k) + 0.5f) / kTimes - 0.5f < 0.0f ? -2 : -1; };
        std::vector<float> wide(static_cast<size_t>(w) * H * 3);
        for (int y = 0; y < H; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                float* out = &wide[(static_cast<size_t>(y) * w + x) * 3];
                for (int i = 0; i < 4; ++i)
                {
                    const uint32_t p = s.picture[static_cast<size_t>(y) * W + std::clamp(x / kTimes + from(x % kTimes) + i, 0, W - 1)];
                    const float a = weights[static_cast<size_t>(x % kTimes)][static_cast<size_t>(i)];
                    for (int c = 0; c < 3; ++c)
                    {
                        out[c] += a * static_cast<float>(p >> (8 * c) & 0xFF);
                    }
                }
            }
        }
        DDrawRhi::Anc::Picture picture;
        picture.format = nvrhi::Format::BGRA8_UNORM;
        picture.levels.push_back({static_cast<uint32_t>(w), static_cast<uint32_t>(h), static_cast<size_t>(w) * 4, 0});
        picture.data.resize(static_cast<size_t>(w) * h * 4);
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                uint8_t* out = &picture.data[(static_cast<size_t>(y) * w + x) * 4];
                for (int c = 0; c < 3; ++c)
                {
                    float v = 0.0f;
                    for (int i = 0; i < 4; ++i)
                    {
                        v += weights[static_cast<size_t>(y % kTimes)][static_cast<size_t>(i)] *
                            wide[(static_cast<size_t>(std::clamp(y / kTimes + from(y % kTimes) + i, 0, H - 1)) * w + x) * 3 + c];
                    }
                    out[c] = static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
                }
                out[3] = 0xFF;
            }
        }
        return DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), picture, "savegame");
    }

    void thumb(const Save& s, float x, float y, float light)
    {
        const ImVec2 a = at(x, y), b = at(x + kPictureWide, y + kPictureHigh);
        kit.list->AddRectFilled(a, b, color(0.0f, 0.004f, 0.006f, 0.75f));
        if (!s.picture.empty())
        {
            Thumb& t = g_thumbs[s.number];
            if (!t.texture && !g.pictured)
            {
                g.pictured = true;
                t.texture = larger(s);
            }
            t.used = g_frame;
            if (t.texture)
            {
                t.shown = std::min(t.shown + kit.step / 0.2f, 1.0f);
                kit.list->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(t.texture.Get()))), a, b, ImVec2(0, 0), ImVec2(1, 1),
                    color(light, light, light, t.shown));
            }
        }
        kit.list->AddRect(a, b, color(0.52f, 0.42f, 0.30f, 0.35f + 0.45f * light), 0.0f, 0, std::max(1.0f, kit.scale));
    }

    void band(float x, float y, float w, float h, float much)
    {
        if (much > 0.01f)
        {
            const ImU32 full = color(0.80f, 0.62f, 0.30f, 0.115f * much), none = color(0.80f, 0.62f, 0.30f, 0.0f);
            const float middle = x + w * 0.42f;
            kit.list->AddRectFilledMultiColor(at(x, y), at(middle, y + h), none, full, full, none);
            kit.list->AddRectFilledMultiColor(at(middle, y), at(x + w, y + h), full, none, none, full);
        }
    }

    void line(float x, float to, float y, float a)
    {
        const ImU32 full = color(0.60f, 0.50f, 0.36f, a), none = color(0.60f, 0.50f, 0.36f, 0.0f);
        const float middle = (x + to) * 0.5f, thick = std::max(1.0f / kit.scale, 0.7f);
        kit.list->AddRectFilledMultiColor(at(x, y), at(middle, y + thick), none, full, full, none);
        kit.list->AddRectFilledMultiColor(at(middle, y), at(to, y + thick), full, none, none, full);
    }

    void heroes()
    {
        std::array<int, kKinds> count{};
        for (const Save& s : g.files->all)
        {
            if (const int c = classOf(s.kind); c >= 0)
            {
                ++count[static_cast<size_t>(c)];
            }
        }
        const int kinds = static_cast<int>(std::count_if(count.begin(), count.end(), [](int n) { return n > 0; }));
        float y = frame(kLeft, kTop, kHeroes, kHead + kHeroRow * static_cast<float>(1 + kinds) + kFoot, text(Heroes));
        for (int c = -1; c < kKinds; ++c)
        {
            const int n = c < 0 ? static_cast<int>(g.files->all.size()) : count[static_cast<size_t>(c)];
            if (c >= 0 && !n)
            {
                continue;
            }
            const bool hot = kit.drag < 0 && over(kLeft + 14, y, kHeroes - 28, kHeroRow);
            const float warm = std::max(warmth(kIdHero + 1 + c, hot), g.hero == c ? 1.0f : 0.0f);
            band(kLeft + 14, y + 1, kHeroes - 28, kHeroRow - 2, warm * (g.hero == c ? 1.5f : 1.0f));
            write(c < 0 ? text(AllOfThem) : g.classes[static_cast<size_t>(c)], kLeft + kIn, y + kHeroRow * 0.5f, kLabel, warm, 0.0f, kHeroes - 2 * kIn - 34);
            write(std::to_string(n), kLeft + kHeroes - kIn, y + kHeroRow * 0.5f, kValue, warm, 1.0f, 40.0f, 0.8f);
            if (hot && kit.click && g.hero != c)
            {
                list(c);
                g.first = g.scroll = 0.0f;
                see(0);
            }
            y += kHeroRow;
        }
    }

    // The savegames; true: the chosen one was clicked twice.
    bool saves()
    {
        bool twice = false;
        const float w = kListWide, top = frame(kList, kTop, w, kHead + kSaveRow * kRows + kFoot, text(Games)), tall = kSaveRow * kRows;
        const int n = static_cast<int>(g.shown.size());
        const bool scrolls = n > kRows;
        const float left = kList + 14, right = kList + w - (scrolls ? 40.0f : 14.0f);
        if (kit.wheel && over(kList, top, w, tall))
        {
            g.first = std::clamp(g.first - static_cast<float>(kit.wheel), 0.0f, furthest());
        }
        // The groove on the right, with the knob of the game's sliders.
        if (scrolls)
        {
            const float x = kList + w - 27.0f, from = top + 14.0f, to = top + tall - 14.0f;
            const bool there = over(x - 12, top, 24, tall);
            if (kit.click && there)
            {
                kit.drag = kIdButton;
            }
            if (kit.drag == kIdButton)
            {
                g.first = std::round(std::clamp((kit.mouse.y - from) / (to - from), 0.0f, 1.0f) * furthest());
            }
            const float warm = warmth(kIdButton + 9, there || kit.drag == kIdButton), k = from + (to - from) * g.scroll / std::max(furthest(), 1.0f);
            kit.list->AddRectFilled(at(x - 3.0f, from - 6), at(x + 3.0f, to + 6), color(0, 0, 0, 0.55f), 3.0f * kit.scale);
            kit.list->AddRect(at(x - 3.0f, from - 6), at(x + 3.0f, to + 6), color(0.42f, 0.36f, 0.30f, 0.75f), 3.0f * kit.scale, 0, std::max(1.0f, 0.7f * kit.scale));
            piece(Piece::Knob, x - wide(Piece::Knob) * 0.5f, k - high(Piece::Knob) * 0.5f, 0.9f + 0.1f * warm);
            glow(x, k, 15.0f, 0.62f, 0.80f, 1.0f, 0.35f * warm);
        }
        g.scroll += (g.first - g.scroll) * (1.0f - std::exp(-kit.step * 18.0f));
        if (std::abs(g.first - g.scroll) < 0.004f)
        {
            g.scroll = g.first;
        }
        kit.list->PushClipRect(at(kList + 13, top), at(kList + w - 13, top + tall), true);
        for (int r = static_cast<int>(g.scroll); r < std::min(static_cast<int>(g.scroll) + kRows + 1, n); ++r)
        {
            const float y = top + (static_cast<float>(r) - g.scroll) * kSaveRow, middle = y + kSaveRow * 0.5f;
            const bool chosen = r == g.chosen, hot = kit.drag < 0 && kit.mouse.y >= top && kit.mouse.y < top + tall && over(left, y, right - left, kSaveRow);
            const float warm = std::max(warmth(kIdRow + r % (kRows + 2), hot) * 0.6f, chosen ? 1.0f : 0.0f);
            band(left, y + 1, right - left, kSaveRow - 2, chosen ? 1.8f : warm);
            if (r + 1 < n)
            {
                line(left + 10, right - 10, y + kSaveRow - 0.5f, 0.30f);
            }
            const float x = kList + kIn, words = x + kPictureWide + 17.0f, side = right - 14.0f;
            if (const Save* s = saveAt(r))
            {
                thumb(*s, x, middle - kPictureHigh * 0.5f, 0.86f + 0.14f * warm);
                const float dim = s->loads ? 1.0f : 0.5f, first = middle - 12.0f, second = middle + 12.5f;
                const std::string date = when(*s), mark = s->number == Savegames::kQuick ? text(Quick) : isAuto(*s) ? text(Auto) : "";
                write(title(*s), words, first, kLabel, warm, 0.0f, side - words - textWide(date, kValue) - 18.0f, dim);
                write(date, side, first, kValue, warm, 1.0f, 240.0f, dim);
                write(s->loads ? below(*s) : text(s->whole ? OtherVersion : Damaged), words, second, kTip, 0.12f, 0.0f, side - words - (mark.empty() ? 0.0f : textWide(mark, kTip) + 18.0f), 0.80f);
                write(mark, side, second, kTip, 1.0f, 1.0f, 240.0f, 0.85f);
            }
            else
            {
                const ImVec2 a = at(x, middle - kPictureHigh * 0.5f), b = at(x + kPictureWide, middle + kPictureHigh * 0.5f);
                kit.list->AddRectFilled(a, b, color(0.0f, 0.004f, 0.006f, 0.55f));
                kit.list->AddRect(a, b, color(0.52f, 0.42f, 0.30f, 0.45f + 0.35f * warm), 0.0f, 0, std::max(1.0f, kit.scale));
                orb(Piece::Plus, x + kPictureWide * 0.5f, middle, warm);
                write(text(NewOne), words, middle - 12.0f, kLabel, warm, 0.0f, side - words);
                write(text(OthersStay), words, middle + 12.5f, kTip, 0.12f, 0.0f, side - words, 0.80f);
            }
            if (hot && kit.click)
            {
                const double now = ImGui::GetTime();
                twice = chosen && now - g.clicked < 0.45;
                g.clicked = twice ? -1.0 : now;
                see(r);
            }
        }
        kit.list->PopClipRect();
        if (!n)
        {
            write(text(NoneYet), kList + w * 0.5f, top + tall * 0.5f, kLabel, 0.12f, 0.5f, w - 60, 0.75f);
        }
        return twice;
    }

    bool pressed(ImGuiKey key, ImGuiKey pad = ImGuiKey_None, bool repeat = false)
    {
        return ImGui::IsKeyPressed(key, repeat) || (pad != ImGuiKey_None && ImGui::IsKeyPressed(pad, repeat));
    }

    // ---- The name of a new savegame, and the questions ----

    size_t before(size_t i)
    {
        while (i > 0 && (static_cast<uint8_t>(g.typed[--i]) & 0xC0) == 0x80)
        {
        }
        return i;
    }

    size_t after(size_t i)
    {
        if (i < g.typed.size())
        {
            for (++i; i < g.typed.size() && (static_cast<uint8_t>(g.typed[i]) & 0xC0) == 0x80; ++i)
            {
            }
        }
        return i;
    }

    void type()
    {
        const ImGuiIO& io = ImGui::GetIO();
        const size_t was = g.caret, size = g.typed.size();
        if (!io.KeyCtrl)
        {
            for (const ImWchar c : io.InputQueueCharacters)
            {
                if (c >= 32 && c != 127)
                {
                    const std::string letter = narrow(std::wstring(1, static_cast<wchar_t>(c)));
                    if (gameLetters(g.typed + letter).size() <= kLongest)
                    {
                        g.typed.insert(g.caret, letter);
                        g.caret += letter.size();
                    }
                }
            }
        }
        if (pressed(ImGuiKey_Backspace, ImGuiKey_None, true) && g.caret)
        {
            const size_t from = io.KeyCtrl ? 0 : before(g.caret);
            g.typed.erase(from, g.caret - from);
            g.caret = from;
        }
        if (pressed(ImGuiKey_Delete, ImGuiKey_None, true))
        {
            g.typed.erase(g.caret, after(g.caret) - g.caret);
        }
        g.caret = pressed(ImGuiKey_LeftArrow, ImGuiKey_None, true) ? before(g.caret) : pressed(ImGuiKey_RightArrow, ImGuiKey_None, true) ? after(g.caret)
            : pressed(ImGuiKey_Home) ? 0 : pressed(ImGuiKey_End) ? g.typed.size() : g.caret;
        if (g.caret != was || g.typed.size() != size)
        {
            g.blink = 0.0;
        }
    }

    // The answer he gave, from 1; -1: none of them, he cancels. `below`: said under the name.
    int question(const std::string& about, const char* asks, const char* below, std::initializer_list<const char*> answers, bool name)
    {
        const int n = static_cast<int>(answers.size());
        const float each = 212.0f, w = std::max(492.0f, each * static_cast<float>(n + 1) + 2 * kIn), x = 512.0f - w * 0.5f, y = 268.0f;
        const float h = (name ? 208.0f : 186.0f) + (*below ? 24.0f : 0.0f);
        kit.list->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, color(0.0f, 0.004f, 0.006f, 0.55f));
        kit.list->AddRectFilled(at(x + 13, y + 13), at(x + w - 13, y + h - 13), color(0.006f, 0.014f, 0.016f, 0.86f));
        frame(x, y, w, h, "");
        float middle = y + 46.0f;
        write(name ? asks : about, 512.0f, middle, kLabel, name ? 0.0f : 1.0f, 0.5f, w - 2 * kIn - 10);
        if (name)
        {
            if (!about.empty())
            {
                write(about, 512.0f, middle + 25.0f, kTip, 1.0f, 0.5f, w - 2 * kIn - 10, 0.9f);
            }
            type();
            middle += about.empty() ? 45.0f : 58.0f;
            const float l = x + 40.0f, r = x + w - 40.0f, room = r - l - 24.0f;
            kit.list->AddRectFilled(at(l, middle - 17), at(r, middle + 17), color(0, 0, 0, 0.6f), 3.0f * kit.scale);
            kit.list->AddRect(at(l, middle - 17), at(r, middle + 17), color(0.62f, 0.50f, 0.34f, 0.8f), 3.0f * kit.scale, 0, std::max(1.0f, kit.scale));
            const float whole = std::max(textWide(g.typed, kLabel), 1.0f), size = kLabel * std::min(room / whole, 1.0f);
            write(g.typed, l + 12, middle, size, 0.0f, 0.0f, room + 1.0f);
            g.blink += kit.step;
            if (std::fmod(g.blink, 1.0) < 0.55)
            {
                const float c = l + 12 + textWide(g.typed.substr(0, g.caret), size);
                kit.list->AddRectFilled(at(c + 0.5f, middle - 11), at(c + 2.0f, middle + 11), color(1.0f, 0.90f, 0.62f, 0.95f));
            }
            write(below, 512.0f, middle + 34.0f, kTip, 0.12f, 0.5f, w - 80.0f, 0.95f);
        }
        else
        {
            if (textWide(asks, kTip) <= w - 80.0f)
            {
                write(asks, 512.0f, middle + 40.0f, kTip, 0.12f, 0.5f, w - 80.0f, 0.95f);
            }
            else
            {
                paragraph(asks, x + 40.0f, middle + 34.0f, w - 80.0f, 0.12f, 0.95f);
            }
        }
        // The answers and, last, to cancel. The mouse that moves over one, Tab and the pad's cross choose; the arrows, too, when they have no letters to go through.
        const bool on = pressed(ImGuiKey_Tab, ImGuiKey_GamepadDpadRight) || pressed(ImGuiKey_GamepadLStickRight) || (!name && pressed(ImGuiKey_RightArrow));
        const bool back = pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft) || (!name && pressed(ImGuiKey_LeftArrow));
        g.answer = (g.answer + (back || (on && ImGui::GetIO().KeyShift) ? n : on ? 1 : 0)) % (n + 1);
        const bool moves = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
        const float foot = y + h - 40.0f;
        int given = 0;
        for (int i = 0; i <= n; ++i)
        {
            const float middleOf = 512.0f + (static_cast<float>(i) - 0.5f * static_cast<float>(n)) * each;
            if (moves && over(middleOf - each * 0.5f + 8.0f, foot - 17.0f, each - 16.0f, 34.0f))
            {
                g.answer = i;
            }
            if (button(kIdAsk + i, middleOf, foot, each - 16.0f, i < n ? answers.begin()[i] : text(CancelIt), true, i == g.answer))
            {
                given = i + 1;
            }
        }
        if (pressed(ImGuiKey_Enter, ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_KeypadEnter))
        {
            given = g.answer + 1;
        }
        return given > n || pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight) ? -1 : given;
    }

    void ask(Asks what)
    {
        g.asks = what;
        g.answer = 0;
        kit.warm[kIdAsk] = kit.warm[kIdAsk + 1] = kit.warm[kIdAsk + 2] = 0.0f;
        if (what == Asks::Name)
        {
            const Save* s = saveAt(g.chosen);
            g.answer = s ? 1 : 0;               // to keep both
            g.typed = s ? s->name : g.newName;
            g.caret = g.typed.size();
            g.blink = 0.0;
        }
    }
}

bool SavesPage::available()
{
    return Config::ui.savesPage && Config::ddraw.nvrhi && !Config::ddraw.vulkan && Config::ui.menuPages && PageKit::available();
}

void SavesPage::open(bool saving, const std::string& language, const std::string& name)
{
    g = {};
    g.language = std::clamp(Language::ofOurs(language), 0, kLanguages - 1);
    g.saving = saving;
    g.newName = name;
    for (int c = 0; c < kKinds; ++c)
    {
        const std::string own = narrow(Language::text(kClasses[c].key));
        g.classes[static_cast<size_t>(c)] = own.empty() ? kClasses[c].english : own.substr(0, own.find_last_not_of(' ') + 1);
    }
    PageKit::open(g.language == 10);
    read();
}

void SavesPage::again()
{
    if (g.listed)       // else they are being read already, and `shown` belongs to the list before
    {
        const Save* const s = saveAt(g.chosen);
        g.keep = s ? s->number + 1 : 0;
    }
    read();
}

SavesPage::Answer SavesPage::draw()
{
    Answer answer;
    if (const int there = PageKit::begin(); there <= 0)
    {
        answer.what = there < 0 || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? Answer::Back : Answer::None;
        return answer;
    }
    ++g_frame;
    g.pictured = false;
    if (g_stale.exchange(false))
    {
        for (const auto& [number, thumb] : g_thumbs)
        {
            DDrawRhi::Context::forget(thumb.texture);
        }
        g_thumbs.clear();
    }
    if (g.files->read && !g.listed)
    {
        g.listed = true;
        const bool any = g.hero < 0 || std::any_of(g.files->all.begin(), g.files->all.end(), [](const Save& s) { return classOf(s.kind) == g.hero; });
        list(any ? g.hero : -1);
        const auto kept = std::find_if(g.shown.begin(), g.shown.end(), [](int i) { return g.keep && i >= 0 && g.files->all[static_cast<size_t>(i)].number + 1 == g.keep; });
        if (g.keep && kept == g.shown.end())
        {
            g.asks = Asks::Nothing;     // the one that was asked about is gone
        }
        see(kept == g.shown.end() ? 0 : static_cast<int>(kept - g.shown.begin()));
    }
    if (!g.listed)
    {
        static const std::shared_ptr<Files> s_none = std::make_shared<Files>();
        const std::shared_ptr<Files> reading = g.files;
        g.files = s_none;
        heroes();
        frame(kList, kTop, kListWide, kHead + kSaveRow * kRows + kFoot, text(Games));
        g.files = reading;
        answer.what = pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight) ? Answer::Back : Answer::None;
        return answer;
    }
    // Behind a question the page stands still.
    const bool asking = g.asks != Asks::Nothing;
    const ImVec2 mouse = kit.mouse;
    const bool click = kit.click;
    const int wheel = kit.wheel;
    if (asking)
    {
        kit.mouse = ImVec2(-1e6f, -1e6f);
        kit.click = false;
        kit.wheel = 0;
    }
    heroes();
    const bool twice = saves();
    const Save* const s = saveAt(g.chosen);
    const bool fresh = isNew(g.chosen), own = s && s->number != Savegames::kQuick && !isAuto(*s);
    const float each = kListWide / 4.0f, line = kButtons;
    const auto place = [&](int i) { return kList + each * (static_cast<float>(i) + 0.5f); };
    const bool main = !asking && (twice || pressed(ImGuiKey_Enter, ImGuiKey_GamepadFaceDown) || pressed(ImGuiKey_KeypadEnter));
    const bool canSave = g.saving && (fresh || own), canLoad = s && s->loads;
    const bool save = (g.saving && button(kIdButton + 1, place(0), line, each - 6.0f, text(own ? OverwriteIt : SaveIt), canSave)) || (g.saving && main && canSave);
    const bool load = button(kIdButton + 2, place(1), line, each - 6.0f, text(LoadIt), canLoad) || (main && canLoad && !canSave);
    const bool erase = button(kIdButton + 3, place(2), line, each - 6.0f, text(EraseIt), s != nullptr) || (!asking && s && pressed(ImGuiKey_Delete, ImGuiKey_GamepadFaceLeft));
    const bool back = button(kIdButton + 4, place(3), line, each - 6.0f, text(BackTo)) || (!asking && pressed(ImGuiKey_Escape, ImGuiKey_GamepadFaceRight));
    if (asking)
    {
        kit.mouse = mouse;
        kit.click = click;
        kit.wheel = wheel;
        const int yes = g.asks == Asks::Name ? (s ? question(title(*s), text(Overwrite), text(OldGoes), {text(OverwriteIt), text(SaveAsNew)}, true)
            : question("", text(NameOf), "", {text(SaveIt)}, true))
            : question(s ? title(*s) : "", text(g.asks == Asks::Erase ? EraseSure : LoadSure), "", {text(g.asks == Asks::Erase ? EraseIt : LoadIt)}, false);
        if (yes)
        {
            if (yes > 0)
            {
                answer.what = g.asks == Asks::Name ? Answer::Save : g.asks == Asks::Erase ? Answer::Erase : Answer::Load;
                answer.number = s && !(answer.what == Answer::Save && yes == 2) ? s->number : 0;
                answer.name = gameLetters(g.typed);
                answer.shown = g.typed;
                if (answer.what == Answer::Erase)       // it leaves the page at once; the files are read again when it is gone, or could not be deleted
                {
                    g.shown.erase(g.shown.begin() + g.chosen);
                    see(g.chosen);
                }
            }
            g.asks = Asks::Nothing;
        }
    }
    else if (back)
    {
        answer.what = Answer::Back;
    }
    else if (save)
    {
        ask(Asks::Name);
    }
    else if (load)
    {
        if (g.saving)
        {
            ask(Asks::Load);
        }
        else
        {
            answer.what = Answer::Load;
            answer.number = s->number;
        }
    }
    else if (erase)
    {
        ask(Asks::Erase);
    }
    else
    {
        const int step = pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, true) || pressed(ImGuiKey_GamepadLStickDown, ImGuiKey_None, true) ? 1
            : pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, true) || pressed(ImGuiKey_GamepadLStickUp, ImGuiKey_None, true) ? -1
            : pressed(ImGuiKey_PageDown, ImGuiKey_None, true) ? kRows : pressed(ImGuiKey_PageUp, ImGuiKey_None, true) ? -kRows
            : pressed(ImGuiKey_Home) ? -1000000 : pressed(ImGuiKey_End) ? 1000000 : 0;
        if (step)
        {
            see(std::clamp(g.chosen + step, 0, 1000000));
        }
        const int turn = pressed(ImGuiKey_Tab, ImGuiKey_GamepadR1) || pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight) ? 1
            : pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadL1) || pressed(ImGuiKey_GamepadDpadLeft) ? -1 : 0;
        if (turn)
        {
            int hero = g.hero;
            do
            {
                hero = (hero + 1 + turn + kKinds + 1) % (kKinds + 1) - 1;
            } while (hero >= 0 && std::none_of(g.files->all.begin(), g.files->all.end(), [hero](const Save& one) { return classOf(one.kind) == hero; }));
            list(hero);
            g.first = g.scroll = 0.0f;
            see(0);
        }
    }
    // The pictures not looked at for longest go.
    while (g_thumbs.size() > kPictures)
    {
        const auto oldest = std::min_element(g_thumbs.begin(), g_thumbs.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
        if (oldest->second.used + 8 > g_frame)
        {
            break;
        }
        DDrawRhi::Context::forget(oldest->second.texture);
        g_thumbs.erase(oldest);
    }
    return answer;
}
