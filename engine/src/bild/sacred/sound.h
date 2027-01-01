#pragma once
#include "engine/sacred_addr.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>

// Sound: the sound system's lock.
namespace Sacred
{
    // A kernel mutex in a small wrapper: constructor ENG 0066F9C0 (CreateMutexA(nullptr, FALSE, nullptr)), close
    // 0066F9E0, lock 0066FA00 (WaitForSingleObject, INFINITE), unlock 0066FA10 (ReleaseMutex). The sound system
    // (one instance, made by ENG 006770E0) holds the only one at +0x60 and takes it in every call into its state,
    // among them the sound commands (ENG 0067A7A0) the object passes issue for each object, every frame.
    struct cMutex
    {
        HANDLE handle;
    };
    static_assert(sizeof(cMutex) == 4);

    // The sound system over Miles (mss32.dll): speech and effects, 28 channels at most, each with a 2D and, with a 3D provider, a 3D sample.
    // Its player (Addr::cMSS_play) leaves the channel's number, or -1 (sound off, no channel free, no such sound).
    struct cMSS
    {
        struct Channel
        {
            void* sample;               // HSAMPLE
            void* sample3D;             // H3DSAMPLE
            uint32_t sound;             // its slot in sound.pak
            uint8_t unknown0C[0x24];
        };

        uint8_t unknown000[0x50];
        void* driver;                   // HDIGDRIVER
        void* provider3D;               // HPROVIDER, once opened
        void* listener;                 // H3DPOBJECT
        uint8_t unknown05C[4];
        cMutex mutex;
        uint8_t unknown064[0x14];
        float effects;                  // the volume of everything it plays, 0..1
        float music;                    // ... of the music
        uint8_t in3D;                   // a 3D provider plays what has one channel
        uint8_t unknown081[0xF];
        Channel channel[28];

        // The one on which the narrator speaks, 0xFFFF: he is silent.
        uint16_t narrator() const { return *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(this) + 0xB7E0); }
    };
    static_assert(sizeof(cMSS::Channel) == 0x30 && offsetof(cMSS, driver) == 0x50 && offsetof(cMSS, mutex) == 0x60 && offsetof(cMSS, effects) == 0x78 && offsetof(cMSS, music) == 0x7C && offsetof(cMSS, in3D) == 0x80
        && offsetof(cMSS, channel) == 0x90);
}
