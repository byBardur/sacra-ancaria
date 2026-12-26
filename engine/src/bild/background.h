#pragma once

#include <new>
#include <system_error>
#include <thread>
#include <utility>

// Something done beside the game: a thread that nobody waits for. False when Windows gives no more of them, as in a process whose 2 GB are taken: std::thread
// throws then, and a game that ends for a clean-up, a picture or a list of games is worse than going without.
template <class... Work>
bool background(Work&&... work)
{
    try
    {
        std::thread(std::forward<Work>(work)...).detach();
        return true;
    }
    catch (const std::system_error&)
    {
    }
    catch (const std::bad_alloc&)
    {
    }
    return false;
}
