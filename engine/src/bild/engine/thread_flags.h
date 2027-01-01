#pragma once

// The bits with which the game's threads tell each other "run" and "I am over" (RE_NOTES.md "Thread flags").
namespace ThreadFlags
{
    // Before any hook: it rewrites the game's own instructions.
    void install();
}
