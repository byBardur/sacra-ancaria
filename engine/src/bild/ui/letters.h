#pragma once
#include <nvrhi/nvrhi.h>

#include <cstdint>
#include <string>
#include <vector>

// Words of ours over the finished picture: in the game's own letters, warm white with a soft shadow around them and no box. Only with [DDraw] Backend=nvrhi.
namespace Letters
{
    struct Line
    {
        std::wstring text;
        float size = 1.0f, bright = 1.0f;       // of the picture's letters
    };
    struct Picture                              // premultiplied BGRA
    {
        int width = 0, height = 0, room = 0;    // so many pixels around the words are their shadow's
        std::vector<uint32_t> pixels;
    };

    std::wstring wide(const char* text);        // from UTF-8
    // One below the other, each in the middle. `size`: of the letters, pixels; `deep`: how dark their shadow is, more than 1 for small ones over anything.
    // `gold`: 0 as everywhere, 1 as warm as a candle.
    Picture picture(const std::vector<Line>& lines, float size, float deep = 1.0f, float gold = 0.0f);
    // The presenting thread's, DDrawRhi::Context lock held. The picture as a texture (null: there was none to be had), and a texture at that place of `target`.
    nvrhi::TextureHandle texture(const Picture& picture, const char* name);
    void quad(nvrhi::ITexture* target, nvrhi::ITexture* texture, float left, float top, float width, float height, float alpha);
}
