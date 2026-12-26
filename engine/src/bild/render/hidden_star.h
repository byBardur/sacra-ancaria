#pragma once

// The star that twinkles over what hides something (a well, a tree, a stone the hero can search): one second in eight. The game draws it ten of the
// screen's pixels to each side, whatever the screen: a good deal of 1024x768, a speck of a large monitor, and the hiding places went unnoticed.
// Here it is as large a part of the picture as it was, at any zoom at least as large as the game's.
namespace HiddenStar
{
    void install();

    // Before the world is drawn; `zoom`: the view's (2: from afar).
    void beginFrame(float zoom);
}
