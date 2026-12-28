#pragma once

// [Debug] Guide=FILE, with MenuTour: the game played from outside without the mouse. What the lines of that file (in the game's folder) say is done
// one after the other, also those added while it plays; after each of them a picture of the screen (Capture\shotNNNN.png) and a line in the log.
//   go C R SEC        the hero goes to that tile of the map, sent again and again until it stands there or the seconds are over
//   portal C R SEC    ... until it is somewhere else
//   fight SEC         at the nearest enemy, until there is none or the seconds are over
//   click X Y SEC     a click at that place of the screen (0..1), then the seconds; right X Y SEC the other button, over X Y SEC only the cursor
//   wheel N SEC       so many notches closer (below 0: farther)
//   sky N SEC         [Render] SkyShade is that from here on
//   night N SEC       [Render] Night is that from here on
//   key VK SEC        a key, by its number; shift VK SEC with Shift held; down VK SEC ... up VK SEC: held between them (Alt: 18)
//   film PATH         one of the game's films, movie\act1.wmv, as between two acts: four seconds of it
//   whole PATH        the same, to its end
//   trace SEC         with [Debug] UiTrace: the next frame of the interface in the log, draw by draw
//   series N          so many frames in a row from here on, while the next lines go on: Capture\series.raw, the middle of the picture
//   stall MS SEC      a frame that takes so long, as when a place is read from the disk: once (SEC 0) or every so many seconds, until stall 0 0
//   ends 0|1 SEC      [Render] AnimationEnds is that from here on
//   wait SEC          nothing
//   quit              the tour is over
namespace TourGuide
{
    bool on();
    // Each frame of the menus (`world` false) and of the world. False: it is over.
    bool onFrame(bool world, double seconds);
}
