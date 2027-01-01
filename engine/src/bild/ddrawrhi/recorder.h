#pragma once
#include <nvrhi/nvrhi.h>

// A film of the game in the picture's own size (3840x2160 on any screen), for whoever shows it: the guide's «record SECONDS [WHAT [RATE]]» ([Debug] Guide). The frames
// go out whole, as raw BGRA, through the pipe \\.\pipe\SacraAncaria; whoever reads it compresses them. Where the pointer was at each of them, and when, is in
// Capture\record.txt. Without that line nothing of this runs.
namespace DDrawRhi::Recorder
{
    enum class What { All, World, Words };          // everything on the screen; the world alone; the world and what is said in it
    void start(int seconds, What what, double rate);    // nothing while one still runs
    bool runs(What what);                           // from start() until the last frame is out
    void frame(nvrhi::ITexture* picture);           // each frame, finished. Context lock held.
    void world(nvrhi::ITexture* picture);           // the world alone, before the interface goes over it
}
