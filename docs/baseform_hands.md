# Baseform hands: SOMA rig, raylib/WebGL2, Kimodo, MotionBricks, finger data

## Summary
- Goal: first-person view, no body, two hands with fingers that hold the knife.
- Engine: baseform is C/raylib WebGL2. raylib GPU skinning supports the 43-45 bones that two hands and forearms need.
- Motion: grip, spin and throw are hand-keyed poses on the 128 BPM grid. No NVIDIA model makes finger motion.
- Kimodo cannot run on the box now: 8 GB GPU, disk 98% full.
- First step: get the SOMA-X hand mesh on the Mac and key one knife spin.
- Details are in the sections below.

Research notes, 2026-12-16 (reworked). Tags: [known: evidence] or [unknown]/[inference].
Goal: first-person, no body, two hands with fingers holding a knife (spin, throw, stab), NVIDIA SOMA skeleton, bare low-poly mesh, in baseform.

## 0. Ground facts

- baseform lives at `~/Code/glade/baseform`. C on raylib 6.2, `PLATFORM_WEB`, `GRAPHICS_API_OPENGL_ES3` (WebGL2, GLSL ES 3.00), emscripten single-file JS packed with histos. [known: `baseform/build.sh` lines 1-3, 11]
- raylib 6.2 source comes from the glade flake input `github:raysan5/raylib/6.2`, locked rev `02566453880e06bec97f5b8160fa6fe1e98397ca`, passed as `RAYLIB_SRC`. [known: `glade/flake.nix:13-17`, `flake.lock`, `baseform/devshell.nix`]
- Not Metal. Metal code (overlay) is irrelevant to baseform. The screen overlay is a separate Swift repo at `~/Code/screen_overlay`; its gorilla is a ray-march shader with no mesh and no skinning, so there is nothing to reuse from it. [known: task facts]
- Box GPU: NVIDIA GeForce RTX 2060 SUPER, 8192 MiB, driver 595.71.05, NixOS. SSH is not used. [known: nvidia-smi via host link]

## 1. How baseform renders today

Known:
- Shaders in `src/shaders/*.vs|fs`, compiled in with `#embed`. Vertex shaders (`lit.vs`, `lit_face.vs`, `lit_vgi*.vs`) take `vertexPosition`, `vertexColor`, `uniform mat4 mvp`, `matModel`. No bone attributes, no `boneMatrices`. [known: build.sh comment, `src/shaders/lit_face.vs:1-20`, grep]
- Meshes are generated in code and wrapped with `LoadModelFromMesh` (`src/draw.c:742`, `src/main.c:444`). No file model loading. [known: grep]
- `src/bvh.c` is a ray-tracing acceleration structure, not BioVision BVH. [known: file head includes rlgl, emscripten]
- The knife is an unlit tetrahedron (`draw_knife`, `src/main.c:72-75`). Knife logic in `src/update.c:498-712`: thrown on beat 1, returns on beat 5; swipe (5 rays, 90 deg) and stab (1 ray, hold >= one beat); guard/wind-up/hand positions via `knife_at(pl, r, u)`. [known: grep]
- `build.sh` disables `SUPPORT_FILEFORMAT_IQM`, `SUPPORT_FILEFORMAT_GLTF`, OBJ, M3D, PNG and others via `-D...=0`. So `LoadModel("x.glb")` and `LoadModelAnimations` cannot load glTF/IQM in the current build. [known: build.sh CFG line]
- `SUPPORT_GPU_SKINNING` is not disabled by build.sh, and raylib 6.2 config.h defaults it to 1. [known: build.sh, raylib@0256645 `src/config.h:330-333`]

Unknown:
- Current vertex uniform usage per shader and texture unit headroom (scene.h has a texture unit comment, not audited). [unknown]
- Where the viewmodel would draw in the frame (before/after TAA, depth range). [unknown]

## 2. raylib 6.2 skinning: can it carry a SOMA hand rig

