# gfx
Directory in the glade repo. Graphics notes and small exercises. `NoGraphicsAPI/` is a local clone, ignored by git. Other projects are sibling directories in glade.

## Goal
Get good at GPUs for graphics and inference. Target style: low poly, medium detail, simple textures, high quality PBR lighting. Fast iteration over language purity (see README.md: Rust dropped for gamedev).

## Path
1. Learn: C with raylib, and WebGL2. Fast builds, and the sibling projects in glade already use this stack.
2. Goal: Metal and Vulkan, possibly through NoGraphicsAPI, for compute and modern GPU features that WebGL2 lacks.

## Sources
1. Aaltonen blog, "No Graphics API" (#raster-pipelines in TODO). Skimmed; user already aligned with its argument from own experience.
2. Wookash Podcast, "No Graphics API | Aaltonen" (2026-04-25, 2:35:38): https://www.youtube.com/watch?v=f3_UVYFyMno. Full transcript read.
   - PSO permutations are bad. Wants a root pointer, bindless resources, simple barriers, 64-bit GPU pointers.
   - GLSL/HLSL lack pointers and libraries.
   - Ray tracing behaves like an incoherent hash map; low SIMD use.
   - WebGPU is about Vulkan 1 level: no persistent mapping, no parallel dispatch.
   - His Metal 2 backend was 40% faster than MoltenVK.
3. sebbbi/NoGraphicsAPI: https://github.com/sebbbi/NoGraphicsAPI. Cloned to `NoGraphicsAPI/` at ffd9f2a, not built.
   - MIT, C++20. Metal 4 and Vulkan 1.4 (descriptor heap, mesh shaders). GPU pointers, bindless, root structs, layoutless barriers, Slang shaders.
   - Runs on M5 Mac and win1 RTX 4070. Not on Windows RDNA2, Pascal, Arc.
   - README read; docs/ and src/ unread.
4. LogLog Games, "Leaving Rust gamedev after 3 years": https://loglog.games/blog/leaving-rust-gamedev/. Read. Iteration speed and hot reload beat borrow-checker safety for games; generational arenas resemble floooh handles (#35).
5. Shokado: https://shokado.org/. GPU shader compiler as a C library: IR, verifier, optimizer; emits SPIR-V, DXIL, AIR, GLSL; own language Bento. 0.1.0-alpha (2026-11-30). Claims optimizer parity with spirv-opt (unchecked). To consider: alternative to slangc here (AIR output targets Metal directly).

## Answers so far
- WebGL vs WebGPU: WebGL2 has no compute. WebGPU has compute but is about 10 years behind native (Vulkan 1 level). Neither has ray tracing.
- raylib has no WebGPU backend because rlgl copies the old OpenGL state machine; emulating it on WebGPU costs speed. raylib on NoGraphicsAPI means rewriting rlgl and losing the web target.
- Lighting-heavy low-poly style needs compute in the long run. Goal path: own small renderer on Metal or NoGraphicsAPI (M5 and win1 4070), sharing compute work with inkflo (#37). WebGL2 fragment shaders cover the learning stage (see raytrace_ps2_test).

## Open
- Draw a triangle by hand in C with raylib, then in raw WebGL2.
- Later: build NoGraphicsAPI examples on the Mac; read its docs/ and src/.
- Untested link to #37: Metal parallel encoder could cut barriers over nano's 3646 dispatches per token.
