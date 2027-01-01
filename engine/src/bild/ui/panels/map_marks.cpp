// The marks on the world map (map_marks.h).
#include "ui/panels/map_marks.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "game/bestiary.h"
#include "game/happenings.h"
#include "game/arena.h"
#include "game/invasions.h"
#include "game/language.h"
#include "game/returns.h"
#include "render/device_proxy.h"
#include "ui/panels/brush.h"
#include "ui/panels/words.h"
#include "ui/ui_canvas.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Panels::MapMarks
{
    namespace
    {
        // In lines of a screen of 1440.
        constexpr float kRadius = 37.0f, kRoom = 6.0f, kBand = 30.0f;
        constexpr float kCell = 192.0f;         // of the portraits, six in a row
        constexpr int kAcross = 6;
        constexpr DWORD kLingers = 60000;       // milliseconds: so long after the map was closed the portraits stay in memory

        struct Sight
        {
            float x = 0.0f, y = 0.0f, scale = 1.0f, pointerX = 0.0f, pointerY = 0.0f;
            float shown = 1.0f;                 // of the marks
        };
        Sight g_sight;
        bool g_open = false;                    // the map was drawn in this frame
        DWORD g_last = 0;
        std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
        nvrhi::TextureHandle g_portraits;
        bool g_asked = false;

        struct Mark
        {
            float x = 0.0f, y = 0.0f;           // on the screen
            int face = -1;                      // its place among the portraits
            bool awake = true;                  // it is there; otherwise pale: it will be
            std::wstring below, title, says, more;
        };
        std::vector<Mark> g_marks;
        int g_over = -1;
        float g_unit = 1.0f;                    // the screen's pixels for a line

        nvrhi::ITexture* portraits()
        {
            if (!g_asked)
            {
                g_asked = true;
                static const std::wstring s_file = DDrawRhi::Anc::path(L"bestiario.anc", L"ANCARIA_BESTIARIO");
                g_reading = DDrawRhi::Anc::read("Marks on the map", s_file, {"signori"}, 0);
            }
            if (g_reading && g_reading->state > 0)
            {
                if (!g_reading->pictures.empty())
                {
                    g_portraits = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), g_reading->pictures[0], "marks on the map");
                }
                g_reading = nullptr;
            }
            return g_portraits.Get();
        }

        void give()
        {
            if (g_portraits)
            {
                DDrawRhi::Context::forget(g_portraits);
                g_portraits = nullptr;
            }
            g_reading = nullptr;
            g_asked = false;
        }

        // The place of his portrait among those of all bosses, in the order of the book; behind them all stands the chief of the orcs.
        int portraitOf(int beast)
        {
            const std::span<const Bestiary::Beast> all = Bestiary::all();
            return beast < 0 ? -1 : static_cast<int>(std::count_if(all.begin(), all.begin() + beast, [](const Bestiary::Beast& b) { return b.boss; }));
        }

        std::wstring span(int minutes)
        {
            constexpr int kHungarian = 6, kRussian = 7, kJapanese = 10;
            const int l = Words::used(), h = minutes / 60, m = minutes % 60;
            const wchar_t* const hours = l == kHungarian ? L" ó" : l == kRussian ? L" ч" : l == kJapanese ? L"時間" : L" h";
            const wchar_t* const rest = l == kHungarian ? L" p" : l == kRussian ? L" мин" : l == kJapanese ? L"分" : L" min";
            std::wstring out = h ? std::to_wstring(h) + hours : std::wstring();
            if (m || !h)
            {
                out += (h && l != kJapanese ? L" " : L"") + std::to_wstring(m) + rest;
            }
            return out;
        }

        std::wstring clockOf(int seconds) { return std::to_wstring(seconds / 60) + (seconds % 60 < 10 ? L":0" : L":") + std::to_wstring(seconds % 60); }

        void add(Mark m, float column, float row)
        {
            const float reach = (2.0f * kRadius + kRoom) * g_unit;
            m.x = (0.35741f * (column - row) + 1018.75f - g_sight.x) * g_sight.scale;
            m.y = (0.35794f * (column + row) - 186.947f - g_sight.y) * g_sight.scale;
            // Those of one place side by side.
            for (bool moved = true; moved;)
            {
                moved = false;
                for (const Mark& other : g_marks)
                {
                    if (std::hypot(other.x - m.x, other.y - m.y) < reach - 1.0f)
                    {
                        m.x = other.x + reach;
                        m.y = other.y;
                        moved = true;
                    }
                }
            }
            if (std::hypot(g_sight.pointerX - m.x, g_sight.pointerY - m.y) < kRadius * g_unit)
            {
                g_over = static_cast<int>(g_marks.size());
            }
            g_marks.push_back(std::move(m));
        }

        void look()
        {
            g_marks.clear();
            g_over = -1;
            if (const Invasions::Now& now = Invasions::now(); now.stage != Invasions::Stage::None)
            {
                Mark m;
                m.face = portraitOf(static_cast<int>(Bestiary::all().size()));
                m.below = now.stage == Invasions::Stage::Fight ? std::to_wstring(now.slain) + L" / " + std::to_wstring(now.needed) : clockOf(now.seconds);
                if (const auto& row = Happenings::all()[static_cast<size_t>(Happenings::Which::Invasion)])
                {
                    m.title = row->title;
                    m.says = row->says;
                }
                add(std::move(m), static_cast<float>(now.column) + 0.5f, static_cast<float>(now.row) + 0.5f);
            }
            if (const Arena::Now& now = Arena::now(); now.told)
            {
                Mark m;
                m.face = portraitOf(static_cast<int>(Bestiary::all().size())) + 1;      // behind the chief of the orcs: the swords
                m.awake = now.rests == 0;
                m.below = now.stage == Arena::Stage::Fight ? std::to_wstring(now.slain) + L" / " + std::to_wstring(now.all) : now.rests ? clockOf(now.rests) : std::wstring();
                Arena::Words words = Arena::onTheMap();
                m.title = std::move(words.title);
                m.says = std::move(words.says);
                m.more = std::move(words.more);
                add(std::move(m), static_cast<float>(Arena::kColumn) + 0.5f, static_cast<float>(Arena::kRow) + 0.5f);
            }
            // The merchant who goes from town to town: his wagon, behind the swords.
            if (const auto& row = Happenings::all()[static_cast<size_t>(Happenings::Which::Caravan)]; row && row->placed)
            {
                Mark m;
                m.face = portraitOf(static_cast<int>(Bestiary::all().size())) + 2;
                m.title = row->title;
                m.says = row->says;
                add(std::move(m), static_cast<float>(row->column) + 0.5f, static_cast<float>(row->row) + 0.5f);
            }
            for (const Returns::Lair& l : Returns::lairs())
            {
                if (l.placed)
                {
                    Mark m;
                    m.face = portraitOf(l.beast);
                    m.awake = l.back;
                    m.below = l.back ? std::wstring() : clockOf(l.minutes);
                    m.title = Bestiary::name(l.beast);
                    m.says = l.back ? std::wstring(Words::of(Word::LairHere)) : Words::with(Word::LairAway, span(l.minutes));
                    m.more = Words::with(Word::Slain, std::to_wstring(l.times));
                    add(std::move(m), static_cast<float>(l.mapColumn) + 0.5f, static_cast<float>(l.mapRow) + 0.5f);
                }
            }
        }

        void band(float x, float y, float w, float h, Color dark)
        {
            constexpr float kSoft = 26.0f;
            const Color none = dark & 0x00FFFFFFu;
            Draw::fill(x, y, w, h, dark);
            Draw::shade(x - kSoft, y, kSoft, h, none, dark, dark, none);
            Draw::shade(x + w, y, kSoft, h, dark, none, none, dark);
        }

        Color pale(Color color, float much) { return (color & 0x00FFFFFFu) | static_cast<Color>(std::lround(static_cast<float>(color >> 24) * much)) << 24; }

        void lay(Recording& to)
        {
            const float shown = g_sight.shown;
            nvrhi::ITexture* const faces = portraits();
            Draw::start(to);
            Draw::place(0.0f, 0.0f, g_unit);
            const auto one = [&](const Mark& m, bool over) {
                const float x = m.x / g_unit, y = m.y / g_unit, r = over ? kRadius + 3.0f : kRadius;
                const bool back = m.awake;
                Draw::disc(x + 2.0f, y + 4.0f, r + 5.0f, pale(0x59000000, shown));
                Draw::disc(x, y, r + 4.0f, pale(back ? 0xFF7A1712 : 0xFF2A2018, shown));
                Draw::disc(x, y, r + 1.5f, pale(back ? 0xFFE0A24E : 0xFF9A7B50, shown));
                Draw::disc(x, y, r - 1.0f, pale(back ? 0xFFF1E2BE : 0xFFCDBE9E, shown));
                const int at = m.face;
                if (faces && at >= 0 && kCell * static_cast<float>(at / kAcross + 1) <= static_cast<float>(faces->getDesc().height))
                {
                    const nvrhi::TextureDesc& d = faces->getDesc();
                    const float u = kCell * static_cast<float>(at % kAcross) / static_cast<float>(d.width), v = kCell * static_cast<float>(at / kAcross) / static_cast<float>(d.height);
                    const float half = 0.80f * r;
                    Draw::picture(faces, x - half, y - half, 2.0f * half, 2.0f * half, u, v, u + kCell / static_cast<float>(d.width), v + kCell / static_cast<float>(d.height),
                        pale(back ? 0xFFFFFFFF : 0x8CFFFFFF, shown));
                }
                if (!m.below.empty())
                {
                    const Style small{23.0f, 27.0f, pale(Ink::White, shown)};
                    const float w = Draw::wide(m.below, small);
                    band(x - 0.5f * w, y + r + 3.0f, w, kBand, pale(0xA0100C08, shown));
                    Draw::layer();
                    Draw::textCenter(m.below, x - 60.0f, y + r + 4.0f, 120.0f, small);
                }
            };
            for (int i = 0; i < static_cast<int>(g_marks.size()) && shown > 0.0f; ++i)
            {
                if (i != g_over)
                {
                    one(g_marks[static_cast<size_t>(i)], false);
                }
            }
            if (g_over >= 0)
            {
                const Mark& m = g_marks[static_cast<size_t>(g_over)];
                Draw::layer();
                if (shown > 0.0f)
                {
                    one(m, true);
                }
                const Style name{31.0f, 36.0f, Ink::Head, Letters::Face::Fancy}, says{24.0f, 29.0f, Ink::Soft};
                const float w = std::max({Draw::wide(m.title, name), Draw::wide(m.says, says), Draw::wide(m.more, says)}), h = name.line + (m.more.empty() ? 1.0f : 2.0f) * says.line + 8.0f;
                const float screen = static_cast<float>(Resolution::width()) / g_unit, right = m.x / g_unit + kRadius + 36.0f;
                const float x = right + w + 30.0f < screen ? right : m.x / g_unit - kRadius - 36.0f - w, y = m.y / g_unit - 0.5f * h;
                band(x, y, w, h, 0xC8100C08);
                Draw::layer();
                Draw::text(m.title, x, y + 3.0f, name);
                Draw::text(m.says, x, y + 5.0f + name.line, says.in(m.awake ? 0xFFE9B04A : Ink::White));
                Draw::text(m.more, x, y + 5.0f + name.line + says.line, says);
            }
            Draw::finish();
        }

        Recording g_drawn;
    }

    void onMap(float mapX, float mapY, float scale, float close, float pointerX, float pointerY)
    {
        const float gone = std::clamp((close - 0.55f) / 0.35f, 0.0f, 1.0f);
        g_sight = {mapX, mapY, scale, pointerX, pointerY, 1.0f - gone * gone * (3.0f - 2.0f * gone)};
        g_open = true;
    }

    void frame()
    {
        const DWORD now = GetTickCount();
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (!std::exchange(g_open, false) || !proxy)
        {
            if (g_asked && now - g_last > kLingers)
            {
                std::scoped_lock lock(DDrawRhi::Context::lock());
                give();
            }
            return;
        }
        g_last = now;
        g_unit = UiCanvas::placement().scale / 1.875f;
        look();
        if (g_marks.empty() || (g_sight.shown <= 0.0f && g_over < 0))
        {
            return;
        }
        Words::use(Language::ofOurs(Language::ofTheWords()));
        proxy->syncBatch();
        DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) {
            lay(g_drawn);
            Draw::play(g_drawn, target);
        });
    }
}
