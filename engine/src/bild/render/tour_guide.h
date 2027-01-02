#pragma once

// [Debug] Guide=FILE, with MenuTour: the game played from outside without the mouse. What the lines of that file (in the game's folder) say is done
// one after the other, also those added while it plays; after each of them a picture of the screen (Capture\shotNNNN.png) and a line in the log.
//   go C R SEC        the hero goes to that tile of the map, sent again and again until it stands there or the seconds are over
//   path SEC C R C R ...   from one tile to the next without standing still, until the last or the seconds are over
//   portal C R SEC    ... until it is somewhere else
//   fight SEC         at the nearest enemy, until there is none or the seconds are over
//   click X Y SEC     a click at that place of the screen (0..1), then the seconds; right X Y SEC the other button, double X Y SEC twice, over X Y SEC only the cursor
//   wheel N SEC       so many notches closer (below 0: farther)
//   sky N SEC         [Render] SkyShade is that from here on
//   night N SEC       [Render] Night is that from here on
//   lamps N SEC       [Render] Lamps is that from here on
//   figurelight N SEC [Render] FigureLight is that from here on
//   look N SEC        [Debug] Look is that from here on: what the light reads, in place of the picture; 0: the picture again
//   key VK SEC        a key, by its number; shift VK SEC with Shift held; down VK SEC ... up VK SEC: held between them (Alt: 18)
//   film PATH         one of the game's films, movie\act1.wmv, as between two acts: four seconds of it
//   whole PATH        the same, to its end
//   trace SEC         with [Debug] UiTrace: the next frame of the interface in the log, draw by draw
//   series N SEC X Y  so many frames in a row from here on, while the next lines go on: Capture\series.raw, the middle of the picture, or what lies
//                     near (X, Y) in it (0..1)
//   places N SEC      the same without pictures, at the game's own pace: where the view and the hero are in each, Capture\series.txt
//   stall MS SEC      a frame that takes so long, as when a place is read from the disk: once (SEC 0) or every so many seconds, until stall 0 0
//   lose              the graphics card gives the device up, as [Debug] Lose does in the tour without a guide
//   ends 0|1 SEC      [Render] AnimationEnds is that from here on
//   idlers 0|1 SEC    [Render] Idlers is that from here on
//   hero 0|1 SEC      the hero, with mount and light, is left out of the picture from here on, or no more
//   quake N SEC       the earth quakes so hard, 1 to 100 (a meteor's is 30), and the view trembles
//   shake 0|1 SEC     [Camera] Shake is that from here on
//   script HEX...     a line of the game's scripts, byte by byte, given to its interpreter (game/script.h)
//   fallen SEC        until the hero has no health left, or the seconds are over
//   glide X Y SEC     the pointer goes there as a hand takes it; grab, drop: the button goes down, or up, where it is
//   record SEC [all|world|words [RATE]]   a film of so many seconds, whole frames through a pipe (ddrawrhi/recorder.h), while the next lines go on
//   pan X Y SEC       the view goes that far from the hero, in the world's pixels, softly; pan 0 0 SEC: back
//   zoom Z SEC        the zoom goes there within that time, softly (0.5 the closest)
//   drift X Y SEC, near Z SEC   as pan and zoom, while the next lines go on
//   hour H SEC        [Debug] Hour is that from here on; hour H RUNS SEC: and HourRuns
//   day A B SEC       the hour of the light goes from A to B (above 24: past midnight) within that time, softly
//   weather N SEC     the weather is that from here on (render/weather.h: 0 the game's, 1 snow, 2 rain, 3 thunder, 4 blizzard, 5 fog, 6 clear)
//   wait SEC          nothing
//   quit              the tour is over
namespace TourGuide
{
    bool on();
    bool pointer(long& x, long& y);     // where it last sent the pointer, in the picture; false: nowhere yet
    // Each frame of the menus (`world` false) and of the world. False: it is over.
    bool onFrame(bool world, double seconds);
}
