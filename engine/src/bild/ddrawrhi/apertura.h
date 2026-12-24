#pragma once
#include "ddrawrhi/context.h"

#include <cstdint>

struct IDirect3DDevice7;

// The two logos Sacred opens with (movie\ASCARON.WMV and OEM.WMV: 640 pixels wide, 25 frames a second), drawn instead of played: the same scenes
// at the same moments, so that the films' own sound goes with them, but made for every frame at the screen's resolution and rate and as wide as
// it is. game/movie.cpp plays the film and shows this in place of its pictures. The logos are in ancaria\film.anc (made by menu\film\impacchetta_film.py);
// without it, or without Direct3D 12, the films stay. All calls with the Context lock held, but for prepare, available, coming and ready.
namespace DDrawRhi::Apertura
{
    enum class Logo { None, Ascaron, Nvidia };

    // The logo of a film, by its file's name.
    Logo which(const char* path);
    double length(Logo logo);

    // Whether the pictures' file is there and this device can draw them.
    bool available();
    // Starts to read them; any thread.
    void prepare();
    bool coming();      // still being read
    bool ready();       // read

    // The logo for a target of `width` x `height`, `seconds` after its film's start; null without its pictures.
    nvrhi::ITexture* render(Context::Cmd* cmd, uint32_t width, uint32_t height, Logo logo, double seconds);
    // The same drawn over the whole render target of `device` (one of this backend's). False: not drawn.
    bool draw(IDirect3DDevice7* device, Logo logo, double seconds);
    // Gives back the video memory.
    void release();

    // [Debug]: the GPU milliseconds of the last picture known, when `on`.
    void measure(bool on);
    float milliseconds();
}
