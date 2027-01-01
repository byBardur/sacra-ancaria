#pragma once
#include "ddraw9/d3d9_api.h"
#include "ddraw9/skin.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/texture_binding.h"
#include "spin_lock.h"

#include <nvrhi/nvrhi.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace DDrawRhi::Luce { struct View; }
namespace DDrawRhi::Titolo { struct View; }
namespace DDrawRhi::Pagine { enum class Page; }
namespace DDrawRhi::Apertura { enum class Logo; }

namespace DDrawRhi
{
    // Device::over and Device::show on the game's device. False: not ours, or without a render target.
    bool over(IDirect3DDevice7* device, void (*draw)(nvrhi::ITexture* target));
    bool show(IDirect3DDevice7* device, nvrhi::ITexture* picture, float aspect);

    class DirectDraw;
    class Surface;

    // Device description reported for every Direct3D 7 device type.
    D3DDEVICEDESC7 deviceDescription(REFCLSID type);

    // IDirect3DDevice7 on NVRHI. The device keeps the Direct3D 7 state the game set (Get* never reach the GPU) and draws
    // with one fixed-function shader pair (shaders/ff.hlsl) that this state drives through two constant buffers; what
    // Direct3D 7 keeps in render states that pipelines bake in (blending, depth, culling, the vertex format, the primitive
    // type) selects a cached graphics pipeline. Vertices and indices go into the frame's upload ring for every draw.
    class Device final : public IDirect3DDevice7
    {
    public:
        static HRESULT create(DirectDraw* ddraw, REFCLSID type, Surface* target, Device** out);
        // The device behind an IDirect3DDevice7 pointer if it is one of these, else null.
        static Device* from(const void* iface);
        // The draws' textures sit in the bindless table (bindless.h).
        bool bindlessTextures() const;

        // GroundMesh's quads (ground.h): `quads` quads of `buffer` from `firstQuad` on, 32-byte DDraw9::Ground::Vertex,
        // drawn with the current state as the game's pretransformed quads at `scale` and `offset` with depth `z`. False
        // (nothing drawn) if the state needs what the ground mode doesn't do.
        bool drawGround(nvrhi::IBuffer* buffer, uint32_t firstQuad, uint32_t quads, float scale, float offsetX,
            float offsetY, float z, bool onePass = false, nvrhi::ITexture* const* arrays = nullptr, int mipAnisotropy = 0,
            nvrhi::ITexture* const* shapes = nullptr);
        // GpuSkin's pieces (skin.h): `vertexCount` DDraw9::Skin::Vertex of `vertices` from `firstVertex` on, the triangle list at `firstIndex`
        // of `indices`, skinned by `draw`'s palette and lit with the current state. False (nothing drawn: the caller
        // skins on the CPU) if the state needs what the skinning mode doesn't do.
        bool drawSkinned(nvrhi::IBuffer* vertices, uint32_t firstVertex, uint32_t vertexCount, nvrhi::IBuffer* indices,
            uint32_t firstIndex, uint32_t indexCount, const DDraw9::Skin::Draw& draw);