Known (raylib rev 0256645):
- Mesh has `boneIndices` (unsigned char x4) and `boneWeights` (float x4), up to 4 influences per vertex; `Model.boneMatrices`; skeleton `boneCount` "MAX: 256 bones". [known: `src/raylib.h:360-362, 412, 432`; `rmodels.c:4903-4904`]
- GPU skinning adds VBOs 7 and 8 (`MAX_MESH_VERTEX_BUFFERS 9`), comment warns some GPUs support only 8 VBOs. [known: `rmodels.c:134-141`]
- `DrawMesh` uploads `model.boneMatrices` as `rlSetUniformMatrices(locs[SHADER_LOC_MATRIX_BONETRANSFORMS], ..., boneCount)`: full mat4 array, uniform name `boneMatrices`, attribs `vertexBoneIndices`/`vertexBoneWeights` at locations 7/8. [known: `rmodels.c:4016-4019`, `rlgl.h:1010-1019`]
- `UpdateModelAnimationBones` and `UpdateModelAnimationBonesEx` (two-clip blend) compute `boneMatrices = inverse(bind) * pose`. [known: `rmodels.c:2309-2480`]
- raylib example skinning shader: `#define MAX_BONE_NUM 64`, `uniform mat4 boneMatrices[64]`, GLSL 100. No glsl300es variant at that path (HTTP 404). [known: examples/models/resources/shaders/glsl100/skinning.vs, curl]
- baseform's own shaders are custom; any skinned shader must be written in GLSL ES 3.00 to match.

Limits:
- WebGL2 / GLES 3.0 minimum `MAX_VERTEX_UNIFORM_VECTORS` is 256 vec4. [inference: spec value from memory, not re-read this session]. mat4 = 4 vec4. 64 mat4 = 256 vec4 = the entire minimum budget. Desktop browsers on real GPUs usually report far more (often 1024 or 4096) [unknown: not measured on target browsers].
- Hands-only rig (section 3) is 43 to 45 bones: 45 as mat4 = 180 vec4 + mvp/matModel 8 = 188, fits the 256 minimum. As mat3x4 (3 vec4) = 135 vec4. Either fits. [inference: arithmetic]
- raylib's built-in path uploads mat4 only. mat3x4 needs a custom upload (`SetShaderValueV(..., SHADER_UNIFORM_VEC4, 3*n)`) and skipping raylib's `DrawMesh` bone upload (set the loc to -1). Not needed at 45 bones.

Conclusion:
- Yes, raylib 6.2 GPU skinning can carry a 43 to 45 bone SOMA hand rig on WebGL2. [inference from the above]
- Two ways in: (a) re-enable `SUPPORT_FILEFORMAT_GLTF` in build.sh and use `LoadModel`/`LoadModelAnimations` (adds cgltf code to the wasm, size cost unknown), or (b) keep loaders off and fill `Mesh.boneIndices/boneWeights` + `Model.skeleton` from a custom baked binary, then compute `boneMatrices` ourselves each frame. (b) matches baseform's generate-in-code style, avoids loader code, and keeps file format control. [inference]
- Recommendation: (b), with glTF used only as the authoring/export interchange on the desktop side. Note: glTF/IQM loaders also need file IO; baseform ships one HTML file, so assets would be `#embed`ed and loaded from memory (`LoadModelFromMemory` not checked in 6.2) [unknown].

## 3. SOMA hand subset and bone count

Source: Kimodo `kimodo/skeleton/definitions.py` (fetched raw in the first pass). [known]
- somaskel77: per hand, below `Hand`: Thumb1-3 + ThumbEnd; Index1-4 + IndexEnd; Middle1-4 + MiddleEnd; Ring1-4 + RingEnd; Pinky1-4 + PinkyEnd. Names like `RightHandIndex2`. Finger "1" parents to Hand. [known: names; "1 = metacarpal" is a reading, unverified]
- somaskel30 has only ThumbEnd and MiddleEnd leaves under Hand. No fingers. [known]

Viewmodel subset (no body):
- Per side: ForeArm, Hand, 19 finger joints (Thumb1-3, Index/Middle/Ring/Pinky 1-4) = 21. `*End` leaves: keep offsets for tip placement, no palette entry.
- Root: one camera anchor bone. Total 2 x 21 + 1 = 43; drop upper `Arm` because no body is drawn and the forearm stub ends off screen. If wrist twist needs it, add Arm per side = 45. Working figure: 43 to 45 bones. [inference]
- Forearm is cut at mid-length in the mesh; the forearm bone is posed in camera space by game code.

## 4. Mesh source

Known:
- Kimodo ships `kimodo/assets/skeletons/somaskel77/skin_standard.npz` (a skinned mesh for the rig) and `somaskel77_standard_tpose.bvh`. License of `skin_standard.npz` not checked. [known: GitHub API listing; license unknown]

