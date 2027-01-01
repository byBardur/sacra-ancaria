# Credits

Sacra Ancaria is built on the work of many people. Thank you!

**Sacred** was created by **Ascaron**. This is an unofficial fan project; all rights to the game belong to their owners.

**Sacra Ancaria** is by **Bardur**.

## The engine

Our engine is a modified version of [SacredBild](https://github.com/kirides/sacred-bild) 0.12.3 by **kirides** (GPL-3.0). Thank you! What comes from it:

- Sacred running on Direct3D 12 and Direct3D 9 instead of its old Direct3D 7
- any resolution, ultrawide screens and the ways of the window
- its speed: the ground, the characters and most of the drawing are left to the graphics card
- controllers, play over the network, and the text and speech files of every language
- many fixes to the game itself

The light, the new pictures and their reliefs, the living world, the menus, the map and the films are what we added to it.

| | |
|---|---|
| [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) by NVIDIA, MIT | Direct3D 12 |
| [D3D12 Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator) and [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) by AMD, MIT | graphics memory |
| [DirectX-Headers](https://github.com/microsoft/DirectX-Headers) by Microsoft, MIT; [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) by the Khronos Group, Apache-2.0 / MIT | |
| [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez, MIT | smooth edges |
| [FidelityFX RCAS](https://github.com/GPUOpen-Effects/FidelityFX-FSR) by AMD, MIT | how much the picture may be sharpened |
| Energy Aura of [SacredEngineRemake](https://github.com/Aytackydln/SacredEngineRemake) by Aytac Kayadelen, MIT | the idea of the light along the outline for who resists an element |
| [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut, MIT | windows |
| [SDL](https://github.com/libsdl-org/SDL) by Sam Lantinga and contributors, zlib | controllers |
| [Detours](https://github.com/microsoft/Detours) by Microsoft, MIT | |
| [gtl](https://github.com/greg7mdp/gtl) by Gregory Popovitch, Apache-2.0 | |
| [KCP](https://github.com/skywind3000/kcp) by Lin Wei, MIT | network |
| [DSOAL](https://github.com/kcat/dsoal) and [OpenAL Soft](https://github.com/kcat/openal-soft) by Chris Robinson, LGPL-2.0-or-later | the sound around you |
| [libdeflate](https://github.com/ebiggers/libdeflate) by Eric Biggers, MIT | |
| [bcdec](https://github.com/iOrange/bcdec) by Sergii Kudlai, MIT | pictures compressed for the graphics card, where the processor must open them |
| [Input Prompts](https://github.com/meritite-union/input-prompts) by the Meritite Union | button symbols |

The full texts of the licenses are in [THIRD-PARTY.txt](THIRD-PARTY.txt).

## Understanding Sacred's files

- [OpenSacred](https://github.com/zarcsis/OpenSacred) by zarcsis
- [Sacred Gold Map Editor (W77)](https://www.reddit.com/r/Sacred/comments/1ym9th5/) by u/InquisitorOverhauls

## The AI tools

None of these is inside the mod: they were used to make it.

- [FLUX.2](https://github.com/black-forest-labs/flux2) by Black Forest Labs: the textures and the menus
- [FLUX 3 Klein](https://huggingface.co/black-forest-labs/flux-3-image-klein) by Black Forest Labs: the room behind the eight heroes and the pages of the Book of Beasts
- [Marigold](https://github.com/prs-eth/Marigold) by Bingxin Ke and team, ETH Zurich: the relief that the light falls on
- [UltraSharpV2](https://huggingface.co/Kim2091/UltraSharpV2) by Kim2091: upscaling
- [SeedVR2](https://github.com/ByteDance-Seed/SeedVR) by Jianyi Wang and team, ByteDance Seed: the films
- [Practical-RIFE](https://github.com/hzwer/Practical-RIFE) by hzwer: the films at 60 frames per second
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) by Xintao Wang and team: the films in 4K
- [RealVisXL](https://huggingface.co/SG161222) by SG161222 and [ControlNet Tile](https://huggingface.co/xinsir) by xinsir: the art of the interface
- [ACE-Step 1.5](https://github.com/ace-step/ACE-Step-1.5) by ACE Studio and StepFun: the jester's songs
- [spandrel](https://github.com/chaiNNer-org/spandrel) by the chaiNNer team, [Diffusers](https://github.com/huggingface/diffusers) by Hugging Face, [CLIP](https://github.com/openai/CLIP) by OpenAI
- [Claude](https://claude.com) by Anthropic: the code, written under Bardur's direction

Is something missing or wrong? Please open an [issue](../../issues).
