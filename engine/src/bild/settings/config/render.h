#pragma once

// [Render] in SacredBild.ini (read by config.cpp).
namespace Config
{
    struct Render
    {
        // Texture memory the game may keep loaded, in MB; 0 = max(game's own value, 256). A zoomed-out view at a
        // high resolution shows far more different ground textures than the original 1024x768.
        int textureBudgetMB = 0;

        // World view draws: merge consecutive draws that end up with the same device state into one call.
        bool batch = true;
        // Batched draws skip Direct3D 7's software clipping of pretransformed vertices; the GPU clips them.
        bool batchNoClip = true;
        // Batched draws go through vertex buffers instead of user memory (saves copies in the runtime and driver).
        bool batchVertexBuffer = true;
        // 3D models (characters and their shadows) go through the batcher too: vertex buffers, merged where possible.
        bool batchModels = true;
        // The ground's quad batcher hands its textures and quads to the batcher in one call instead of three device calls.
        bool batchGround = true;
        // The sprite batcher (water tiles, objects) hands its texture and quads to the batcher in one call instead of
        // two device calls per flush.
        bool batchSprites = true;
        // The ground's tiles kept in vertex buffers per sector (built once as they come into view) and drawn by a vertex
        // shader in a few draws per frame, instead of the game rebuilding and drawing every tile and blend layer each
        // frame (Direct3D 9 backend only).
        bool groundMesh = true;
        // Characters skinned in a vertex shader instead of by Granny on the CPU (Direct3D 9 backend only).
        bool gpuSkinning = true;
        // SMAA antialiasing of the world view, before the UI is drawn (Direct3D 9 backend only): 0 off, 1 low,
        // 2 medium, 3 high (SMAA's presets).
        int smaa = 0;
        // [Render] Filter: the look the player chose for the world, a render/filter.h Kind (0 none). FilterStrength: how much of it, 0-100.
        int filter = 0;
        int filterStrength = 100;
        // [DDraw] Backend=nvrhi: the world view drawn into a target of its own this many times the frame's size, then
        // scaled down into the frame before the interface (supersampling: smoother edges, sharper textures at a cost).
        // 1 = straight into the frame, as the other backends.
        float worldScale = 1.0f;
        // [DDraw] Backend=nvrhi, Direct3D 12: the world lit by Ancaria's light (render/world_light.h, ddrawrhi/luce.h) instead of
        // the game's vertex colors: sun and moon with cast shadows, lamps, water that mirrors, fog, glow.
        bool luce = false;
        // [Render] LuceAuto: the light by what the graphics card can take (render/light_pace.h). 1: where the game cannot hold its pace, a smaller
        // world, then the lighter passes too, or none on a card without memory of its own; 2: the same, but never none; 0: as the next two say.
        int luceAuto = 1;
        // [Render] LuceLighter: the light's lighter passes. LuceSize: how large the lit world is drawn, in percent of how it is shown (50..100):
        // below 100 the last frames together bring it back to size (luce.hlsl's faiRiporta). LuceAuto writes both: where it begins the next time.
        bool luceLighter = false;
        int luceSize = 100;
        // [Render] LuceKey: this key (a virtual key's number) turns it off and on in the game, to compare. 0: none. As it comes, F10 (121; 122, F11,
        // in the files of before): F10 for everybody, and F11 too where Sacred Gear doesn't open its mods with it.
        int luceKey = 121;
        // [Render] Snow, with the light: snowfalls outside the far north too, where the game has them (render/snowfall.h). 0 never,
        // 1 now and then (one in four days of the game's calendar, a night long), 2 always. Shift and LuceKey: another weather now (render/weather.h).
        int snow = 1;
        // [Render] Wind, with the light: trees, bushes and flowers sway a little (render/plants.inc).
        bool wind = true;
        // [Render] Footprints, with the light: who walks through its snow leaves a trail (render/footprints.h).
        bool footprints = true;
        // [Render] Smoke, with the light: chimneys and campfires smoke, and breath shows in the snow (render/smoke.h).
        bool smoke = true;
        // [Render] Dust, with the light: whoever runs throws up dust from bare earth and powder from snow (render/smoke.h).
        bool dust = true;
        // [Render] Wildlife, with the light: on a fine day a few butterflies over the meadows, and now and then the shadow of a bird of prey;
        // fish in the rivers and the lakes.
        bool wildlife = true;
        // [Render] Leaves, with the light: a leaf falls from a tree in autumn now and then (render/leaves.inc).
        bool leaves = true;
        // [Render] Brush, with the light: bushes and flowers give way to who walks past them, and spring back (render/brush.h).
        bool brush = true;
        // [Render] Sunbeams, with the light: the sun comes in through the windows of an open house, with the dust in it (render/sunbeams.h).
        bool sunbeams = true;
        // [Render] Weather, with the light: rains and fogs that last, wherever the hero walks (render/weather.h); 0: the game's own, sector by sector.
        bool weather = true;
        // [Render] Storms, with the light: lightning and thunder in some of the heaviest rains (render/storm.h).
        bool storms = true;
        // [Render] RainSound, with the light: the rain is heard, as loud as it falls (render/rain_sound.h).
        bool rainSound = true;
        // [Render] MountSounds, with the light: the mounts of Sacra Ancaria are heard, their feet, their wings, their voices (render/mounts.h).
        bool mountSounds = true;
        // [Render] MountSaddle, with the light and AsyncAnimation: whoever climbs one of them swings up to where its saddle is (render/saddle.h).
        bool mountSaddle = true;
        // [Render] Idlers, with the light, GpuSkinning and AsyncAnimation: the game's people stand about as people do, each in its own time (render/idlers.h).
        bool idlers = true;
        // [Render] Eyes, with the light: the eyes the game has painted burning shine in the dark (ddrawrhi/shaders/eyes.hlsl).
        bool eyes = true;
        // [Render] Variety, with the light: every creature has a size and a shade of its own (render/variety.h).
        bool variety = true;
        // What Ancaria adds to the world, down to Fishing: what the player chose, for GameFiles::adds, which says where that counts at all.
        // [Render] Crowd, with the light: the towns have the people towns have (render/crowd.h).
        int crowd = -1;
        // [Render] Caravan: a merchant with a wagon comes to one of the towns now and then (game/caravan.h), of himself only where there are people, too.
        int caravan = -1;
        // [Render] Guards: soldiers and people of the towns who fell are replaced after ten minutes of play (game/garrison.h).
        int guards = -1;
        // [Render] Returns: the bosses that were slain are back after an hour and a half of play (game/returns.h).
        int returns = -1;
        // [Render] Invasions: once in a day of the game a hundred orcs attack one of the towns near the hero (game/invasions.h).
        int invasions = -1;
        // [Render] Arena: a master stands by the arena of Bellevue, and who pays him fights in its pit (game/arena.h).
        int arena = -1;
        // [Render] Doors: the caves that led nowhere lead to the rooms nobody could enter (game/doors.h).
        int doors = -1;
        // [Render] Treasures: now and then a drawing of a place where something lies buried (game/treasures.h).
        int treasures = -1;
        // [Render] Fishing: merchants have a fishing rod, and with it there is something to catch wherever there is water (game/fishing.h).
        int fishing = -1;
        // [Render] Steeds: what the hero rides is his for good, with a name, a level that grows with the way ridden, saddlebags and stables (game/steeds.h). As `fishing`.
        int steeds = -1;
        // [Render] Songs: the jesters of the towns sing aloud of the hero who stops beside them (ui/voices.h).
        int songs = -1;
        // [Render] Aura, with the light: who wears enough against blows, fire, magic or poison shines along the outline, in the element's
        // color (aura in ff.hlsl); false: the game's own shimmer, a texture that runs over the whole body once for each of them.
        bool aura = true;
        // [Render] SpellColors, with the light: what a spell throws on the land around it has the color of its sparks (glints.h); false: all like fire.
        bool spellColors = true;
        // [Render] Sharpness, with the light: how crisp the lit world is made after its frames were gathered (Accumula in luce.hlsl), 0-100.
        int sharpness = 40;
        // [Render] GroundSharpness: how much of that the ground gets, in percent.
        int groundSharpness = 40;
        // [Render] Bounce, with the light: how much of its light the ground throws back at the walls, the rocks and the trees on it, and how dark it is
        // at their foot (Rimbalza in luce.hlsl), 0-200.
        int bounce = 100;
        // [Render] SkyShade, with the light: how much darker it is where walls, roofs and trees hide a part of the sky (Volta in luce.hlsl), 0-100.
        int skyShade = 80;
        // [Render] FigureShadows, with the light: the characters throw the shadow of their own shape on the ground (Luce::shades); false: what the light finds of them in
        // the picture.
        bool figureShadows = true;
        // [Render] FigureLight, with the light: how much more it makes of the characters, 0-100 (Luce::figureLight): their arms and cloaks shade them, it is dark between
        // their parts, metal, leather, cloth, skin and hair each take the light their own way, and a thin light runs along their edge.
        int figureLight = 100;
        float figureParts[4] = {1.0f, 1.0f, 1.0f, 1.0f};     // the bench's: how much of each of them
        // [Render] Blades, with FigureLight: a weapon that hurts by fire, magic or poison shines a little along its metal, one of a kind in gold (render/arms.h).
        bool blades = true;
        // [Render] Trails, with FigureLight: a blow with a blade, an axe or a mace leaves an arc in the air for a moment (render/trails.h).
        bool trails = true;
        // [Render] DayColours, with the light: how much of its colour what is bright by day keeps, sand above all (faiFinale in luce.hlsl), 0-100.
        int dayColours = 100;
        // How light the nights are, 0 to 100: the moon and the sky; lamps, windows and fires are the same (Luce::night). The options page has it.
        int night = 25;
        // [Render] Lamps, with the light: how strongly the lamps and torches of the towns, the houses and the dungeons shine, and the windows with one behind
        // them, in percent: 0, they are out. Fires, spells, crystals and the hero's own light are the same. The options page has it.
        int lamps = 100;
        // The soft light the hero has around by night and underground, and whoever goes along underground. The options page has it.
        bool heroLight = true;
        // [Render] SmoothWalk, with the light: whoever walks and the camera that goes along are drawn between the game's whole steps
        // (render/glide.h). The game itself goes on as it does.
        bool smoothWalk = true;
        // [Render] GroundHeights, with the light: where two grounds fade into one another, the one that stands higher shows (ff.hlsl's heightOf).
        bool groundHeights = true;
        // [Render] GroundGloss, with the light: when it is wet, paving shines, earth only darkens and grass hardly changes (render/cliffs.h).
        bool groundGloss = true;
        // [Render] SmoothPictures, with the light: what the game shows as one picture after the other, waterfalls, banners, flames, water, is
        // drawn between two of them, as far as the time has gone (ddrawrhi/moves.h).
        bool smoothPictures = true;
        // [Render] TreesOnSlopes: a tree stands on its foot also where the ground rises or falls (render/slopes.h).
        bool treesOnSlopes = true;
        // [Render] SmoothFlights: what a ball of fire, an arrow or a comet leaves behind goes along with it until the next puff is there, instead of
        // standing still while its head goes on in jumps (render/flights.h).
        bool smoothFlights = true;
        // [Render] Figures, with the light: how much relief and shine the characters get from what their textures show (ddrawrhi/figures.h), 0-200.
        int figures = 100;
        // [DDraw] Backend=nvrhi: SacredBild draws the draw lists' static objects (buildings, trees, props) itself
        // instead of the game's code for them (render/world_statics.h).
        bool takeOverStatics = true;
        // [DDraw] Backend=nvrhi: Sacred Gear's UI draws with SacredBild's renderer directly (core/bild_gfx.h) instead
        // of Direct3D 7 calls through the device proxy.
        bool gearGfx = true;
        // [DDraw] Backend=nvrhi: particles (lit quads with lighting off, a world matrix each) moved into world space on
        // the CPU and merged into the model batch: one draw per effect instead of one per particle.
        bool batchParticles = true;
        // [DDraw] Backend=nvrhi: pretransformed draws with the same state as the one before are drawn as one (the
        // interface's quads and what the batcher leaves).
        bool mergeDraws = true;
        // [DDraw] Backend=nvrhi with the bindless table: consecutive GPU-skinned pieces with the same pipeline, target and
        // buffers are drawn by one indirect call, each piece's constants in an instance stream.
        bool batchSkinned = true;
        // ... and with this, the world view's skinned pieces are held until the world is drawn and the same piece of all
        // characters drawn by one instanced command: fewer GPU commands. The depth buffer keeps the game's order (Device::setup).
        bool instanceSkinned = false;
        // [DDraw] Backend=nvrhi: the draws' textures sit in one table the shader indexes, so a texture change binds nothing
        // (where the GPU can; else, or turned off, every texture pair has a binding set).
        bool bindless = true;
        // [DDraw] Backend=nvrhi: the game's pak textures load on SacredBild's own threads, into one GPU texture each
        // (ddrawrhi/texture_stream.h).
        bool textureStreaming = true;
        // [DDraw] Backend=nvrhi: the GPU pipelines kept between runs (SacredBild-pipelines-<api>.bin next to the game;
        // discarded when SacredBild, the GPU or its driver changed).
        bool pipelineCache = true;
        // [DDraw] Backend=nvrhi: textures placed in shared memory blocks (D3D12 / Vulkan Memory Allocator); making one costs
        // no memory allocation (and on D3D12 no residency wait) of its own (loading, textures streamed in while playing).
        bool placedResources = true;
        // [DDraw] Backend=nvrhi: buffers the CPU fills once (ground quads, skinned meshes) written straight into
        // CPU-visible memory the GPU reads, without a staging copy: 0 never, 1 on unified memory only (integrated GPUs),
        // 2 always (testing).
        int directUpload = 1;
        // Vulkan: the upload ring (CPU-writable buffers) in device-local, host-visible memory where the GPU has some: 0 never,
        // 1 on unified-memory GPUs only, 2 always.
        int vulkanUploadLocal = 0;
        // Vulkan extras (Rhi::Settings::VulkanOptions), each used only where the GPU has the extension.
        bool vkPresentPacing = false;
        bool vkLowLatency = false;
        int vkPresentMode = 0;
        bool vkSwapchainMaintenance = false;
        bool vkFullScreenExclusive = false;
        // [DDraw] Backend=nvrhi: the game's threads only record their draws, copies and clears (arguments and data copied);
        // the render thread makes the NVRHI calls from them (state tracking, descriptors, the driver) and presents.
        bool asyncRecording = true;
        // [DDraw] Backend=nvrhi: the render thread shows the game's frame straight from its render target, without
        // copying it into a texture of its own first (a full-screen pass less per frame). With the overlay on (controller
        // prompts, the ImGui overlay) the copy stays.
        bool directPresent = true;
        // [DDraw] Backend=nvrhi: the world's point-sampled 2D art (ground tiles, sprites) magnified with an edge-directed
        // filter in the manner of xBR (smooth diagonals instead of stair steps when zoomed in). Off: point sampling.
        bool spriteFilter = false;
        // [DDraw] Backend=nvrhi: the world's sprites drawn as their texture's outline (a stack of a few rectangles
        // around the texels that aren't fully transparent) instead of the whole quad: the same picture, about half the
        // blended pixels.
        bool trimSprites = false;
        // [Render] GroundBindless: GroundMesh's quads name their textures in the bindless table instead of sampling atlas
        // pages. Off: on a Radeon 680M the bindless ground took twice the GPU time (1.1 vs 0.55 ms a frame, 1600x900).
        bool groundBindless = false;
        // [Render] GroundOnePass: NVRHI backend, atlas pages: a tile's base texture and blend layers drawn as one quad, the
        // layers blended in the shader instead of one more quad over the tile each.
        bool groundOnePass = true;
        bool groundArrays = true;
        bool groundMips = false;
        // [Render] GroundCompression: with GroundMips, the ground's sheet arrays are block compressed on the CPU as the
        // sheets come in: BC1 for sheets without graded alpha (a quarter of BGRA8), BC2 for the others (half).
        bool groundCompression = true;
        int groundAnisotropy = 4;
        bool spriteMips = false;
        // [Render] ModelMips: the world's 3D models are sampled through smaller levels of their textures (a hundred pixels tall, they wear
        // textures made for a close look: without levels they are grainy and shimmer as they move).
        bool modelMips = true;
        // [Render] SpriteArrays: with SpriteMips, the sprite pieces go to an array of 64x64 slices (one each, the rest of
        // the slice repeating its edges) instead of cells with borders on 4096x4096 pages: the array grows with the
        // pieces drawn instead of a page at a time, filled from the CPU (no GPU copy of the sheet needed).
        bool spriteArrays = true;
        // Filtering of the game world's textures: 0 the game's own point sampling, 1 sharp bilinear (crisp texels, soft
        // edges; Direct3D 9 backend, point sampling elsewhere), 2 bilinear (smoother when zoomed in). The interface
        // follows [UI] LinearFilter.
        int textureFilter = 0;
        // Texture filter value the proxy hands the Direct3D 9 backend for "sharp bilinear" (outside Direct3D 7's range).
        static constexpr unsigned long sharpFilter = 0x100;
        // Skeletons not drawn in the last frames are posed every Nth frame instead of every frame (1 = every frame).
        int offscreenPoses = 4;
        // GrannyAdvanceTime runs on a worker thread, overlapping the start of the frame.
        bool asyncAnimation = true;
        // With AsyncAnimation and a frame cap (FpsLimit or VSync): the frame's animation advance starts after the frame's
        // interface instead of the start of the next frame, so it runs while the frame waits for its cap and the next
        // frame's models don't wait for it (poses one frame behind the game's clock).
        bool animationAhead = true;
        // An animation that ends within a long frame gets its last pose as well: Granny drops it where the frame began, and a door that
        // had closed while a place was read from the disk stood drawn wide open.
        bool animationEnds = true;
        // With AnimationThreads > 1: the skeletons posed on those threads too, grouped by their root skeleton.
        bool parallelPosing = true;
        // Threads that sample Granny's animation controls (split by skeleton); 1 = Granny's own walk, 0 = automatic.
        int animationThreads = 0;
        // Hash index in front of the map data's record caches (std::map lookups per tile and object).
        bool recordIndex = true;
        // The sound system's lock as a user-mode lock instead of a kernel mutex (two system calls per sound command).
        bool soundLock = true;
        // Faster replacements for the game's x87 math (float -> integer conversion, the teleporter ripple's sin/cos).
        bool fastMath = true;
        // SSE2 versions of granny.dll's bone name search, bone transforms and skinning matrices (perf/granny_math.h).
        bool grannySimd = true;
        // The game's zlib uncompress (the textures and maps it unpacks while new areas stream in) through libdeflate,
        // a few times faster with the same output; anything libdeflate refuses goes to the game's zlib as before.
        bool fastInflate = true;
        // Small reads of the files the game opens read-only (map data while new areas stream in) from 64 KB blocks in
        // memory instead of a seek and a read system call each (perf/read_cache.h).
        bool readCache = true;
        // Read the game's pak files and music once in the background so the game's reads during play come from
        // Windows' file cache instead of the drive (~8 ms each from an idle SSD, on the render thread).
        bool warmFileCache = true;
        // Copy small textures into shared pages so draws with different textures can be merged as well.
        bool atlas = true;
        int atlasPageSize = 8192;       // texels per side, clamped to the device limit
        int atlasPages = 2;             // at most this many pages per texture format
        int atlasMaxTextureSize = 512;  // larger textures are used directly
    };
    inline Render render;
}