Plan:
- Model low-poly hands + forearm stubs in Blender in the SOMA standard T-pose, using joint offsets from `somaskel77_standard_tpose.bvh` (import BVH as armature). Bind in this pose so Kimodo/SOMA rotations apply without retargeting. [inference]
- Budget about 1.5-3k triangles for both hands (about 100-150 per finger), flat shaded with vertex colour, matching baseform's vertex-colour shaders (`vertexColor` attribute). [inference]
- Weights: 1-2 influences per vertex for low-poly fingers; raylib allows 4. [inference]
- Do not ship `skin_standard.npz` geometry until its license is read. [unknown]

## 5. Pose authoring

- Neither Kimodo nor MotionBricks generates fingers: Kimodo `SOMASkeleton30.to_SOMASkeleton77` fills all joints with `relaxed_hands_rest_pose.npy` and overwrites only the 30-joint subset; MotionBricks is 30 joints. [known: definitions.py 247-256; motionbricks docs/soma_model.md]
- So fingers are hand-keyed. Order:
  1. Grip pose (right hand on knife, left relaxed/guard).
  2. Stab and swipe: wrist/forearm keys; fingers hold grip. Drive timing from existing `update.c` state (hold_t, beat).
  3. Throw: release (fingers open over about 2 frames), empty-hand pose until return on beat 5, catch.
  4. Spin/flip: knife-local rotation track plus 4-8 finger poses, on the 128 BPM grid (`.beat = 0.46875f`, `src/default.h:27`).
- Knife: rigid child of `RightHand` with a grip offset matrix, drawn as its own mesh; no palette bone. [inference]
- Reference only for spins: CS2 inspects (Valve, copyrighted). Paid option: Fab FPS knife packs (UE skeleton, retarget needed; per-listing license not checked). [known: listings exist; terms unknown]
- Runtime: store local rotations as quats, nlerp between keys, FK over a parent-index array, `boneMatrices[i] = global[i] * inverse_bind[i]`. 43 bones per frame on CPU in wasm is negligible [inference].

## 6. Export path

Option A, Blender -> glTF -> bake (recommended for hand-keyed poses):
- Author armature + mesh + actions in Blender, export glTF. Offline converter (Python with `pygltflib` or Blender script, in a scratch venv) writes baseform's flat binary: header (bone count, parents, rest offsets, inverse binds), vertex streams (pos, colour, boneIndices u8x4, boneWeights), clips (fps, frames, quat[T][J]). `#embed` into the build. [inference]

Option B, Kimodo NPZ -> bake:
- NPZ: `local_rot_mats [T,77,3,3]` parent-relative to standard T-pose, `posed_joints`, `root_positions`, y-up +z forward. [known: kimodo output_formats.md]. Pick the hand subset, matrices -> quats, yaw 180 deg into raylib's -z forward view. Useful only for wrist/forearm motion since fingers are constant. Low value for a no-body viewmodel. [inference]

Unknown: NPZ fps (likely 30, not read).

## 7. Box: Kimodo and MotionBricks on 8 GB RTX 2060 SUPER, NixOS

Kimodo (nv-tlabs/kimodo):
- Plain PyTorch >= 2.0, "developed and primarily tested on Linux". [known: installation.md]
- About 17 GB VRAM all-GPU, mostly the Llama-3-8B text encoder. `TEXT_ENCODER_DEVICE=cpu` gives < 3 GB VRAM. Tested RTX 3090/4090/A100. [known: README 76-77]
- 8 GB card: fits only in CPU text encoder mode. [inference from the above]
- Host RAM: Llama-3-8B on CPU needs about 16 GB in bf16/fp16 (32 GB in fp32) plus the diffusion model. [inference: parameter count x bytes; docs give no RAM figure]
- Text encoder `meta-llama/Meta-Llama-3-8B-Instruct` is gated; needs HF access and token. Kimodo SOMA weights repo `nvidia/Kimodo-SOMA-RP-v1.2` is not gated. [known: installation.md, HF API]
- CUDA on NixOS: pip PyTorch wheels bundle CUDA runtime but need the driver's `libcuda.so` (`/run/opengl-driver/lib`) and libstdc++ visible; usual routes are `nix-ld`, an FHS env, or nixpkgs `python3Packages.torch` with `cudaSupport`. [inference]. Turing (sm_75) is supported by current PyTorch CUDA 12 wheels [inference, not checked]. Driver 595 supports CUDA 12.x/13 runtimes [inference].
- For this goal Kimodo adds little (no fingers, no body shown). Treat as optional.

