#pragma once
#include <cstdint>

struct IDirect3DDevice7;
struct IDirectDrawSurface7;
namespace DDrawRhi::Luce { struct View; }
namespace DDrawRhi::AncariaPack { struct Drawing; }
namespace Sacred
{
    struct cWorldView;
    struct RowPos;
}

// [Render] Luce: the game's world handed to Ancaria's light (ddrawrhi/luce.h). While a frame is drawn for it, SacredBild's
// own drawing of the ground, the static objects and the water (ground_mesh, world_statics) leaves the game's vertex light
// out and says of every quad what it is and where it stands; this module finds the rest of what the light is made of:
// the row of the ground under every entry of the draw lists, the hour, the lamps, the hero's light, the spells', the roots of
// the trees, the ground under the models. It only reads the game's state and only acts at SacredBild's own hooks: nothing
// of the game's logic changes, and with the setting off nothing here runs.
namespace WorldLight
{
    // What a quad of the world is (the kinds of ddrawrhi/shaders/ff.hlsl); Lava: also flames. HouseShines: a piece of a building
    // whose relief tells its own light (Drawing::Shines) instead of its window glass. Room: the floor of a room the hero
    // is in. Inside is added to Object, House or HouseShines: a wall of such a room, or what stands in it.
    enum class Kind : uint32_t { Object = 1, House = 2, Water = 3, Flat = 4, Lava = 5, HouseShines = 6, Deck = 7, Room = 8, Inside = 9, Cliff = 12 };

    // Where the last lit frame looks: the middle of the view in the world's pixels, and its zoom. False: no such frame.
    bool middle(double& x, double& y, double& zoom);
    // ... and its upper left corner, exactly: over `zoom` it lies on whole pixels of the screen unless the zoom has just changed.
    bool corner(double& x, double& y, double& zoom);

    // The game's camera on its models in this frame: x and y of a point, in the frame's pixels, are these times (x, y, z, 1). Null: no lit frame, or not known.
    const float (*camera(IDirect3DDevice7* device))[4];

    // For tests, the last lit frame's walk ([Render] SmoothWalk): where the game's camera and whom it follows stand, where both are drawn
    // (the world's pixels), the frame's time and that of the walks (seconds).
    struct Stroll
    {
        double cameraX = 0.0, cameraY = 0.0, shownX = 0.0, shownY = 0.0, heroX = 0.0, heroY = 0.0, drawnX = 0.0, drawnY = 0.0, now = 0.0, walked = 0.0;
    };
    const Stroll& stroll();

    // For test pictures (tools/esplora): flames, water and fireflies stand at that second instead of running.
    void holdClock(double seconds);
    // ... and the world is that wet (0..1) whatever the weather; less than 0: as the rain makes it.
    void holdWet(double wet);

    // ... and it is drawn that far (the world's pixels) from where the game's camera is.
    void holdCamera(double x, double y);
    // For a film (render/tour_guide.cpp): the view goes that far (the world's pixels) from whom it follows, within so many seconds, softly at both ends.
    void pan(double x, double y, double seconds);
    // ... the hero, what the hero rides and wears, and the hero's light are left out of the picture, or no more.
    void alone(bool on);
    bool isAlone();
    // ... and [Debug] Hour and HourRuns are these from now on.
    void hour(double hour, double runs);
    // For tools/esplora: how far lamps stand from their walls is read from the picture, whatever render/lamp_walls.inc says.
    void readWalls();

    // The models' hook and the game's clock; its own transaction.
    void install();
    // The light is there to be turned on and off ([Render] Luce and what it needs); whether it is on; and turning it, as LuceKey does.
    bool ready();
    bool on();
    void turn(bool on);
    // It is off because it was too much for the graphics card ([Render] LuceAuto).
    bool tooMuch();
    // The frames a second there may be for now, asked once a frame by the one who waits for the next (FrameHooks); 0: no such limit. More
    // than 0 only after a lit frame of a gentle start (light_pace.h's LightStart).
    int gently();

