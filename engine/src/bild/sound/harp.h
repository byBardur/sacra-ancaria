#pragma once

// The harp of the jesters in the towns (ui/voices.h): one of our four tunes, ancaria\suono\arpa1.wav and so on (motore\arpa), or a song, the harp and his voice in
// one of ancaria\canti's MP3s (ia\bardo), on a sample of the game's sound library that is ours alone. As loud as the player has the effects; the game's music steps
// back while it is heard and comes back after it. The game's thread only.
namespace Harp
{
    constexpr double kBar = 1.5;                // seconds. Every tune: a bar before the first four, four more, and a chord that rings for three
    constexpr int kTunes = 4;                   // 1 merry, 2 dark, 3 bold, 4 sweet

    void play(int tune);                        // from its beginning; one that plays goes
    void sing(const wchar_t* file, double lasts);       // the same with a song, of so many seconds
    void heard(float volume, float pan);        // how it is heard from where the hero stands, in every frame: without a word for half a second it goes
    void stop();
    void onFrame();
}
