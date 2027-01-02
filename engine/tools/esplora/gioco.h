// A stand-in for the parts of Sacred that SacredBild's world drawing hangs on: the world view with its row walk and draw
// lists, the light object, the clock, the texture manager, the render flags. They are filled from the game's own map files
// (dati.h) the way the notes in docs/RE_NOTES.md and render/world_light.cpp describe the exe's, so that GroundMesh,
// WorldStatics, FrameHooks and WorldLight run here as they do in the game: the same code, hooked onto these functions.
#pragma once
#include "sacred/world.h"

#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Gioco
{
    // An entry of a draw list, as the game's (24 bytes).
    struct Entry
    {
        uint32_t kind, id;
        float x, y;
        int32_t ix, iy;
    };
    static_assert(sizeof(Entry) == 24);

    struct Settings
    {
        double x = 0, y = 0;        // the camera, in the world's pixels
        float zoom = 1.0f;          // the game's: 0.5 the closest .. 2
        float hour = 12.5f;
        double seconds = 0.0;       // what the game's timer shows: flames and water move with it
        float rain = 0.0f, fog = 0.0f, snow = 0.0f;     // the weather, 1 the game's strongest
        bool dungeon = false;       // forced; else as the sector says
        bool original = false;      // the game's own textures
        int floor = 0;              // the house in the middle of the view: 0 closed, as from outside; 1.. open on that storey
        int house = -1;             // ... this one instead: its anchor cell, column << 16 | row
        bool groundOnly = false;    // only the ground and what is laid flat on it (motore/luce/terra_rilievo.py)
        int day = 0;                // of the game's calendar, from the first of a new game
        int width = 2560, height = 1440;
        bool installed = false;     // the sheets in the size and format of the remaster installed in the game (twice, 32 bit)
        std::vector<std::array<int, 3>> tableLights;    // more lights in the game's table: x, y from the hero, radius (0: the hero's)
        bool alone = false;         // no tiles beside the walk (render/far_tiles.h), as before 27/12/2026: --vicini
        bool heroWaits = false;     // the hero's light stays where it is while the view walks some steps (160 pixels): --lume-fermo
        bool heroDark = false;      // the hero has no light: --senza-lume (to compare a closed house with the open one)
        bool heroOnCard = false;    // the hero skinned by bones on the graphics card, as SacredBild draws the game's characters
        bool heroDances = false;    // ... by bones that move: --eroe-balla
        int trails = 0;             // ... and with a fifth number what swings leaves its arc in the air
        int blades[4] = {};         // what shines along the weapons, one after the other: --lame=1,2,3,4
        double heroMoment = 0.0;    // ... where in the dance, in seconds
        bool heroUnknown = false;   // ... and nobody says that it is the one of the last frame
        uint32_t heroType = 0;      // what it is (Items.pak, Creature.pak): --eroe-tipo
        std::string sign;           // the game's sign over the hero's head, a picture of texture.pak: --segno=NPC_DIALOG_01.TGA
        bool signDark = false;      // ... of somebody who has nothing now: --segno-spento
        int budgetMB = 0;           // the texture manager's budget, counted as the game does; 0: nothing is let go
        int names = 0;              // over the world, as with Alt: so many
        bool namesLit = false;      // ... drawn with the world, under its light, as they were
    };
    extern Settings settings;

    struct Counts
    {
        uint32_t rows = 0, tiles = 0, sprites = 0, miniatures = 0, shadows = 0, models = 0, water = 0, liquid = 0, waterFlushes = 0, missing = 0, beside = 0;
    };
    extern Counts counts;

    // Everything below needs dati.h's files open and the settings of SacredBild made.
    // The addresses SacredBild looks for in the exe: these functions instead; then its own install functions.
    void connect();
    // The device exists (the proxy handed to the game); textures come from `ddraw`.
    void deviceReady(IDirectDraw7* ddraw, IDirect3DDevice7* device);
    // One frame as the game makes it, up to the interface: Z cleared, the world view, SMAA.
    void frame();
    // Textures still on their way that the last frame wanted.
    void finishTextures();
    // The textures the game would hold now: how many, their bytes by the manager's count, how many wait for their pixels, how many
    // were made and let go since the start.
    struct Sheets { uint32_t alive = 0, waiting = 0, made = 0, dropped = 0; uint64_t bytes = 0; };
    Sheets sheets();
    // Every texture is made anew (the game's own or Ancaria's).
    void dropTextures();

    void toWorld(double gx, double gy, double& x, double& y);
    void toTile(double x, double y, double& gx, double& gy);

    // For the connecting files (statici.cpp, fotogramma.cpp, luce_mondo.cpp).
    uint8_t* view();
    uint8_t* lightObject();
    uint8_t* timer();
    void setRenderFlag(uint32_t flag, bool on);
    void addLight(int32_t x, int32_t y, int32_t radius);        // the world's pixels
    uint32_t lightColor();                                       // the ground's by the game's own night
    uint8_t* item(uint32_t type);                               // a descriptor with its texture's handle, null: none
    IDirect3DDevice7* device();

    namespace Statics
    {
        void connect();
        void resize();
        // As objects2 and the first object pass draw one entry; `liquid`: that pass.
        void sprite(const Entry& entry, bool liquid);
        void miniature(const Entry& entry, bool liquid);
        void shadow(const Entry& entry);
        void water();
    }
    // A character in the middle of the view (eroe.cpp), from a file of motore\esplora\esporta_eroe.py.
    namespace Hero
    {
        bool load(const std::string& path);
        bool there();
        // For a film, a file of motore\esplora\film: for each picture the footprints left since the one before (u32, 8 floats each: Footprints::add)
        // and every part's vertices, as load() has them. After the last one it stays as it is.
        bool moves(const std::string& path);
        void step();
        void draw(const Entry& entry);
        void sign(IDirect3DDevice7* device);                        // --segno
        void model(IDirectDraw7* ddraw, IDirect3DDevice7* device);  // what the game's cObject3D::drawModel does
    }
    // The names over the world (nomi.cpp).
    namespace Names
    {
        void connect(IDirectDraw7* ddraw);
        void draw();
    }
    namespace Frame
    {
        void connect();
        bool worldDrawn();      // ... since the last call
        void smooth();          // its antialiasing, where a filter hasn't asked for it already
    }
    namespace Light
    {
        void connect();         // after WorldLight::install
        void tell(FILE* out, int frame);        // the lamps of the last frame, a line each
        // The weather of the last frame, a line: the second, the hour; rain, fog, flakes, the snow that lies, how wet it is, the wind, lightning; what
        // the drops and the flakes were moved by (Luce::View's slips and drift).
        void sky(FILE* out, double seconds);
    }
}
