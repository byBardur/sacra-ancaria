#include "ui/page_kit.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/pagine.h"

#include <windows.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string_view>

namespace PageKit
{
    State kit;
}

namespace
{
    using PageKit::kit;

    std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
    nvrhi::TextureHandle g_pieces;
    ImGuiContext* g_fontOf = nullptr;

    // ImGui's context is made anew with the window: so is the font in it. The game's own, and Windows' letters for those it doesn't have.
    void needFont()
    {
        if (g_fontOf == ImGui::GetCurrentContext() && kit.font)
        {
            return;
        }
        g_fontOf = ImGui::GetCurrentContext();
        ImGuiIO& io = ImGui::GetIO();
        kit.font = GetFileAttributesW(L"font\\ANTQS__.TTF") != INVALID_FILE_ATTRIBUTES ? io.Fonts->AddFontFromFileTTF("font\\ANTQS__.TTF", 22.0f) : nullptr;
        if (!kit.font)
        {
            kit.font = io.Fonts->Fonts[0];
            return;
        }
        char windows[MAX_PATH] = {};
        GetWindowsDirectoryA(windows, MAX_PATH);
        const auto also = [&](std::initializer_list<const char*> names) {
            for (const char* name : names)
            {
                const std::string path = std::string(windows) + name;
                if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
                {
                    ImFontConfig config;
                    config.MergeMode = true;
                    io.Fonts->AddFontFromFileTTF(path.c_str(), 22.0f, &config);
                    break;
                }
            }
        };
        also({"\\Fonts\\pala.ttf", "\\Fonts\\georgia.ttf", "\\Fonts\\segoeui.ttf"});
        if (kit.japanese)    // 14 MB of the game's memory from the page's first opening on
        {
            also({"\\Fonts\\YuGothM.ttc", "\\Fonts\\meiryo.ttc", "\\Fonts\\msgothic.ttc"});
        }
    }

    // The pictures' file is read ahead, on a thread of its own.
    void readPieces()
    {
        if (!g_reading)
        {
            g_reading = DDrawRhi::Anc::read("Options page", DDrawRhi::Anc::path(L"pagine.anc", L"ANCARIA_PAGINE"), {"pezzi"}, 0);
        }
    }
}