    // FrameHooks, around cWorldView0::render. How many target pixels one pixel of the game's art takes, for World::begin;
    // 0: this frame is not for the light (off, or a part of the world isn't SacredBild's to draw).
    float beginFrame(Sacred::cWorldView* view, IDirect3DDevice7* device, float worldScale);
    // [Render] WorldScale: how much larger than it is shown the world can be drawn, of `wanted`; 1: no larger. `enlarge`: the player wants it so.
    float larger(float wanted);
    void enlarge(float wanted);
    // How large that frame is drawn, for World::begin: `worldScale`, or smaller than it is shown ([Render] LuceSize).
    float scale();
    // World::begin is done: the device draws for the light, or can't; `starved`: for want of memory.
    void began(bool lit, bool starved);
    bool active();
    // This frame's world is drawn without Ancaria's light (it is off, or the card has no memory for it), but where it lies and what row of tiles
    // comes when is known all the same (sight, entriesOf), for those of ours who are there then too (crowd.h). Until rest(), after the world.
    bool plain();
    void rest();
    // How far beside the frame the world is drawn for the light, in the frame's pixels: a tree there throws its shadow into the picture
    // before it comes into view itself (ddrawrhi/luce.h's Edges). All 0 while it isn't active.
    struct Edges
    {
        float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
    };
    const Edges& edges();
    // How many rows of tiles more than the game walks above the view, for what stands there (two half rows each, 48 of its pixels).
    int rowsAbove();
    // ... and how many tiles more to the left of every row.
    int tilesLeft();
    // The row of a tile of the map in the frame's pixels, as rowOf has it. y: the world's, 24 * (column + row).
    float rowAt(double y);
    // The hero is in a tent: the place of one of its objects (the world's pixels). Its floor is the ground of the world, and only the roofs' table says where.
    void inTent(int32_t x, int32_t y);
    // The game has water and lava one tile beside the view. The lava farther out shines into the picture: how many more of a row's tiles have them there,
    // to the left all of tilesLeft's, to the right these.
    int liquidRight();
    // Whether a row has its ground, and them, at all: the game's answer for the row at `y` (up to 160 of its pixels below the view), or ours.
    int detailed(float y, int detail);
    // The world is drawn: what it is lit with (null: nothing). The frame is over.
    const DDrawRhi::Luce::View* endFrame();
    // The last world was lit here, and its rain and fog drawn: the game's own (weather::render, later in the frame) stay away.
    bool weather();

    // For those the game knows nothing of (crowd.h), while the lit world is drawn. Where it looks: the frame's corner in the world's pixels, as
    // the rows of tiles count (the middle of a tile at 24 times its column and row together), and the clock of all who walk. False: not
    // known, or under the ground, where nobody of them is.
    struct Sight
    {
        const void* view = nullptr;
        double x = 0.0, y = 0.0, seconds = 0.0;
        float zoom = 1.0f, hour = 12.0f, rain = 0.0f, snow = 0.0f, cover = 0.0f, fog = 0.0f;
    };
    bool sight(Sight& out);
    // The game's clock: the minute of the day, and how many days since a new game begins. False: there is none.
    bool clock(float& minutes, int& day);
    // Which entries of a draw list came with the row of tiles whose column and row make `sum` (all there are if the row lies lower than those
    // walked, none if higher).
    void entriesOf(size_t list, int sum, uint32_t& first, uint32_t& end);
    // The models drawn next are one of those; `moves`: how much it walks, 0..1 (stroll); `ground`: how high it stands, the models' units. And
    // they are the game's again.
    void somebody(uint32_t id, float moves, float ground);
    void something(float ground);       // nobody's body: a thing, as large and of the colors it is
    void stranger(float ground, float glow);    // the merchant with the wagon (caravan.h)
    void nextHolds(int element);            // for the bench: what is drawn from here on is a weapon that shines so (1-6), 0: nothing
    float pointedAt(const void* object);    // how much a creature of the game glows because the cursor is on it
    void nobody();
    float sizeOf(uint32_t id);      // what `somebody` makes of the model's size

    // GroundMesh, around the game's walk of one row of tiles, which appends the objects of its tiles to the draw lists.
    void beforeRow(const Sacred::cWorldView* view, const Sacred::RowPos& pos);
    void afterRow(const Sacred::cWorldView* view);