        // The world view's own target (world.h): draws go into a color and depth target `scale` times the render
        // target's size until endWorld, which scales it down into the render target.
        // The world view is being drawn (FrameHooks): its 2D art may be filtered ([Render] SpriteFilter).
        void setWorldView(bool on);
        // `lightArt` > 0: drawn for Ancaria's light (luce.h), which endWorld puts on it as `view` says.
        void beginWorld(float scale, float lightArt = 0.0f);
        void endWorld(const Luce::View* view = nullptr);
        // The world is being drawn for the light (beginWorld's `lightArt`, where the GPU can).
        bool lit() const { return m_light; }
        // It is not, although it was to be: there was no memory for the light's targets.
        bool starved() const { return m_starved; }
        // The model drawn next: the height of the ground it stands on, in the game's model space, how much it glows (below 2; on it, twice, the
        // light along its outline: WorldLight's aura), and how far beside its place all of it is drawn (target pixels). `look`: what sets it apart from its like, ff.hlsl's `veste` (kPlainLook: nothing); on its
        // size four times how bright its eyes are, 0..31: they are lit where a texture has some (Surface::eyes),
        // or as the line says that comes with them, 128 times it.
        // `walks`: it is drawn where it is, between the world's whole pixels (Luce::aside).
        using Look = std::array<float, 4>;
        static constexpr Look kPlainLook = {64.0f + 64.0f * 128.0f + 64.0f * 16384.0f, 1.0f, 0.0f, 0.0f};
        void setModel(float ground, float glow, float x = 0.0f, float y = 0.0f, const Look& look = kPlainLook, bool walks = false);
        // What is drawn from here on swims under the surface: for the light it is a picture on the water's bed. The waves and what the water mirrors
        // go over it, it casts no shadow on the surface and isn't mirrored by it.
        void setSunk(bool on);
        // From here on a sign over somebody's head is drawn (render/signs.h), its matrix set. In a world drawn smaller than it is shown everything goes a part of
        // a pixel beside its place, another one every frame (luce.hlsl's faiRiporta). What moves by itself doesn't, and the sign of one who stands, which is
        // where it was, was put together from places it had not been in: all dots. It goes along.
        void setSign(bool on);
        // The whole world of this frame that far beside its place, for the light; from beginWorld on it is where the game has it.
        // `corner`: where in the world the picture's corner lies then, in target pixels (Luce::settle), if that is known; before anything is drawn.
        void shiftWorld(float x, float y, const double* corner = nullptr);
        // Where the drawings that come now open about somebody the player is to see (render/world_statics.cpp): x, y, how far that reaches (pixels
        // of the frame; 0: no more of them) and how much of a drawing is left in the middle.
        struct Opening
        {
            float x, y, reach, left;
            bool operator==(const Opening&) const = default;
        };
        using Openings = std::array<Opening, 8>;
        void openings(const Openings& where);
        // Right before the first drawing that opens at one of them: what has been drawn there by now lies behind it.
        void behind(const Opening& about);
        // The render target's texture (null without one).
        nvrhi::ITexture* renderTarget() const;
        // The depth the last world view's characters left in the render target's z-buffer (nothing painted has one): 1 where there are none. Null: nobody
        // knows, the world was drawn somewhere else or its depth cleared in between.
        nvrhi::ITexture* modelsDepth() const;
        // Ancaria's start page (titolo.h) over the whole render target; muted: the draws that follow are dropped.
        bool drawTitle(const Titolo::View& view, double seconds);
        void veilTitle();
        // One of the other menu pages (pagine.h), the same way.
        bool drawPage(Pagine::Page page, const Titolo::View& view);
        bool unveil(float t);
        // One of the opening logos (apertura.h), the same way.
        bool drawLogo(Apertura::Logo logo, double seconds);
        // `picture` over the whole render target, as large as it fits with that width / height on screen, black around it.
        bool show(nvrhi::ITexture* picture, float aspect);
        // Something else over the render target, now (the Context lock held).
        bool over(void (*draw)(nvrhi::ITexture* target));
        void mute(bool on);

        // IUnknown
        STDMETHOD(QueryInterface)(REFIID riid, LPVOID* out) override;
        STDMETHOD_(ULONG, AddRef)() override;
        STDMETHOD_(ULONG, Release)() override;

