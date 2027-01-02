#pragma once
#include <string>

// [Debug] in SacredBild.ini (read by config.cpp): diagnostics.
namespace Config
{
    struct Debug
    {
        bool d3dStats = false;         // per-second D3D7 call counts in the log
        bool passes = false;           // with D3DStats: what each of the light's passes costs the graphics card, in the log every five seconds; they run one at a time then
        bool profiler = false;         // sample the render thread, dump hot spots on exit
        int profilerIntervalUs = 500;
        bool profilerWorldOnly = false;     // drop the samples from before the world was drawn (start-up, loading)
        int menuTour = 0;              // seconds of each of the start menu's screens, shown one after the other (MenuTour); 0 = off
        int tourLoad = 0;              // after the tour the first savegame is loaded and the world shown for so many seconds; 0 = not
        std::string tourClicks;        // after the tour these places of the start menu are clicked instead, "0.5,0.38,2;...": places on the screen (0..1), seconds before each
        int eat = 0, eatAt = 0;        // MB of the address space taken away from the game when the tour enters the world, and how far into the largest free block
        int slow = 1;                  // the light's passes drawn so many times over: a graphics card so much slower
        int lose = 0;                  // the tour's world: after so many seconds the graphics card gives the device up; 0 = not
        int ringMb = 32;               // the memory vertices go to the card through
        int splitKb = 16384, splitCopies = 512;     // a list is cut in two past so much to load
        int memoryTrace = 0;           // seconds from then on in which the memory is logged ten times a second
        bool twice = false;            // and loaded once more from the world, before anything is shown or recorded (a copy with its hero moved)
        int windows = 0;               // the tour's world: the game's own windows (inventory, log book, map ...) one after the other, so many seconds each
        int pictures = 0;              // the tour's world: a picture every so many seconds from then on, and nothing after it
        int zooms = 0;                 // and with 1 each of them three times: from the farthest zoom, from the closest, from between
        int closer = 0;                // the tour's world: so many notches of the wheel closer, once it is shown
        std::string walk;              // the tour's world: where the hero is sent, "0.64,0.63,5;0.5,0.62,4": places on the screen (0..1) and seconds (below 0: only the cursor goes there, for a picture; "0.6,0.5,2r": the right button, a combat art; "-1,0,...": at the nearest enemy)
        std::string guide;             // instead of the tour's own ways: what this file says, line by line, is played (render/tour_guide.h)
        int frames = 0;                // the tour's world: that many frames in a row recorded while it zooms and while the hero walks (Screenshot::series)
        int rain = -1;                 // the rain the light shows, 0..100, whatever the game's weather; -1 = that. Only for looking at it
        int storm = 0;                 // lightning every so many seconds, whatever the weather; 0 = when the rain has it
        float hour = -1.0f;            // the hour the light shows (22.3), whatever the game's clock says; -1 = the clock's. Only for looking at it
        float hourRuns = 0.0f;         // ... and goes on from there, so many times as fast as the clock does; 0 = it stands still
        int day = -1;                  // the day it shows (the snow, the lit windows), counted from the first of a new game; -1 = the clock's. Only for looking at it
        int awake = 0;                 // of a hundred houses so many are lit in the evening (1000: all, all night); 0 = the usual share. Only for looking at it
        bool grannyLock = true;        // 0: the door of Granny's functions as the game has it, where two threads can lock each other out (GrannyLock)
        int look = 0;                  // instead of the lit world what the light reads of it (Luce::look): 3 height over the ground, 4 row, 6 kind and glass
        int aura = 0;                  // the hero shows a resistance to blows (1), fire (2), magic (4), poison (8), whatever is worn. Only for looking at it
        int silent = 0;                // 1: not a sound of the game's or the films': tests at night; more: so many thousandths of the volume (diag/silence.h)
        int recordSound = 0;           // DSOAL plays into a file, told by ancaria\suono\prova.ini, whatever [Sound] Space says (sound/space.h); 2: without the music
        // Voices: so many seconds from one line of the people's to the next, instead of as many as [UI] Voices takes; 0: as ever.
        float voices = 0.0f;
        int voicesIn = -1;             // ... and in which language, in the order of Language::ofOurs, whatever the game's is; -1 = that
        int fish = 0;                  // 1: what is in the water bites after two seconds, and the hero has a rod; 2 and on: it is always that of Things::Kind; 90: he has one of each (game/fishing.h)
        int steeds = 0;                // so many times as fast a mount learns (game/steeds.h)
        int chest = 0;                 // 1: what lies in any container goes once through the bytes the shared chest keeps, and the log tells if it is still the same; 2: and how each byte fared (game/shared_chest.h)
        int bags = 0;                  // 1 to 5: the hero has a pair of saddlebags of that grade; 6: one of each (game/saddlebags.h)
        int sheets = 0;                // these drawings of buried chests lie beside the map without the hero having found them, a bit for each (game/treasures.h); below 0: everybody he beats has one
        int known = 0;                  // the book of a seasoned hero: every creature slain up to so many times (pictures and films)
        int lightBlink = 0;            // the light goes off and on by itself, as by its key, every so many ms
        int weatherRound = 0;          // the weather goes on to the next by itself, as by its key with Shift, every so many seconds
        int fright = 0;                // [Render] Crowd runs from the hero as from a monster: 1 whenever it is near, more: so many seconds of every minute
        int caravan = 0;               // [Render] Caravan: he is there all the time, at this place of game/caravan_places.inc, 1 the first
        float returns = 0.0f;          // [Render] Returns: so many minutes instead of ninety; 0: ninety
        int invasion = 0;              // [Render] Invasions: 1: at once, in the town nearest to the hero, once in every run of the game; more: after so many seconds
        bool choose = false;            // what Ancaria adds goes by the ini in Sacra Ancaria and in Vanilla, too, where the player has no say (GameFiles::adds)
        int guardsTime = 0;            // [Render] Guards: so many of the game's minutes until somebody new comes instead of 240; 0: 240
        bool invasionWhole = false;    // [Render] Invasions: nothing hurts the hero, to look at the others
        int invasionOrcs = 0;          // ... so many orcs instead of a hundred; 0: a hundred
        int invasionTime = 0;          // ... and so many of the game's minutes for the fight instead of 240; 0: 240
        int arena = 0;                 // [Render] Arena: the number of the challenge whatever was won, and no waiting for the next; -1: only that; 0: as it is
        int arenaTime = 0;             // ... and so many seconds for it instead of 600
        bool feet = false;             // [Debug] Feet: where everybody is and where its feet are, frame by frame, in Capture\feet.bin (footprints.cpp)
        int arenaFalls = 0;            // ... and each of its fighters falls by itself so many seconds after it came; 0: none does
        int arenaHealth = 100;         // ... and its fighters come from so many hundredths of their health: 5 is a hero who strikes twenty times as hard
        int driverFalls = 0;           // the graphics driver falls as the card is first used, unless that happens carefully: 1 from step 1 on, 2 from step 2 on
        bool gentleStart = false;      // the lit world starts with few frames a second after a pause, as with [DDraw] Careful
        int groundTrouble = 0;         // trouble for the ground on purpose, by bits: 1 odd states at its draws, 2 no buffers, 4 textures not to be had, 8 draws refused
        bool original = false;         // the game as it was, for a film's "before": none of Ancaria's pictures, its light and what it adds
        int fakePad = 0;               // a make-believe pad: 1 its left stick never rests in its middle, 2 a button of it is held as well, 3 it also moves
        bool noPointer = false;        // what Windows is given as the pointer is not shown, as where another program hides it
        int ways = 0;                  // the tour's home and world: the window goes through its ways (WindowMode), so many seconds each; 0 = not
        std::string film;              // "movie\\Intro.wmv": played in the place of the first film of the start
        bool uiTrace = false;          // Scroll Lock logs one UI frame's draws with their frames and callers
        // Minidump next to the exe when the game crashes: 0 = off, 1 = stacks and the memory they point to, 2 = all memory.
        int crashDump = 1;
        // Movies always through the fallback (DirectShow into a system memory surface) instead of Media Foundation.
        bool movieFallback = false;
        int filmBreak = 0;                  // Ancaria's films break at that second
        // Compare Granny's CPU skinning with per-vertex weights (groundwork for skinning on the GPU).
        bool skinCheck = false;
        // With [Render] AnimationThreads: every 2 s the controls are sampled on one thread and on the threads from the
        // same state and the results compared; a difference keeps the walk on one thread.
        bool animationCheck = false;
        // Backend=nvrhi: the API's validation (D3D12 debug layer, Vulkan's VK_LAYER_KHRONOS_validation) and NVRHI's; slow. 2: D3D12's
        // on the card as well (every descriptor and state as it draws), many times slower.
        int rhiValidation = 0;
        bool rhiDred = false;       // [Debug] RhiDred: D3D12 breadcrumbs and page faults in the log when the GPU device is removed
    };
    inline Debug debug;
}
