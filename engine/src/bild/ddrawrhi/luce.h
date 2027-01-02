#pragma once
#include "ddrawrhi/context.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Ancaria's light ([Render] Luce): while it is on, the world view is drawn without the game's own lighting into a target
// of its own, and beside its color the draws leave what a light needs of every pixel: the relief, the height over the
// ground, the light it gives off itself (shaders/ff.hlsl's LUCE variant). Between the world and the interface the compute
// passes of shaders/luce.hlsl light that picture: sun and moon with cast shadows, lamps, lit windows, water that mirrors,
// fog, glow, a film curve. Only on Direct3D 12 with the bindless texture table; elsewhere the world stays as the game
// lights it. All calls with the Context lock held.
namespace DDrawRhi::Luce
{
    constexpr uint32_t kLamps = 64;         // the first casters() cast shadows
    constexpr uint32_t kRoots = 512;
    constexpr uint32_t kPrints = 2048;
    constexpr uint32_t kPuffs = 120;
    constexpr uint32_t kFish = 24, kRings = 6;
    constexpr uint32_t kDoorways = 16;
    constexpr uint32_t kTargets = 3;        // beside the color: relief, shape, own light

    struct Lamp
    {
        float x, row, height, radius;       // target pixels: the foot on the ground, the flame over it, how far it shines
        float red = 1.0f, green = 0.50f, blue = 0.17f;
        // The place in its flicker, 0 to 9999, plus what it is: a flame to be drawn (0; from Torch on: that of a torch), one the game draws (Drawn: only its halo is
        // added), a spell or a fire (Glow: no halo; it takes the color of what shines there), a still light without a
        // flame (Still: the hero's), or a thing that shines by itself (Own: a crystal, embers; no halo, its glow is one).
        float phase = 0.0f;
        float burns = 0.0f;                 // how far the snow has melted around it: a fire on the ground (target pixels)
        float fire = 0.0f;                  // Glow: how sure it is one, 0..1. Then it keeps its color, whatever its embers show just now
        float casts = 1.0f;                 // how dark its shadows are, 0..1
        // How far in front of its foot it stands, not to be in the wall it hangs on, in the game's pixels, and 128 more in a house. Below 0 the picture
        // tells (luce.hlsl's Posa): only once that wall is in it.
        float wall = -1.0f;
        // Where its light stays. Room: while the hero is in that house its front is not drawn, but it stands, and this light gives nothing to what is
        // outside. Tent: its floor is the ground of the world, which the picture doesn't tell from the ground outside; View::roof does.
        uint8_t room = Free;
        static constexpr uint8_t Free = 0, Room = 1, Tent = 2;
        static constexpr float Torch = 7000.0f, Drawn = 10000.0f, Glow = 20000.0f, Still = 30000.0f, Own = 40000.0f;
    };

    // An open door of a house: the foot of its wall on both sides of it, how high it is, how high its sill stands over the ground, how far under
    // that foot its wall stands for the light, all in target pixels; and the light of its room, below nought when the front of the house is not drawn. How open it is the picture says (luce.hlsl's
    // posaVano): a closed leaf hides the room.
    struct Doorway
    {
        float x0, row0, x1, row1;
        float height, sill, wall;
        float lit;
        static constexpr float kReach = 3.5f;       // its light ends that many heights away, as they are drawn (luce.hlsl, daVano)
    };

    // The game cuts a tree straight off above its roots, which are painted on the ground: there the ground follows the
    // light of the trunk. Target pixels.
    struct Root
    {
        float x, row, halfWidth, depth;     // the middle of the cut, and how far the roots reach
        float ground, halfTrunk;            // the tree's row on the ground
        float left[2], middle[2], right[2]; // the trunk's normals (x, y) above the cut
    };
    static_assert(sizeof(Root) == 48);
    // The root of a sprite drawn at (x, y), `unit` target pixels per pixel of its relief, whose tile's row is `row`. `trunk`
    // comes with the relief: the cut's middle x, row and width in the picture, then the normals. False: it has none here.
    bool root(Root& out, const float trunk[9], float x, float y, float unit, float row);

