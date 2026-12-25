#pragma once
#include <string>

struct IDirect3DDevice7;

// Ancaria's films (ancaria\film\NAME.mp4: H.264, up to 3840x2160 at 60 pictures a second, made from the game's own), decoded by the card's
// video unit and never out of its memory: Media Foundation's Media Engine writes them, on a Direct3D 11 device of the same card, into textures
// of this renderer. game/movie.cpp shows them in the place of movie\NAME.wmv. One film at a time, all calls from one thread.
namespace Film
{
    // The file for one of the game's films, by its path ("movie\\Intro.wmv"): absolute, empty if there is none.
    std::wstring remade(const std::string& path);
    // Whether there is any.
    bool any();

    // Opens `file` and lets it run, with its sound. False: not with this renderer, this Windows or this card (which must decode pictures that
    // large by itself).
    bool open(const std::wstring& file);
    // The picture due now over the whole render target of `device` (the renderer's own, not the proxy), as large as it fits, black around it.
    // False: there is none yet.
    bool draw(IDirect3DDevice7* device);
    bool finished();        // at its end, or broken
    bool broken();          // it stopped before its end: this card, or the memory that is left, doesn't do for it
    int pictures();         // new ones drawn until now
    double position();      // seconds, as its sound goes
    // Gives everything back; the log says how it went.
    void close();
}