    // WorldStatics. The middle of the row of tiles a draw-list entry stands on, in the frame's pixels.
    float rowOf(const void* view, const void* entry);
    // The specular color of a quad's corners: what it is, and that row (water: more than 0 for mud, which hardly mirrors).
    // `lowest`: the row of the frame it is reckoned from (Drawing::bottom), for a drawing whose relief knows the line it stands on:
    // where the tile lies lower that line moves down with it. `lower`: how far it lies lower anyway (Drawing::lower), or, of what stands in a room,
    // higher: less than 0.
    uint32_t mark(Kind kind, float row = 0.0f, float lowest = 1e9f, float lower = 0.0f, uint32_t volume = 0);
    constexpr uint32_t kWarm = 8191;    // for `volume`, of an object: a lantern, no snow stays on it
    constexpr uint32_t kFalls = 8190;   // and falling water: none either, and it is not darker near its foot (luce.hlsl, faiPrepara)
    constexpr uint32_t kStep = 7950;    // a step of rock: no light gets through it from behind, and none is in another's shadow (luce.hlsl, alleSpalle)
    // What of these a drawing is by its number in mixed.pak, or 0: a waterfall; what roasts over a fire, with the spit it hangs on.
    constexpr uint32_t bare(uint32_t number)
    {
        return number >= 6000 && number < 7500 ? kFalls : number >= 24946 && number <= 24950 ? kWarm : 0;
    }
    // The diffuse color (white there) carries the piece's rectangle on its sheet, given in texture coordinates.
    uint32_t piece(float u0, float v0, float u1, float v1);
    // What the light must know of a drawing (an entry of mixed.pak), or null; and one of those as it is drawn, its box in
    // the frame's pixels.
    const DDrawRhi::AncariaPack::Drawing* drawing(uint32_t number);
    // Its volume for `mark`: Drawing::volume, kRocks for a wall that stands on rocks (bastions.inc), kFoot for what has earth of the ground's drawn
    // around its foot (feet.inc), or kStep (steps.inc).
    uint32_t volume(uint32_t number, const DDrawRhi::AncariaPack::Drawing& what);
    constexpr uint32_t kRocks = 1u << 13;
    constexpr uint32_t kFoot = 1u << 14;
    // The mark of one corner of a piece of a room's wall. shaped: its line of the ground is `lower` under what its relief says, as in `mark`; else it is
    // that far under this very corner, and the light goes straight from corner to corner.
    uint32_t lean(uint32_t mark, float lower, bool shaped);
    // What the depth of a tile's water counts for in winter: 0 a pool, it freezes over, 1 as it is, more for a shallow lake (still_water.inc).
    float stillWater(int column, int row);
    // How much the water at a tile is only a film, with no depth near it (the dry bed of the desert's canyon, damp meadows): 0 it has a shore .. 4.
    int film(int column, int row);
    // While a model is drawn: it stands where the snow has frozen a pond over. What swims there stays below (device_proxy.cpp).
    bool underIce();
    // What the wind does with a drawing: 0 nothing, 1 it is a tree, 2 a bare one, 3 a bush, 4 a flower (plants.inc). `bent`: what `rhw`
    // says at such a one's corners instead of 1 (ff.hlsl, psLuce): that, its `row`, and by its place in the world when a gust gets there.
    // `kBend`: as far as anything moves, in the game's pixels.
    uint32_t bends(uint32_t number);
    float bent(uint32_t what, float row, int32_t x, int32_t y);
    // What `z` of its corners is: `at`, the spot it is drawn from, and with it how far who walks past it pushes it aside (brush.h). `half`: how
    // far from there its middle is.
    float middle(float at, float half, float wide, float row, int32_t x, int32_t y);
    constexpr float kBend = 6.0f;
    // `lit`: how much of its light the room behind its open door has (Panes). `stays`: where its light does (Luce::Lamp::room).
    void drawn(const DDrawRhi::AncariaPack::Drawing& what, float left, float top, float right, float bottom, float row, bool flat, float lit, uint8_t stays);
    // Whether that place (the world's pixels at zoom 1) lies in one of the game's buildings, whose roof opens over the hero there: no snow lies on its
    // floor, no puddle. Between beginFrame and endFrame.
    bool underRoof(double x, double y);
    // How soft the sand is there, 0..1: the game keeps what lies on every tile, for the sound of the steps (1 sand, 15 sand and stones). Not in a house.
    float sandy(double x, double y);
    // The shadow the game paints under a tree: its foot, half the outline's width (screen pixels), and which cell of the game's `sheet` of them.
    // `number`: its drawing's, whose height over the foot of its shadow stood() has told: the game's outlines are up to a third too small for
    // the trees, and the sun throws a shadow as long as what stands there.
    // `there`: how much of the tree is, 0..1 (FarTiles).
    void casts(IDirectDrawSurface7* sheet, float x, float y, float size, uint32_t cell, uint32_t number, float there = 1.0f);
    void stood(uint32_t number, float height);
    // An open door of a house (Panes::door), in the frame's pixels: the foot of its wall on both sides, how high it is, its sill and its wall; and
    // how much light its room has. At night that falls out of it. One that is cut across two drawings comes twice. Below nought when the front of
    // the house is not drawn, for the hero is in there: the shadow it casts before the door is kept.
    void doorway(float x0, float y0, float x1, float y1, float height, float sill, float wall, float lit);
    // A light the game has at a static object, in the frame's pixels: an invisible one (`size` 0: the lantern it belongs
    // to is a drawing near it), or a small lamp of that size with its middle there. `stays`: where its light does (Luce::Lamp::room).
    void lamp(uint32_t id, float x, float y, float radius, float row, float size, uint8_t stays);
    // A burning torch somebody of the crowd carries (crowd.h), in the frame's pixels: the ground under its head, and how high over that it burns.
    void torch(uint32_t id, float x, float row, float height);
    // A lantern that is painted burning, on a thing of ours: only its light and its halo. `radius` in the world's pixels.
    void lantern(uint32_t id, float x, float row, float height, float radius, const float (&color)[3]);
    // Around the game's own call that puts a light of a static object into its table: that entry is not taken a second time,
    // and it shows where the table counts from (`entryX`, `entryY`: the same place as the draw lists have it).
    void beforeRecord();
    void afterRecord(float entryX, float entryY);
}