    // A foot's print in the snow (render/footprints.h). Target pixels, seen from above but for its place: the ground's plane is
    // 2.2 times as deep as it looks on the screen.
    struct Print
    {
        float x, y, dirX, dirY;             // its middle; where the foot points
        float halfLength, halfWidth;
        float deep;                         // 1 fresh, 0 filled
        float round;                        // 0 a sole, 1 a hoof or a paw, 2 a huge one with claws, 3 a bird's
    };
    static_assert(sizeof(Print) == 32);

    // A tree's shadow. For the sun a tree is a sheet of paper that it sees from the side: the light's own shadow of it is a line. The game has an
    // outline for every kind of tree, which it lays on the ground always the same way (render/world_statics.cpp): here it turns with the sun.
    struct Cast
    {
        float x, row;                       // the tree's foot, target pixels
        float size;                         // half the outline's width
        float cell;                         // which outline of the sheet
    };
    static_assert(sizeof(Cast) == 16);
    constexpr uint32_t kCasts = 2048, kOutlines = 64;
    // How long a tree's shadow gets, in the game's pixels; the last fifth fades. With the sun low that of a big one reached into the picture from
    // farther out than the world is walked: it went out and came back every few steps, as the tree went and came (27/12/2026).
    constexpr float kShadow = 1500.0f;
    // The game's sheet of outlines, 16 in a row: how dark every pixel is. Once; until then (outlined()) nothing casts them.
    void outlines(const std::vector<uint8_t>& dark, uint32_t width, uint32_t height);
    bool outlined();
    float outlineHeight(uint32_t cell);     // how much of its cell an outline fills, from the foot up (0..1)

    // Smoke over a chimney or a fire, a breath in the cold, what a foot throws up, or a leaf that falls (render/smoke.h). Target pixels.
    struct Puff
    {
        float x, y, row;                    // where it comes out (a breath: its middle now), and the line on the ground under it
        float width;                        // half of the opening (a breath: how large it is now)
        float dense;                        // 0..1
        float leans;                        // how far the wind takes it to the right for every pixel it rises (a breath: its angle)
        float seed, kind;                   // 0 a chimney, 1 a fire, 2 a breath, 3 dust (as a breath), 4 and a direction snow, 5 and a direction water (luce.hlsl's spruzzo);
                                            // 7 and how much of its face it shows a leaf (foglia): leans is its angle, seed its color (0xRRGGBB);
                                            // 9 the light through a window (render/sunbeams.h, fascio): x, row the foot of its wall (y), half its width (row),
                                            // how far it may go (width), the sill and the top over the ground (dense, leans), how much of it (seed)
                                            // 10 the orcs' portal (portale): its middle (x) and its row (y too), half its width, how open it is (dense), the
                                            // flash of its opening and closing (leans)
    };
    static_assert(sizeof(Puff) == 32);

    // A fish under the surface (render/shoal.h): target pixels; where it looks in the plane of the water, its tail's beat, how much it bends.
    struct Fish
    {
        float x, y, cosine, sine;
        float length, beat, bends, dark;    // dark: 0..1
    };
    static_assert(sizeof(Fish) == 32);

    // The ring one leaves on the surface: how many seconds old, how strong.
    struct Ring
    {
        float x, y, age, strong;
    };
    static_assert(sizeof(Ring) == 16);