MotionBricks (NVlabs/motionbricks v0.2.0):
- Python runtime: Warp + Newton + TensorRT 10.8, "requires an NVIDIA GPU", tested Windows/Linux x86-64 on RTX 4090. About 200 M params. [known: README 16, 28; soma_model.md]
- 8 GB VRAM: no stated minimum; 200 M params in fp16 is about 0.4 GB weights. [inference]. TensorRT pip on NixOS same library issue as above [inference].
- 30 joints, no fingers, no text, pose-conditioned. [known]

MotionBricks ONNX on Mac:
- Repo ships `mmm_v6_soma_fp32.onnx` and `_fp16.onnx` (Git LFS), opset 17; docs show ONNX Runtime with `CPUExecutionProvider`. [known: docs/onnx_inference.md]
- ONNX output lacks boundary trimming and endpoint correction; non-Python users must reimplement them. [known: same]
- Mac latency and CoreML EP coverage: not run. [unknown]
- Relevance to a hands-only viewmodel: low (no fingers). [inference]

Box answers via host link, 2026-12-16 [known: free, nproc, nvidia-smi, ls, df on box]:
- 15 GB RAM (12 available), 8 GB swap, 12 CPUs.
- Driver 595.71.05, CUDA 13.2. /run/opengl-driver/lib has driver libs only (libcuda, libnvidia-ml); no cudart or cublas. nvcc not installed.
- No nix-ld, no CUDA dev shell. Only CUDA userspace in config: bonsai.nix uses cudaPackages_12_9.
- Disk: / and /home share one 210 GB fs, 98% full, 4.7 GB free. Llama-3-8B text encoder (~16 GB) does not fit; Kimodo on box needs disk freed first.
- Pip CUDA torch needs nix-ld or an FHS env; adding either means a box flake change. [inference]

## 8. BONES-SEED finger capture and licence

Known:
- 142,220 motions (71,132 + mirrored), about 288 h at 120 fps, optical mocap, SOMA BVH + NPZ, G1 CSV, text labels. [known: HF README, research.bones.studio, Kimodo seed_dataset.md]
- BVH uses the full 77-joint SOMA hierarchy, so finger channels exist. [known: seed_dataset.md]
- Licence: "BONES-SEED Dataset License Agreement" (Aidvisory sp. z o.o., Polish law). Rights only for Academic Users or Qualifying Startups (< 1,000,000 USD annual gross revenue); no redistribution of raw data; Results owned by licensee if raw data cannot be extracted; no training generative models that substitute for mocap; attribution "Motion Data by Bones Studio" linking https://bones.studio/; licence ends above 1 M USD revenue unless paid. [known: bones.studio/info/seed-license]
- Kimodo code Apache 2.0, weights NVIDIA Open Model License. MotionBricks weights NVIDIA Open Model Agreement (commercial allowed); its sample BVH/CSV are evaluation-only. [known: READMEs]

Unknown:
- Whether fingers were actually captured. No page read mentions gloves or finger markers. Evidence against: both NVIDIA models drop fingers to a constant relaxed pose. Evidence for: hand-action descriptions ("rotates the door knob with their right hand"). Not resolvable from docs. [unknown]
- Test after HF access: per-channel variance of `RightHandIndex2` rotations across several hand-action clips; near zero = no capture.
- Shipping raw BVH-derived finger keys in baseform would likely count as raw data redistribution. [inference, not legal advice]
- Even if captured, BONES-SEED contains no knife spins as far as read. [unknown]

## 9. First steps (ordered)

1. ASK BOX questions in section 7 only if Kimodo/MotionBricks are wanted; they are not on the critical path for hands.
2. Write a GLSL ES 3.00 skinned variant of `lit.vs` (`vertexBoneIndices`, `vertexBoneWeights`, `uniform mat4 boneMatrices[48]`) and confirm it links in baseform's WebGL2 build; log `gl.getParameter(MAX_VERTEX_UNIFORM_VECTORS)` in the browser.
3. Prototype in code: 2-bone test mesh built with `Mesh.boneIndices/boneWeights`, `Model.skeleton`, `boneMatrices` filled per frame, drawn as a viewmodel in camera space. Keep IQM/glTF loaders off.
4. Import `somaskel77_standard_tpose.bvh` into Blender; prune to the 43-bone subset; model low-poly hands + forearm stubs with vertex colour; weight paint.
5. Key grip, stab, swipe, throw release, catch, one spin; export glTF.
6. Write the offline glTF -> flat binary baker (scratch venv), `#embed` the output.
7. Wire clips to `knife_tick` state and the beat clock; replace `draw_knife` tetrahedron with a knife mesh parented to `RightHand`.
8. Optional later: HF access to BONES-SEED to run the finger variance test; Kimodo on box for wrist motion.