namespace PageKit
{
    ImVec2 at(float x, float y) { return {kit.x + x * kit.scale, kit.y + y * kit.scale}; }
    ImU32 color(float r, float g, float b, float a)
    {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, std::clamp(a, 0.0f, 1.0f) * kit.alpha));
    }
    float wide(Piece p) { return kPieces[static_cast<int>(p)].w / kPieceScale; }
    float high(Piece p) { return kPieces[static_cast<int>(p)].h / kPieceScale; }

    // `partX`, `partY`: only so much of the piece, from its left or top end.
    void piece(Piece p, float x, float y, float w, float h, float light, bool flipX, bool flipY, float partX, float partY, float alpha)
    {
        const PieceAt& a = kPieces[static_cast<int>(p)];
        ImVec2 uv0(a.x / kPiecesWide, a.y / kPiecesHigh), uv1((a.x + a.w * partX) / kPiecesWide, (a.y + a.h * partY) / kPiecesHigh);
        if (flipX)
        {
            std::swap(uv0.x, uv1.x);
        }
        if (flipY)
        {
            std::swap(uv0.y, uv1.y);
        }
        const ImTextureRef texture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(g_pieces.Get())));
        kit.list->AddImage(texture, at(x, y), at(x + w, y + h), uv0, uv1, color(light, light, light, alpha));
    }
    void piece(Piece p, float x, float y, float light, bool flipX, bool flipY) { piece(p, x, y, wide(p), high(p), light, flipX, flipY); }

    // The piece over and over from x to `to`, the last one cut.
    void along(Piece p, float x, float to, float y, float light, bool flipY)
    {
        for (float w = wide(p); x < to - 0.01f; x += w)
        {
            const float part = std::min((to - x) / w, 1.0f);
            piece(p, x, y, w * part, high(p), light, false, flipY, part);
        }
    }

    void glow(float x, float y, float radius, float r, float g, float b, float a)
    {
        const PieceAt& p = kPieces[static_cast<int>(Piece::Glow)];
        const ImTextureRef texture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(g_pieces.Get())));
        kit.list->AddImage(texture, at(x - radius, y - radius), at(x + radius, y + radius), ImVec2(p.x / kPiecesWide, p.y / kPiecesHigh),
            ImVec2((p.x + p.w) / kPiecesWide, (p.y + p.h) / kPiecesHigh), color(r, g, b, a));
    }

    float textWide(const std::string& s, float size) { return kit.font->CalcTextSizeA(size * kit.scale, FLT_MAX, 0.0f, s.c_str()).x / kit.scale; }

    // `side`: 0 from x, 1 up to x, 0.5 around it; no wider than `room`.
    void write(const std::string& s, float x, float middle, float size, float warm, float side, float room, float alpha)
    {
        if (s.empty())
        {
            return;
        }
        float w = textWide(s, size);
        if (w > room)
        {
            size *= room / w;
            w = room;
        }
        const ImVec2 p = at(x - w * side, middle - size * 0.53f);
        const ImVec2 to(std::round(p.x), std::round(p.y));
        const float px = size * kit.scale;
        const float d = std::max(kit.scale * 0.9f, 1.0f);
        const ImU32 dark = color(0, 0, 0, 0.55f * alpha), softer = color(0, 0, 0, 0.28f * alpha);
        kit.list->AddText(kit.font, px, ImVec2(to.x + d * 1.8f, to.y + d * 1.9f), softer, s.c_str());
        kit.list->AddText(kit.font, px, ImVec2(to.x + d, to.y + d), dark, s.c_str());
        kit.list->AddText(kit.font, px, ImVec2(to.x - d * 0.5f, to.y), softer, s.c_str());
        kit.list->AddText(kit.font, px, to, color(0.955f + 0.045f * warm, 0.945f - 0.065f * warm, 0.915f - 0.315f * warm, alpha), s.c_str());
    }

    // What a line can end after: the words, and in Japanese every letter, but nothing that belongs to the one before it starts a line.
    std::vector<std::pair<bool, std::string>> words(const std::string& s)       // first: with a space before it
    {
        static constexpr std::string_view kStays = "、。，．・：；？！」』）ーっゃゅょぁぃぅぇぉッャュョァィゥェォ々", kOpens = "「『（";
        std::vector<std::pair<bool, std::string>> out;
        bool space = false, ended = false, opened = false;
        for (size_t i = 0; i < s.size();)
        {
            const uint8_t c = static_cast<uint8_t>(s[i]);
            const std::string_view letter = std::string_view(s).substr(i, c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4);
            i += letter.size();
            if (c == ' ')
            {
                space = true;
                continue;
            }
            const bool wide = letter.size() == 3 && c >= 0xE3;      // U+3000 and after
            if (out.empty() || space || (!opened && (ended || wide) && !(wide && kStays.find(letter) != std::string_view::npos)))
            {
                out.emplace_back(space && !out.empty(), letter);
            }
            else
            {
                out.back().second += letter;
            }
            opened = wide && kOpens.find(letter) != std::string_view::npos;
            ended = wide && !opened;
            space = false;
        }
        return out;
    }

    bool over(float x, float y, float w, float h) { return kit.mouse.x >= x && kit.mouse.x < x + w && kit.mouse.y >= y && kit.mouse.y < y + h; }

    float warmth(int id, bool hot)
    {
        float& v = kit.warm[static_cast<size_t>(id)];
        v += ((hot ? 1.0f : 0.0f) - v) * (1.0f - std::exp(-kit.step * (hot ? 16.0f : 7.0f)));
        return v;
    }

    float frame(float x, float y, float w, float h, const std::string& title)
    {
        const ImVec2 a = at(x + 13, y + 13), b = at(x + w - 13, y + h - 13);
        kit.list->AddRectFilledMultiColor(a, b, color(0.005f, 0.012f, 0.012f, 0.62f), color(0.005f, 0.012f, 0.012f, 0.62f), color(0, 0.004f, 0.004f, 0.76f), color(0, 0.004f, 0.004f, 0.76f));
        kit.list->AddRect(a, b, color(0.36f, 0.24f, 0.21f, 0.85f), 0.0f, 0, std::max(1.0f, 0.8f * kit.scale));
        const float c = wide(Piece::Corner), half = x + w * 0.5f;
        along(Piece::Edge, x + c - 4, x + w - c + 4, y + 3);
        along(Piece::Edge, x + c - 4, x + w - c + 4, y + h - 3 - high(Piece::Edge), 1.0f, true);
        for (float t = y + c - 4, step = high(Piece::Side), end = y + h - c + 4; t < end - 0.01f; t += step)
        {
            const float part = std::min((end - t) / step, 1.0f);
            piece(Piece::Side, x + 3, t, wide(Piece::Side), step * part, 1.0f, false, false, 1.0f, part);
            piece(Piece::Side, x + w - 3 - wide(Piece::Side), t, wide(Piece::Side), step * part, 1.0f, true, false, 1.0f, part);
        }
        piece(Piece::Corner, x, y);
        piece(Piece::Corner, x + w - c, y, 1.0f, true);
        piece(Piece::Corner, x, y + h - c, 1.0f, false, true);
        piece(Piece::Corner, x + w - c, y + h - c, 1.0f, true, true);
        const float crown = wide(Piece::Crown), up = high(Piece::Crown) - 6.0f;
        piece(Piece::Crown, half - crown, y - 3 - up);
        piece(Piece::Crown, half, y - 3 - up, 1.0f, true);
        piece(Piece::Crown, half - crown, y + h - 5 - high(Piece::Crown) + up, 1.0f, false, true);
        piece(Piece::Crown, half, y + h - 5 - high(Piece::Crown) + up, 1.0f, true, true);
        if (title.empty())
        {
            return y + kHead;
        }
        const float bar = std::max(textWide(title, kTitle) + 44.0f, 176.0f), end = wide(Piece::TitleLeft);
        const float t = y + 1.0f;
        piece(Piece::TitleLeft, half - bar * 0.5f, t);
        along(Piece::TitleMiddle, half - bar * 0.5f + end, half + bar * 0.5f - end, t);
        piece(Piece::TitleRight, half + bar * 0.5f - end, t);
        write(title, half, t + 10.4f, kTitle, 0.0f, 0.5f, bar - 20.0f);
        return y + kHead;
    }

    float box(float x, float y, int rows, const std::string& title) { return frame(x, y, kBox, kHead + kRow * static_cast<float>(rows) + kFoot, title); }

    void orb(Piece p, float cx, float cy, float warm, float alpha)
    {
        piece(p, cx - kOrb * 0.5f, cy - kOrb * 0.5f, kOrb, kOrb, 0.90f + 0.10f * warm, false, false, 1.0f, 1.0f, alpha);
        if (warm > 0.01f)
        {
            glow(cx, cy, 17.0f, 0.62f, 0.80f, 1.0f, 0.26f * warm);
        }
    }

    bool button(int id, float cx, float cy, float w, const std::string& name, bool can, bool lit)
    {
        const bool hot = can && kit.drag < 0 && over(cx - w * 0.5f, cy - 17, w, 34);
        const float warm = warmth(id, hot || lit), light = (can ? 0.88f : 0.62f) + 0.12f * warm, y = cy - 16.6f, x = cx - w * 0.5f;
        const float l = wide(Piece::PlateLeft), r = wide(Piece::PlateRight);
        along(Piece::PlateMiddle, x + l, x + w - r + 2.0f, y, light);
        piece(Piece::PlateLeft, x, y, light);
        piece(Piece::PlateRight, x + w - r + 2.0f, y, light);
        glow(x + 8.4f, cy, 15.0f, 0.62f, 0.80f, 1.0f, 0.42f * warm);
        glow(x + w - 9.8f, cy, 15.0f, 0.62f, 0.80f, 1.0f, 0.42f * warm);
        write(name, cx, cy, kLabel, warm, 0.5f, w - 52, can ? 1.0f : 0.4f);
        kit.hits += hot && kit.click;
        return hot && kit.click;
    }

    // `s` word by word into `room`, from the middle of its first line down; the last line's middle comes back.
    float paragraph(const std::string& s, float x, float y, float room, float warm, float alpha)
    {
        std::vector<std::string> lines(1);
        for (const auto& [space, word] : words(s))
        {
            if (!lines.back().empty() && textWide(lines.back() + (space ? " " : "") + word, kTip) > room)
            {
                lines.emplace_back();
            }
            lines.back() += (space && !lines.back().empty() ? " " : "") + word;
        }
        for (const std::string& line : lines)
        {
            write(line, x, y, kTip, warm, 0.0f, room, alpha);
            y += kTip * 1.12f;
        }
        return y - kTip * 1.12f;
    }
}