    // What the frame is lit with.
    struct View
    {
        float hour = 12.0f;                 // the game's clock, 0..24
        float art = 2.0f;                   // target pixels for one pixel of the game's art
        float seconds = 0.0f;               // running time: water, fog, flames
        float originX = 0.0f, originY = 0.0f;   // how far the view is from the world's origin, target pixels
        double cornerX = 0.0, cornerY = 0.0;    // the same exactly, in pixels of the game's art; `placed`: known
        static constexpr double kHalfTile = 24.0;   // the corner is told from the tiles: the places of the game's objects count from half a tile further up
        bool placed = false;
        bool shines = false;        // lava or flames were drawn (ff.hlsl's KIND_LAVA)
        bool dungeon = false;               // under the ground: no hour, no sky, only the lamps
        bool wildlife = true;               // on a fine day: butterflies over the grass, the shadow of a bird of prey; fish in the water
        // The game's weather, 0..1: the rain that falls, how wet the world is (it dries slowly), how covered the sky, the fog;
        // `wind`: how far a drop goes to the right for every pixel it falls. `slips`: how far to the left the drops were moved, in half pixels of
        // the art, for a wind that has changed since they fall; `drift`: what the flakes went to the right, `wind` times the seconds it blew;
        // `fell`: how many seconds more than the clock's they have been falling, hurled down by a hard wind; `driftPace`, `fallPace`: what a second adds
        // to both now. `gloom`: how black the clouds are, those of a downpour.
        float rain = 0.0f, wet = 0.0f, overcast = 0.0f, fog = 0.0f, wind = 0.0f, snow = 0.0f, gloom = 0.0f;
        float slips = 0.0f, drift = 0.0f, fell = 0.0f, driftPace = 0.0f, fallPace = 0.0f;
        // The snow that lies on the ground, the roofs and the branches; `climate`: how much of it the place takes, at the
        // corners of the picture (top left, top right, bottom left, bottom right).
        float cover = 0.0f, climate[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        float painted = 0.0f;               // how much of the ground here the game has painted as snow already
        // Lightning, 0..1: a cold light from one side for a moment, with shadows of its own; from where, as the sun's (ore.h).
        float flash = 0.0f, flashAzimuth = 0.0f, flashSlope = 0.7f;
        uint32_t lamps = 0;
        Lamp lamp[kLamps] = {};
        uint32_t roots = 0;
        Root root[kRoots] = {};
        uint32_t prints = 0;
        const Print* print = nullptr;       // only for the call
        float sand = 0.0f;                  // how much of those in the sand shows, where no snow lies (0..1)
        uint32_t casts = 0;
        const Cast* cast = nullptr;         // likewise
        uint32_t puffs = 0;
        const Puff* puff = nullptr;         // likewise
        uint32_t fishes = 0, rings = 0;
        const Fish* fish = nullptr;         // likewise
        const Ring* ring = nullptr;
        // The ground under roofs (render/roofs.h): a bit for every square of the world, `roofWords` words a row; none: no roof here. Where the
        // first square begins in the picture, how large one is, target pixels. Only for the call.
        const uint32_t* roof = nullptr;
        uint32_t roofWords = 0, roofRows = 0;
        bool tents = false;                 // once more as many rows: only the tent a lamp burns in (Lamp::Tent), or the hero is in
        bool inTent = false;                // he is: near this place, the world's pixels
        int32_t tentX = 0, tentY = 0;
        float roofX = 0.0f, roofY = 0.0f, roofSquare = 1.0f;
        uint32_t doorways = 0;
        Doorway doorway[kDoorways] = {};
    };

    enum class Draw { Vertex, Pixel, MovesPixel, HiddenPixel, SkinVertex, SkinPixel, ArrayPixel, GroundVertex, GroundPixel, GroundLayerVertex, GroundLayerPixel, ShadeVertex, ShadePixel,
        TouchPixel, Count };

    // More of the world is drawn than the picture shows: what stands beside it throws its shadow into it, a lamp or a lit window shines into
    // it, before it comes into view itself. How much on each side, in target pixels: with a frame's `art` (View::art), and the most, which
    // is where the picture begins in the world's target. `pixel`: Shown::pixel; it is as much of the world for a smaller one.
    struct Edges
    {
        int left = 0, top = 0, right = 0, bottom = 0;
    };
    Edges edges(float art, float pixel);
    Edges room(float pixel);
    // What of the target a frame draws: those edges to whole blocks of the light's coarsest pyramid.
    struct Box
    {
        int left = 0, top = 0, right = 0, bottom = 0;
    };
    constexpr int kBlock = 64;
    Box drawn(const Box& picture, float art, float pixel);
    // By how many pixels, less one, the picture can begin further to the right and down in its target than room() says (settle()).
    constexpr int kSettle = 32;
    // How many lamps cast shadows.
    uint32_t casters();