        // IDirect3DDevice7
        STDMETHOD(GetCaps)(LPD3DDEVICEDESC7 desc) override;
        STDMETHOD(EnumTextureFormats)(LPD3DENUMPIXELFORMATSCALLBACK callback, LPVOID context) override;
        STDMETHOD(BeginScene)() override;
        STDMETHOD(EndScene)() override;
        STDMETHOD(GetDirect3D)(LPDIRECT3D7* out) override;
        STDMETHOD(SetRenderTarget)(LPDIRECTDRAWSURFACE7 surface, DWORD flags) override;
        STDMETHOD(GetRenderTarget)(LPDIRECTDRAWSURFACE7* out) override;
        STDMETHOD(Clear)(DWORD count, LPD3DRECT rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil) override;
        STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE type, LPD3DMATRIX m) override;
        STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE type, LPD3DMATRIX m) override;
        STDMETHOD(SetViewport)(LPD3DVIEWPORT7 vp) override;
        STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE type, LPD3DMATRIX m) override;
        STDMETHOD(GetViewport)(LPD3DVIEWPORT7 vp) override;
        STDMETHOD(SetMaterial)(LPD3DMATERIAL7 material) override;
        STDMETHOD(GetMaterial)(LPD3DMATERIAL7 material) override;
        STDMETHOD(SetLight)(DWORD index, LPD3DLIGHT7 light) override;
        STDMETHOD(GetLight)(DWORD index, LPD3DLIGHT7 light) override;
        STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE state, DWORD value) override;
        STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE state, LPDWORD value) override;
        STDMETHOD(BeginStateBlock)() override;
        STDMETHOD(EndStateBlock)(LPDWORD handle) override;
        STDMETHOD(PreLoad)(LPDIRECTDRAWSURFACE7 texture) override;
        STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID verts, DWORD count, DWORD flags) override;
        STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID verts, DWORD vertCount, LPWORD indices,
            DWORD indexCount, DWORD flags) override;
        STDMETHOD(SetClipStatus)(LPD3DCLIPSTATUS status) override;
        STDMETHOD(GetClipStatus)(LPD3DCLIPSTATUS status) override;
        STDMETHOD(DrawPrimitiveStrided)(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data, DWORD count,
            DWORD flags) override;
        STDMETHOD(DrawIndexedPrimitiveStrided)(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
            DWORD vertCount, LPWORD indices, DWORD indexCount, DWORD flags) override;
        STDMETHOD(DrawPrimitiveVB)(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 vb, DWORD start, DWORD count, DWORD flags) override;
        STDMETHOD(DrawIndexedPrimitiveVB)(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 vb, DWORD start, DWORD vertCount,
            LPWORD indices, DWORD indexCount, DWORD flags) override;
        STDMETHOD(ComputeSphereVisibility)(LPD3DVECTOR centers, LPD3DVALUE radii, DWORD count, DWORD flags, LPDWORD result) override;
        STDMETHOD(GetTexture)(DWORD stage, LPDIRECTDRAWSURFACE7* out) override;
        STDMETHOD(SetTexture)(DWORD stage, LPDIRECTDRAWSURFACE7 texture) override;
        STDMETHOD(GetTextureStageState)(DWORD stage, D3DTEXTURESTAGESTATETYPE type, LPDWORD value) override;
        STDMETHOD(SetTextureStageState)(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override;
        STDMETHOD(ValidateDevice)(LPDWORD passes) override;
        STDMETHOD(ApplyStateBlock)(DWORD handle) override;
        STDMETHOD(CaptureStateBlock)(DWORD handle) override;
        STDMETHOD(DeleteStateBlock)(DWORD handle) override;
        STDMETHOD(CreateStateBlock)(D3DSTATEBLOCKTYPE type, LPDWORD handle) override;
        STDMETHOD(Load)(LPDIRECTDRAWSURFACE7 dst, LPPOINT dstPoint, LPDIRECTDRAWSURFACE7 src, LPRECT srcRect, DWORD flags) override;
        STDMETHOD(LightEnable)(DWORD index, BOOL enable) override;
        STDMETHOD(GetLightEnable)(DWORD index, BOOL* enable) override;
        STDMETHOD(SetClipPlane)(DWORD index, D3DVALUE* plane) override;
        STDMETHOD(GetClipPlane)(DWORD index, D3DVALUE* plane) override;
        STDMETHOD(GetInfo)(DWORD id, LPVOID info, DWORD size) override;

    private:
        static constexpr DWORD kRenderStates = 256;
        static constexpr DWORD kStages = 8;
        static constexpr DWORD kStageStates = 32;   // Direct3D 7 types end at 24 (TEXTURETRANSFORMFLAGS)
        static constexpr DWORD kTransforms = 24;    // Direct3D 7 numbering: WORLD 1, VIEW 2, PROJECTION 3, WORLD1-3 4-6, TEXTURE0-7 16-23
        static constexpr DWORD kClipPlanes = 32;
        static constexpr DWORD kShaderStages = 2;   // texture stages the fixed-function shader does

        struct Light
        {
            D3DLIGHT7 light = {};
            bool set = false;
            BOOL enabled = FALSE;
        };

        // Recorded (BeginStateBlock/EndStateBlock) or captured (CreateStateBlock) state, applied through the
        // Set* methods.
        struct StateBlock
        {
            std::vector<std::pair<DWORD, DWORD>> renderStates;
            std::vector<std::array<DWORD, 3>> stageStates;
            std::vector<std::pair<DWORD, Surface*>> textures;   // holds references
            std::vector<std::pair<DWORD, D3DMATRIX>> transforms;
            std::optional<D3DVIEWPORT7> viewport;
            std::optional<D3DMATERIAL7> material;
            std::vector<std::pair<DWORD, D3DLIGHT7>> lights;
            std::vector<std::pair<DWORD, BOOL>> lightEnables;
            std::vector<std::pair<DWORD, std::array<float, 4>>> clipPlanes;
            ~StateBlock();
        };

        // Where the vertices of a draw are: user memory, or a vertex buffer.
        struct VertexSource
        {
            const uint8_t* data;    // the first vertex used
            DWORD fvf;
            UINT stride;
            DWORD count;            // vertices from `data` on
        };

        explicit Device(DirectDraw* ddraw);
        ~Device();

        HRESULT bindTarget(Surface* target);
        void initState();
        void logRenderState(DWORD state, DWORD value);
        void logStageState(DWORD stage, DWORD type, DWORD value);
        // Records a draw: `indices` (null: none) index the vertices of `source`.
        HRESULT draw(D3DPRIMITIVETYPE type, const VertexSource& source, const WORD* indices, DWORD indexCount);
        // Pretransformed triangles with the same pipeline, bindings, target, viewport and constants as the draw before
        // are held back and drawn as one (the interface's quads, the sprites the batcher can't merge): the triangles
        // keep their order, and anything else recorded draws them first (Context::setPendingFlush).
        bool drawMerged(D3DPRIMITIVETYPE type, const VertexSource& source, const WORD* indices, DWORD indexCount);
    public:
        // Draws what this device holds back: the skinned batch and the merged draws (only one is held at a time).
        void flushPending();
    private:
        void flushMerged();
        void flushSkinBatch();
    public:
        // [Render] InstanceSkinned: draws the held skinned pieces (end of the world view, before the frame is executed).
        void flushHeld();
    private:
        // Everything but the buffers and the draw call: textures (uploaded), constants, pipeline, framebuffer, viewport
        // and scissor. False if there is nothing to draw into or the pipeline failed.
        bool setup(DWORD fvf, nvrhi::PrimitiveType prim, nvrhi::GraphicsState& state);
        bool setupState(DWORD fvf, nvrhi::PrimitiveType prim, nvrhi::GraphicsState& state);
        // [Render] TrimSprites: a sprite quad held as its texture's outline; false if it is drawn as it is.
        bool trimSprite(D3DPRIMITIVETYPE type, const VertexSource& source, const WORD* indices, DWORD indexCount);
        // The shader constants from the Direct3D 7 state, when they changed: the vertex block into the upload ring, the
        // pixel state packed for the draw's push constants.
        void updateConstants(DWORD fvf);
        // `data` into the upload ring; `at` is its 16-byte element there.
        static bool writeBlock(const void* data, size_t bytes, uint32_t& at);
        // The push constants of the next draw (the blocks and the packed pixel state). After setup().
        using DrawWords = std::array<uint32_t, 9>;
        DrawWords drawWords() const;
        uint32_t lightBits() const;
        nvrhi::IGraphicsPipeline* pipeline(DWORD fvf, nvrhi::PrimitiveType type, nvrhi::IFramebuffer* fb);
        void expectPipelines();
        // The bound textures and samplers made ready for the next draw (texture_binding.h); with the bindless table also
        // their places, for drawWords().
        nvrhi::IBindingSet* textureBindings(bool model);    // model: a 3D model of the world (ModelMips)
        TextureBinding::Stages m_stages = {};    // what the last textureBindings() looked at
        // Interleaves strided vertex data into m_scratch in the layout of `fvf`.
        bool gather(DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA& data, DWORD count);
        void capture(StateBlock& block, D3DSTATEBLOCKTYPE type) const;
        void recapture(StateBlock& block) const;
        void apply(const StateBlock& block);
        StateBlock* stateBlock(DWORD handle);
        Surface* depthSurface() const;
        bool m_modelDepth = false;      // modelsDepth()
        bool m_depthWritten = false;    // since the world view began

        RecursiveSpinLock& m_lock;              // Context::lock(): one command list for the frame
        LONG m_refs = 1;
        DirectDraw* m_ddraw;
        Surface* m_target = nullptr;            // holds a reference
        bool m_inScene = false;
        bool m_muted = false;                   // mute

        // Direct3D 7 state as the game set it.
        DWORD m_rs[kRenderStates] = {};
        DWORD m_tss[kStages][kStageStates] = {};
        Surface* m_textures[kStages] = {};      // hold references
        D3DMATRIX m_transforms[kTransforms] = {};
        D3DVIEWPORT7 m_viewport = {};
        D3DMATERIAL7 m_material = {};
        std::vector<Light> m_lights;
        float m_clipPlanes[kClipPlanes][4] = {};
        D3DCLIPSTATUS m_clipStatus = {};

        // Constants are written again when the state they come from changed or a new command list opened.
        bool m_vsDirty = true;
        bool m_psDirty = true;
        uint32_t m_epoch = 0;
        DWORD m_constantsFvf = ~0u;
        float m_ground[4] = {};                 // the ground mode's transform (drawGround)
        const DDraw9::Skin::Draw* m_skin = nullptr;     // the skinned draw being made (drawSkinned)
        // The world view's target while it is drawn (beginWorld .. endWorld), and its scale.
        nvrhi::TextureHandle m_worldColor, m_worldDepth;
        bool m_inWorld = false;
        // Ancaria: the world is drawn for luce.h: its shaders and targets beside the color. m_lightFire: something was
        // added to the picture (spells, flames: light of its own). m_relief1: stage 1 is stage 0's relief texture.
        bool m_light = false, m_lightFire = false, m_relief1 = false, m_starved = false;
        float m_lightArt = 0.0f, m_lightPixel = 1.0f;
        uint32_t m_lightFine = 0;
        float m_model[4] = {};                  // setModel's
        bool m_walks = false;
        Look m_look = kPlainLook;
        float m_shift[2] = {};                  // shiftWorld's
        Openings m_openings = {};
        bool m_worldView = false;
        bool m_psFilter = false;                // the pixel constants were written with the 2D filter
        float m_worldScale = 1.0f;
        // Where the frame lies in the world's target, and what of the target is drawn: more than the frame for the light (Luce::Edges).
        Luce::Box m_worldFrame, m_worldDrawn;
        // The current blocks in the upload ring (16-byte elements), good for the command list they were written in, and
        // the packed pixel state.
        uint32_t m_vsBase = 0, m_boneBase = 0;
        // The vertex block last written, its size and command list: the same constants again keep m_vsBase (no new block,
        // and the draw words stay equal, so merged draws go on).
        uint32_t m_lastVs[348] = {};
        uint32_t m_lastVsBytes = 0, m_lastVsEpoch = 0;
        uint32_t m_textureFactor = 0, m_alphaState = 0;
        uint32_t m_mapSnow = 0;         // stage 0 is one of the map's pictures of the land: how much snow lies at its corners (Luce::onMap)
        // [UI] MapInk: the map over the world is put together from its pictures (Piece), and then the game lays its dark over what the hero has not
        // seen yet, a sheet for each sector (Dark). What stood there before the first of them (m_behindMap) takes the place of the dark.
        enum class OfMap : uint8_t { None, Piece, Dark };
        OfMap m_ofMap = OfMap::None;    // stage 0's texture is
        OfMap m_mapInk = OfMap::None;   // ... and is drawn as
        bool m_mapBegins = false;
        nvrhi::TextureHandle m_behindMap;
        void keepBehindMap();
        bool m_sunk = false;            // setSunk's
        bool m_sign = false;            // setSign's, and it stands
        double m_corner[2] = {};        // shiftWorld's `corner`; m_cornerFrame: of which frame of the light
        uint32_t m_cornerFrame = 0, m_signsFrame = 0;
        std::vector<std::array<double, 2>> m_signs, m_signsBefore;      // where they are in the world, pixels of the game's art: this frame's and the last one's
        bool m_moves = false;           // m_textureFactor is where a drawing between two of its pictures is written (moves.h)
        bool m_spriteMips0 = false;
        bool m_spriteArray0 = false;    // stage 0 is a SpriteArrays page: the array pixel shader, clamped     // stage 0 samples an atlas page through its levels (SpriteMips): coverage from level 0
        uint32_t m_stageState[3] = {};
        uint32_t m_textureSlots = 0, m_samplerSlots = 0;    // bindless: the next draw's (setup)
        nvrhi::ITexture* m_groundArrays[2] = {};            // drawGround's sheet arrays for stages 0 and 1 (setup)
        int m_groundMipAnisotropy = 0;                      // > 0: their sampling uses the mips, with this anisotropy
        uint32_t m_paletteId = 0;               // the palette at m_boneBase (0: none)
        uint32_t m_paletteEpoch = 0;
        std::vector<float> m_palette;
        // Ancaria's light puts the last pictures of the characters together too (luce.hlsl's Accumula). For that every piece of one, by
        // DDraw9::Skin::Draw::who, has the bones and the place it had one frame of the light ago (m_lightFrames) beside today's.
        using Place = std::array<double, 8>;    // x and y in the frame, times the scale: four each, times a point of the model (x, y, z, 1)
        struct Pose
        {
            uint32_t frame = 0;
            Place place = {};
            std::vector<float> palette;
        };
        struct Posed
        {
            Pose now, last;
        };
        std::unordered_map<uint64_t, Posed> m_posed;
        Place m_palettePlace = {};              // where the bones at m_boneBase stand; zeros: nothing is known of that
        bool m_paletteWalks = false;            // m_walks then
        uint32_t m_lightFrames = 1;
        bool m_followed = false;                // the bones at m_boneBase have those of the last frame beside them
        bool placeOfModels(Place& place) const;
        std::vector<uint8_t> m_scratch;
        std::vector<WORD> m_indexScratch;
        // Plain storage that grows without initialising what it adds (drawMerged writes every element it asks for).
        template <class T>
        class PodBuffer
        {
        public:
            size_t size() const { return m_size; }
            const T* data() const { return m_data.get(); }
            void clear() { m_size = 0; }
            T* grow(size_t n)
            {
                if (m_size + n > m_capacity)
                {
                    const size_t capacity = std::max(m_capacity * 2, std::max<size_t>(m_size + n, 4096));
                    std::unique_ptr<T[]> data(new T[capacity]);
                    if (m_size)
                    {
                        std::memcpy(data.get(), m_data.get(), m_size * sizeof(T));
                    }
                    m_data = std::move(data);
                    m_capacity = capacity;
                }
                T* at = m_data.get() + m_size;
                m_size += n;
                return at;
            }
        private:
            std::unique_ptr<T[]> m_data;
            size_t m_size = 0, m_capacity = 0;
        };
        // [Render] MergeDraws: pretransformed draws one after the other, held until something else is drawn or written. All of them share the
        // buffers they are handed over in; those that read the same words in the shaders and have the same state are one part, and what
        // changes from one part to the next is all that is said between them: mostly the words alone, which name the texture.
        struct Pending
        {
            struct Part
            {
                DrawWords words;
                uint32_t state;                         // in `states`
                uint32_t firstVertex, firstIndex;
            };
            bool active = false;
            DWORD fvf = 0, stride = 0;
            std::vector<Part> parts;
            std::vector<nvrhi::GraphicsState> states;   // without buffers until drawn; kept, as making one clears about a kilobyte
            uint32_t stateCount = 0;                    // of them in use
            PodBuffer<uint8_t> vertices;
            PodBuffer<WORD> indices;
            uint32_t epoch = 0;
            // What the last part was made from: while all of it holds the next draw belongs to it, and while only the textures changed
            // (fixedGen) its state is good for the next one too.
            uint32_t stateGen = 0, fixedGen = 0, bindingGen = 0;
            nvrhi::ITexture* textures[kShaderStages] = {};
            size_t vertexCount() const { return vertices.size() / stride; }
            // Of the last part: indices count from its first vertex.
            size_t partVertices() const { return vertexCount() - parts.back().firstVertex; }
        };
        Pending m_pending;
        // [Render] BatchSkinned: GpuSkin's pieces held for one indirect draw (drawSkinned, flushSkinBatch).
        struct SkinBatch
        {
            bool active = false;
            nvrhi::GraphicsState state;     // without buffers until drawn
            nvrhi::IBuffer* vertices = nullptr;
            nvrhi::IBuffer* indices = nullptr;
            uint32_t epoch = 0;
            std::vector<nvrhi::DrawIndexedIndirectArguments> args;
            std::vector<DrawWords> words;
        };
        SkinBatch m_skinBatch;
        // The characters of a lit world, by the buffers they are in, to be laid down on the ground once more when all of them are there (drawShades).
        struct Shades
        {
            struct Group
            {
                nvrhi::BindingSetVector bindings;
                nvrhi::IBuffer* vertices;
                nvrhi::IBuffer* indices;
                std::vector<nvrhi::DrawIndexedIndirectArguments> args;
                std::vector<DrawWords> words;
            };
            std::vector<Group> groups;      // ... of which the first `count` are in use
            size_t count = 0;
            uint32_t epoch = 0;
            nvrhi::GraphicsPipelineHandle pipelines[2];     // along the light, straight down
        };
        Shades m_shades;
        void drawShades(Context::Cmd* cmd, const Luce::View& view);
        // [Render] InstanceSkinned: the world view's skinned pieces, held until it is drawn (flushHeld).
        struct Held
        {
            struct Piece
            {
                uint32_t state;             // in `states`
                nvrhi::IBuffer* vertices;
                nvrhi::IBuffer* indices;
                uint32_t firstIndex, indexCount;
                int32_t baseVertex;
                DrawWords words;
            };
            std::vector<nvrhi::GraphicsState> states;   // without buffers
            std::vector<nvrhi::BindingSetHandle> keep;  // the states' binding sets, alive until drawn
            std::vector<Piece> pieces;
            std::vector<uint32_t> order, cmdOrder, cmdHead, remap, fill;
            std::vector<nvrhi::DrawIndexedIndirectArguments> args;
            std::vector<DrawWords> words;
            uint32_t epoch = 0;
        };
        Held m_held;
        // [Render] InstanceSkinned: the depth band of the world's draws in the game's order (setup).
        static constexpr uint32_t kBands = 256;
        uint32_t m_band = 0;
        bool m_bandUsed = false;
        bool m_depthBand = false;
        float m_depthMap[2] = {}, m_lastDepthMap[2] = {};
        // Counts the calls that change what a draw's state is made of (render and stage states, textures, transforms,
        // viewport, material, lights, targets, world view).
        uint32_t m_stateGen = 0;
        uint32_t m_fixedGen = 0;        // ... all but the textures
        void stateChanged() { ++m_stateGen; ++m_fixedGen; }
        // drawMerged's state, made again for every draw: kept, as making one clears about a kilobyte.
        nvrhi::GraphicsState m_mergeState;
        // The other draws' state (freshDrawState), kept for the same reason.
        nvrhi::GraphicsState m_drawState;
        nvrhi::GraphicsState& freshDrawState();
        std::vector<std::unique_ptr<StateBlock>> m_stateBlocks;
        std::unique_ptr<StateBlock> m_recording;
    };
}
