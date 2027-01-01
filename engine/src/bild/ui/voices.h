#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// [UI] Voices: what the people of the towns say (crowd.h). Now and then, over somebody's head near the hero, a line of what is on the mind of a baker, a guard or a
// child in the morning, in the rain, or when a hero rides by on such a beast; sometimes the one beside answers. One at a time, never a window, nothing to be
// done about it. The words, in the game's eleven languages, are in ancaria\frasi.txt (motore\folla, voci.py), each with whose and when it is.
// [Render] Songs: the jesters sing aloud, to their harp, of the kind of hero who stops beside them: ancaria\canti, its list canti.txt (ia\bardo).
namespace Voices
{
    struct Somebody
    {
        uint32_t who;               // of the crowd's people
        uint8_t trade, where;       // abitanti.dat's "VOC1"
        float x, y;                 // over its head, the frame's pixels
        float worldX, worldY;       // its feet
        bool clear;                 // of the picture's edges and the bar at its foot, for something to begin there
    };
    struct Sky
    {
        double seconds;
        float hour, rain, snow, fog;
        int day;
    };

    void read();                    // the words; any thread, once
    bool wanted();      // the setting; where Ancaria's people are always there they always talk, too
    bool on();
    bool sings();       // the jesters aloud; else their songs are read
    // Who could say something in this frame: stands or walks as ever, wholly to be seen. The game's render thread.
    void frame(const std::vector<Somebody>& there, const Sky& sky);
    // Somebody who is none of theirs calls something out, over that point of the frame: told every frame, goes before what they say.
    void call(const std::wstring& text, float x, float y, float alpha);
    // The names of everybody are shown in this frame (Alt): nothing that is said lies over them. The game's render thread.
    void names();
    bool pending();
    void drawRhi(nvrhi::ITexture* target);      // as Note's
}