    // How large the finished picture is, and how many target pixels one of its pixels is wide: 1, or less for weak cards, where the world and its
    // light are smaller than they are shown and the last frames together (steady()) bring them back to size.
    struct Shown
    {
        uint32_t width = 0, height = 0;
        float pixel = 1.0f;
    };
    // The side of the picture in the world's target for `shown` pixels of the finished one.
    int inner(int shown, float pixel);

    // Makes what the light needs for a world target like `color`, where the picture is `picture`, and clears its targets. False: it can't run.
    bool begin(Context::Cmd* cmd, nvrhi::ITexture* color, const Box& picture, float art, const Shown& shown);
    // Between begin() and what is drawn first, once it is known where the view looks: the target pixel of the world the picture's corner lies on. The
    // shadows are found in one pixel of every four, and while the view went by one those were others of the world: a gap between two leaves that let the
    // sun through was there in one frame, and gone in the next. So the picture begins as many pixels further in the target as keep all that lies in
    // squares of kSettle of them where it was in the world: that many, for the snow asks how bright the ground is all around in pictures of a 16th of its
    // size, and its edges went to and fro when they fell on others (27/12/2026). A smaller world is drawn at other places in every frame anyway, and stays. Where it is now.
    const Box& settle(double x, double y, float art);
    // Target pixels by which this frame draws the world, and the characters whose last pose is known, beside their places (right, down): never more
    // than half a one, and none where the world is drawn as large as it is shown.
    const float* jitter();
    // How much of Ancaria's snow lies in the land, 0..1, for the interface's pictures of it (Surface::snows): on the map in the corner it lies too. 0
    // under the ground and while the light is off.
    void snowLies(float cover);
    // What such a picture's corners take of it, a byte each, times that.
    uint32_t onMap(uint32_t corners);
    // How free this frame's drawings are of whole target pixels: 0 where one is a texel of the art (the closest zoom), 1 where they are
    // put together from the last frames anyway.
    float free();
    // The still world is put together from the last frames, so nothing in it trembles, neither the grain of the light nor a leaf in the wind; the
    // spells and the water are the newest frame's. On unless `on` is false.
    void steady(bool on);
    bool steady();
    // How much a drawing between two of its pictures (moves.h) counts as something that moves by itself, in the shape's alpha: one seventh, the least
    // luce.hlsl's Accumula tells from nothing. What it leaves behind is gone at once; where all is quiet but for the wind it fades.
    constexpr float kStirs = 0.15f;
    // The sign over somebody who stands (Device::setSign): its place is known, its light comes and goes. Below zero, which nothing else is: a cloud
    // that covers half of what is behind it must not be taken for one (luce.hlsl, daSe).
    constexpr float kSign = -1.0f;
    // The last begin() could not make its textures: for want of video memory, most of the time.
    bool starved();
    // The world's target goes: another one may come to stand at its address.
    void forget(nvrhi::ITexture* color);
    // Where the last picture shows somebody, or the newest frame alone (1), of its size: there its edges need smoothing. Null: they do everywhere.
    nvrhi::ITexture* moving();
    // For a monitor that goes `most` times brighter than plain white (HDR; 0: none): beside the picture, the light in it that is brighter than white.
    void reach(float most);
    // That light of the picture made last, in whites, of its size; once for every picture. Null: there is none.
    nvrhi::ITexture* beyond();
    // The next picture's world is shown that many of its pixels beside the whole ones it is drawn on; `much`: how much of the filter that takes, 0..1. Whoever
    // walks (Device::setModel) isn't: that one is drawn where it is.
    void aside(float x, float y, float much);
    // How much the finished picture is sharpened, 0..1: all of it but the ground, and the ground.
    void sharpness(float amount, float ground);
    // How much of its light the ground throws back at what stands on it: 1 what it would, 0 none.
    void bounce(float amount);
    // How much darker it is where walls, roofs and trees hide the sky, 0..1; 0: no such passes at all, nor for weak cards (lighter()).
    void skyShade(float amount);
    // How much of its colour what is bright by day keeps in the finished picture, 0..1.
    void colours(float amount);
    // How much of the night's own light there is, 1 as ore.h has it: the moon, the sky, what the water mirrors of them, the mist. Fires and lamps keep theirs.
    void night(float amount);
    // The wind that bends the plants of this frame (ff.hlsl's `vento`): how hard it blows, below zero to the left, and where three slow
    // waves are (angles).
    void wind(const float (&v)[4]);
    const float* wind();
    // Where this frame's picture lies in the world (target pixels) and the seconds, for what the water does at its banks (ff.hlsl's `riva`).
    void shore(const float (&v)[3]);
    const float* shore();
    // Where this frame's drawings open about somebody (Device::openings), `n` of them, four numbers each: x, y, how far it reaches (target pixels), how much
    // of a drawing is left in the middle.
    constexpr uint32_t kOpenings = 8;
    void openings(const float* v, uint32_t n);
    // Keeps what the world's targets hold about one of them (target pixels; `art` as for begin), before the first drawing that opens there: with snow or
    // rain what lies behind has its own (luce.hlsl's Dietro). wantsBehind: whether that is of any use.
    bool wantsBehind();
    void behind(Context::Cmd* cmd, float x, float y, float reach, float art);
    // The world's targets as one framebuffer; its formats beside the color's and the depth's.
    nvrhi::IFramebuffer* framebuffer(nvrhi::ITexture* color, nvrhi::ITexture* depth);
    void addTargets(nvrhi::FramebufferInfo& info);
    // While the hero is in a house its front and its roof aren't drawn. They stand there all the same, and what is outside keeps their shadow: with this render
    // state of ours (kept by the batcher as Moves::kState is) a draw goes to a target of half the size that only the light sees, with the shape alone
    // (Draw::HiddenPixel); 2: with what is seen all the same and covers a piece of the house, which counts only where there is one. hidden(): that target,
    // empty at a frame's first use; addHidden: its format.
    constexpr uint32_t kHidden = 254;
    nvrhi::IFramebuffer* hidden(Context::Cmd* cmd);
    void addHidden(nvrhi::FramebufferInfo& info);
    // The shadows of the characters on the ground: each of them is drawn once more, laid down there, away from the sun or the moon (Draw::ShadePixel) and straight
    // down (Draw::TouchPixel), and the light makes them as soft as they are high (luce.hlsl's SfumaSagome). shades(): that target, as large as the world's, emptied;
    // null: not wanted. addShades: its format. falls: how far to the right and toward the viewer something one high throws its shadow under `view`; false: nothing
    // throws one.
    void shadesOn(bool on);
    // How much more the light makes of the characters than of anything else, each 0..1: the shadow of their own arms and of whoever stands before them (x), the
    // dark between their parts (y), what each thing they wear is made of (z), the light along their edge (w). [Render] FigureLight.
    void figureLight(const float (&parts)[4]);
    nvrhi::IFramebuffer* shades(Context::Cmd* cmd);
    void addShades(nvrhi::FramebufferInfo& info);
    bool falls(const View& view, float (&way)[2]);
    // The shaders that draw into them.
    nvrhi::IShader* shader(Draw which);
    // All its passes, both the full ones and the lighter, to be made ahead (pipelines.h); those of now first. False: it can't run.
    bool expect();
    // Lights the world drawn into `color`: the picture to show, of begin()'s `shown` size (`color` itself: it couldn't). `fire`: something gave off light.
    nvrhi::ITexture* apply(Context::Cmd* cmd, nvrhi::ITexture* color, const View& view, bool fire);

    // The light's clouds, `n` x `n`, 0..65535: they tile (titolo.cpp's sky uses them too).
    std::vector<uint16_t> clouds(int n);

    // The same light with fewer rays, steps and lookups, for cards that take too long: about half the time.
    void lighter(bool on);
    bool lighter();

    // For tests: instead of the lit picture what the light reads of it (luce.hlsl's Vista: 1 color, 2 normals, 3 height ...); 0: off.
    void look(int what);
    // [Debug]: the GPU milliseconds the passes took in the last frame known (0 before), when `on`.
    void measure(bool on);
    float milliseconds();
    // For tests: every pass with a timer of its own; their names and average milliseconds, in the order they run.
    void profile(bool on);
    std::vector<std::pair<std::string, float>> profiled();
}
