#pragma once

struct IUnknown;

// What only NVIDIA's own library (nvapi.dll, a part of its driver) can say or do, for a card that has given up once ([DDraw] Careful).
namespace Rhi::Nvidia
{
    // The card keeps its full clocks as long as `device` lives, however little it has to do. The stops players told of came half a second
    // after the world was back from a film, the map or another window: when the card had gone from rest to full power. No setting of the PC changes.
    void stayAwake(IUnknown* device);

    // Logs the card's power state (P0 the highest, P8 at rest) whenever it is another one, from a thread of its own.
    void watchPower();
}