bool PageKit::available()
{
    if (!DDrawRhi::Pagine::available())
    {
        return false;
    }
    readPieces();
    return g_reading->state >= 0;
}

void PageKit::open(bool japanese)
{
    kit.japanese = japanese;
    kit.warm.fill(0.0f);
    kit.drag = -1;
    kit.clicks = kit.hits = 0;
    kit.alpha = 0.0f;
    kit.first = true;
}

int PageKit::begin()
{
    readPieces();
    if (!g_pieces && g_reading->state > 0 && !g_reading->pictures.empty())
    {
        g_pieces = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), g_reading->pictures[0], "options pieces");
    }
    if (!g_pieces)
    {
        return g_reading->state < 0 ? -1 : 0;
    }
    needFont();
    const ImGuiIO& io = ImGui::GetIO();
    kit.list = ImGui::GetBackgroundDrawList();
    kit.step = std::clamp(io.DeltaTime, 0.0f, 0.05f);
    kit.scale = std::min(io.DisplaySize.x / 1024.0f, io.DisplaySize.y / 768.0f);
    kit.x = std::floor((io.DisplaySize.x - 1024.0f * kit.scale) * 0.5f);
    kit.y = std::floor((io.DisplaySize.y - 768.0f * kit.scale) * 0.5f);
    kit.alpha = kit.first ? 0.0f : std::min(kit.alpha + kit.step / 0.22f, 1.0f);
    kit.first = false;
    kit.mouse = ImGui::IsMousePosValid() ? ImVec2((io.MousePos.x - kit.x) / kit.scale, (io.MousePos.y - kit.y) / kit.scale) : ImVec2(-1e6f, -1e6f);
    kit.click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    kit.down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    kit.clicks += kit.click;
    kit.wheel = io.MouseWheel > 0.0f ? 1 : io.MouseWheel < 0.0f ? -1 : 0;
    if (!kit.down)
    {
        kit.drag = -1;
    }
    return 1;
}
