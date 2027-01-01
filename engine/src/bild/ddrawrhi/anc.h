#pragma once
#include "ddrawrhi/context.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// The files with the pictures of Ancaria's own screens, in the game folder's ancaria\ (home.anc: titolo.h, film.anc: apertura.h): made by
// Sacra Ancaria's menu tools, already in the formats the card reads. The many plates of bestiario.anc (ui/panels/codex.h) are JPEGs, put into one here.
namespace DDrawRhi::Anc
{
    struct Level
    {
        uint32_t width, height;
        size_t pitch, at;       // in the picture's data
    };

    struct Picture
    {
        nvrhi::Format format = nvrhi::Format::UNKNOWN;
        std::vector<Level> levels;
        std::vector<uint8_t> data;
    };

    // What the reading thread leaves.
    struct Reading
    {
        std::atomic<int> state{0};          // 0 reading, 1 done, -1 failed
        float units = 0.0f;                 // the file's own measure
        std::vector<Picture> pictures;      // as asked for
    };

    // `file` in the game folder's ancaria\, or what the environment variable `given` says (the benches').
    std::wstring path(const wchar_t* file, const wchar_t* given);
    // Starts to read the pictures called `names`, all of them needed. Of the first one only the levels a screen of `height` lines can show
    // (0: all). `who` names the reader in the log.
    std::shared_ptr<Reading> read(const char* who, const std::wstring& file, const std::vector<std::string>& names, uint32_t height);
    // Where in the file what is called so lies. False: it isn't there.
    struct Place
    {
        uint64_t offset = 0, bytes = 0;
    };
    bool find(const std::wstring& file, const char* name, Place& at);
    // A JPEG as the card's pixels, and as many smaller ones; `file` is empty afterwards. On a thread with COM.
    bool jpeg(std::vector<uint8_t>& file, uint32_t width, uint32_t height, uint32_t levels, Picture& to);
    // The picture as a texture; its memory is given back.
    nvrhi::TextureHandle upload(Context::Cmd* cmd, Picture& picture, const std::string& name);
}
