# Baseform skeleton and motion options (hands + knife, 128 BPM)

## Summary
- Use: SOMA-X hands. Commercial use is OK. 25 joints per hand, 718-vertex low mesh.
- Stand-in: Drillimpact PSX First Person Arms. CC0, about 1,200 triangles, has knife animations.
- Do not use: Kimodo and MotionBricks (no finger motion), BONES-SEED (licence bars shipped keys, finger capture unconfirmed), MANO (non-commercial).
- Details are in the sections below.

Research date 2026-12-16. Companion to `baseform_hands.md`.
Tags: **[known]** = read in the cited source. **[inference]** = derived from known facts. **[unknown]** = not resolvable from public docs.

## 0. Headline findings

1. **SOMA-X now ships a hand-only layer, `SOMAHandLayer`.** The hand skeleton is 25 joints per hand, wrist first, with a low LOD of 718 vertices per hand. The code is Apache-2.0 and the model card says "ready for commercial use". This is a much better rig source than hand-modelling in Blender. [known: [SOMA-X README](https://github.com/NVlabs/SOMA-X), [hand_data_assets.md](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/hand_data_assets.md), [model card](https://huggingface.co/nvidia/SOMA-X)] The earlier note's "model hands in Blender" plan (§4) should be replaced by this.
2. **BONES-SEED finger capture is neither confirmed nor denied.** No public page I could read mentions fingers or gloves for SEED. The motion files are gated. The licence also blocks shipping any derived finger keys.
3. **No NVIDIA source gives finger motion for knife spin, throw or flip.** Kimodo and MotionBricks both run on a 30-joint skeleton with no fingers. Fingers have to be hand-keyed, or taken from permissive third-party clips.
4. **CC0 rigged FPS arms with knife clips exist.** Drillimpact's PSX First Person Arms (1.2k triangles) includes `knife_draw`, `knife_hit_01/02` and `knife_idle`. It is the fastest route to something playable.
5. **MANO is non-commercial.** Anything MANO-derived, including most hand-object mocap datasets, is out for a commercial game.

## 1. SOMA skeleton docs (Kimodo)

Source: [Skeletons – Kimodo](https://research.nvidia.com/labs/sil/projects/kimodo/docs/key_concepts/skeleton.html)

| Item | Finding |
|---|---|
| What | Skeleton definitions for SOMA (default), Unitree G1 and SMPL-X. |
| Joint counts | `somaskel30`: reduced, "removes most finger and hand detail". `somaskel77`: full, for public visualization and exports. [known: same page] |
| Finger joints | Per hand, 25 names incl. `Hand`: Thumb1-3 + ThumbEnd; Index/Middle/Ring/Pinky 1-4 + End each. That is 19 articulated finger joints + 5 `*End` leaves. `somaskel30` keeps only `ThumbEnd` and `MiddleEnd` under each hand. [known: [definitions.py](https://raw.githubusercontent.com/nv-tlabs/kimodo/main/kimodo/skeleton/definitions.py)] |
| Root | The SEED viewer describes 78 bones including `Root`. [known: [seed-viewer docs](https://raw.githubusercontent.com/bones-studio/seed-viewer/main/docs/models-and-animation.md)] |
| Licence | Page is documentation. Definitions live in the Kimodo repo (Apache-2.0 code). |
| Format | Python definitions; BVH `somaskel77_standard_tpose.bvh` in the repo (from `baseform_hands.md`). |
| Mac/CUDA | Static definitions, no GPU needed. |
| Hand fit | **Naming and hierarchy standard to target.** Fingers are held constant in Kimodo output: `to_SOMASkeleton77` fills all joints from `relaxed_hands_rest_pose.npy` and overwrites only the 30-joint subset. [known: definitions.py] |

## 2. NVlabs/SOMA-X

Repo: [NVlabs/SOMA-X](https://github.com/NVlabs/SOMA-X). Weights and assets: [nvidia/SOMA-X on HF](https://huggingface.co/nvidia/SOMA-X).

| Item | Finding |
|---|---|
| What | Parametric body and hand model with a shared canonical rig. `SOMALayer` (body) and `SOMAHandLayer` (wrist-local hands). v0.3.x adds hands. [known: README] |
| Finger joints | Hand pose tensor is `(B, 25, 3)`. Joint 0 is the wrist and 24 joints articulate the fingers (19 real + 5 End leaves by the Kimodo naming). [known: [somahandlayer.rst](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/api/somahandlayer.rst)] |
| Hand mesh | Per hand, mid 2,859 / low 718 / xlo 134 vertices. Meshes and skeletons are strict subsets of the full-body template. [known: [hand_data_assets.md](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/hand_data_assets.md)] Low LOD is roughly 1.4k triangles per hand, scaled from the body ratio of 9,006 triangles to 4,505 vertices. [inference: [data_assets.md](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/data_assets.md)] That fits the 1.5-3k triangle budget for two hands. |
| Pose prior | Native hand identity PCA (20 components). Separate left and right articulation-pose PCA (32 components over the 24 finger joints, wrist excluded). Sampler: `tools/hand/sample_soma_hand_pose_pca.py`. [known: hand_data_assets.md] |
| Body mesh | Mid 18,056 / low 4,505 / xlo 612 vertices. 77 controllable joints + Root. Native unit cm, +Y up, +Z forward. [known: data_assets.md] |
| Rig source | `SOMA_template_rig.usda` (28.3 MB, text USD): joint hierarchy, bind pose, skin weights, all LOD skin meshes. `SOMAHand.npz` (0.99 MB). `SOMA_neutral.npz` (26.6 MB). [known: [HF file list](https://huggingface.co/api/models/nvidia/SOMA-X/tree/main), [manifest](https://huggingface.co/nvidia/SOMA-X/raw/main/SOMA-X-HF-MANIFEST.json)] |
| Licence | Apache-2.0, repo and HF card. Card states "This model is ready for commercial use." No revenue limit. Redistribution follows Apache-2.0: ship licence copy and notices. Optional backends (MANO, SMPL, MHR, Anny) carry their own terms. MANO and SMPL files are not redistributed. [known: [model card](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/model_card.md), [ATTRIBUTIONS](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/ATTRIBUTIONS.MD), [installation.md](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/installation.md)] |
| Formats | USD (`.usda`, `.usd`), NPZ, OBJ. Animation I/O: USD, NPZ (`load_motion`, `save_soma_npz`). Blender procedural-twist tooling: `tools/soma_procedural_blender`. [known: data_assets.md, [tools.md](https://raw.githubusercontent.com/NVlabs/SOMA-X/main/docs/tools.md)] |
| Mac/CUDA | CUDA not required. PyTorch CPU fallback exists. Warp wheels support macOS Apple Silicon on CPU only, no Metal. [known: model card "CPU only (PyTorch fallback, no CUDA required)"; [Warp README](https://raw.githubusercontent.com/NVIDIA/warp/main/README.md)] The card's OS list is Linux and Windows. macOS is not listed. [known] Whether `py-soma-x` installs on Mac is **[unknown]**, not tried. |
| Hand fit | **Best rig source.** Gives exact SOMA joint names, bind transforms and skin weights for the hand LODs. Offline export of 718 vertices + weights to baseform's flat binary is straightforward. |

Risks and unknowns:
- Does the hand mesh include a forearm stub? Docs say "wrist-local" with no forearm joint, so likely not. [unknown] Forearm may need authoring or a cut from the body low LOD.
- Maximum bone influences per vertex in the hand skin weights. raylib allows 4. [unknown]
- Training data provenance of the hand identity and pose PCA. The card lists body-scan datasets but not hand data. [unknown]
- Flat-shaded 718-vertex quality has not been seen. [unknown]
- The earlier note says Kimodo's `skin_standard.npz` has no checked licence. Prefer the SOMA-X Apache-2.0 assets over it.

## 3. nv-tlabs/kimodo

Repo: [nv-tlabs/kimodo](https://github.com/nv-tlabs/kimodo). Models are on HF; the model table is in the README.

| Item | Finding |
|---|---|
| What | Text/constraint-driven motion diffusion model. Predicts on `somaskel30`, exports on `somaskel77`. [known: README, skeleton docs] |
| Finger joints | The model has none. The 77-joint export fills fingers from a fixed relaxed-hands rest pose. [known: definitions.py] |
| Licence | Code Apache-2.0. Checkpoints and data licensed separately per HF page. [known: README License section] SOMA models (`Kimodo-SOMA-RP-v1.2`, SEED variants): NVIDIA Open Model License. `Kimodo-SMPLX-RP-v1`: NVIDIA R&D (non-commercial) licence. [known: README table] Open Model License text: models commercially usable, NVIDIA claims no ownership of outputs, redistribution of the Model needs the licence plus a Notice file. [known: [license text](https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-open-model-license/)] Outputs are the game's own. |
| Format | NPZ (`local_rot_mats [T,J,3,3]`, `posed_joints`, etc.), 30 Hz. [known: README, [SEED loader doc](https://research.nvidia.com/labs/sil/projects/kimodo/docs/user_guide/seed_dataset.html)] |
| Mac/CUDA | About 17 GB VRAM all-GPU; `TEXT_ENCODER_DEVICE=cpu` gives <3 GB. Tested on RTX 3090/4090/A100; "developed on Linux". [known: README] Mac support is **[unknown]**. Box: see `baseform_hands.md` §7 (8 GB card, 4.7 GB free disk, no CUDA userspace). |
| Limits | 10 s per prompt; training covers locomotion, gestures, everyday, combat, dance. Knife spin is outside the training categories. [known: [limitations](https://research.nvidia.com/labs/sil/projects/kimodo/docs/key_concepts/limitations.html)] |
| Hand fit | **Low.** No fingers, and it generates whole-body motion that a bodyless viewmodel hides. At most it supplies wrist and forearm trajectories. |

## 4. NVlabs/motionbricks

Repo: [NVlabs/motionbricks](https://github.com/NVlabs/motionbricks). Model card: [soma_model.md](https://raw.githubusercontent.com/NVlabs/motionbricks/main/docs/soma_model.md).

| Item | Finding |
|---|---|
| What | Real-time pose-conditioned in-betweener. Four context poses, up to four target poses, 30 Hz, about 200M parameters. [known: README, model card] |
| Finger joints | None. SOMA 30-joint skeleton; trained on RP1 motion "prepared for the 30-joint SOMA skeleton". [known: model card] |
| Licence | Code Apache-2.0. Docs and media CC-BY-4.0. Rig assets (`soma_base_skel_minimal_no_root.usd`, `soma_model_rig.npz`) Apache-2.0. Weights: NVIDIA Open Model Agreement, "permits commercial use". Bundled sample BVH/CSV: **NVIDIA Sample Data Evaluation License**, internal evaluation only, no distribution. [known: [LICENSE](https://raw.githubusercontent.com/NVlabs/motionbricks/main/LICENSE), [sample LICENSE.txt](https://raw.githubusercontent.com/NVlabs/motionbricks/main/assets/motions/LICENSE.txt), [motions README](https://raw.githubusercontent.com/NVlabs/motionbricks/main/assets/motions/README.md)] I read the Open Model License text (used by Kimodo) but not the separate "Open Model Agreement" text. [unknown: terms differences] |
| Format | ONNX opset 17 (`mmm_v6_soma_fp32/fp16.onnx`); SafeTensors on HF; BVH/USD for clips. [known: README, model card] |
| Mac/CUDA | Runtime needs TensorRT 10.8, which requires an NVIDIA GPU. Tested on Windows, RTX 4090. [known: README, model card] ONNX-on-CPU route exists per `docs/onnx_inference.md` (cited in `baseform_hands.md` §7, not re-read). Mac latency is **[unknown]**. |
| Hand fit | **Very low.** No fingers, locomotion-oriented. Sample BVHs are evaluation-only, so never ship them. The `angry_gun_walk` sample is Git LFS and not readable from here. |

## 5. huggingface.co/datasets/bones-studio/seed (BONES-SEED)

| Item | Finding |
|---|---|
| What | 142,220 motions (71,132 original + 71,088 mirrored), about 288 h at 120 fps, 522 actors, gated on HF. [known: [dataset card](https://huggingface.co/datasets/bones-studio/seed/blob/main/README.md)] |
| Formats | SOMA Uniform and SOMA Proportional BVH, Unitree G1 CSV, metadata Parquet/CSV, temporal-label JSONL. `soma_uniform.tar.gz` is 45.2 GB, `soma_proportional.tar.gz` is 45.5 GB, `g1.tar.gz` is 23.5 GB. [known: [file tree](https://huggingface.co/datasets/bones-studio/seed/tree/main)] |
| Joints | BVH uses the 77-joint SOMA skeleton, so finger channels exist in the files. [known: [Kimodo SEED loader](https://research.nvidia.com/labs/sil/projects/kimodo/docs/user_guide/seed_dataset.html)] Base rig is named `soma_base_skel_minimal`. Whether "minimal" excludes fingers is **[unknown]**. |
| **Real finger capture?** | **UNCONFIRMED. Not confirmed, not denied.** Evidence below. |
| Licence | BONES-SEED Dataset License Agreement (Aidvisory sp. z o.o., Polish law). Only Academic Users or Qualifying Startups (annual gross revenue < 1,000,000 USD). Licence terminates 30 days after revenue exceeds that or a Change of Control, unless converted to paid. Audit rights. No redistribution of raw data. No public mirrors. Results owned by licensee only if raw data cannot be extracted from them. No training of generative motion models that substitute for the data. Attribution "Motion Data by Bones Studio" linking bones.studio. On termination, Results must be withdrawn from products. [known: [licence](https://bones.studio/info/seed-license)] |
| Mac/CUDA | Plain files; BVH parse needs no GPU. Disk: the 45 GB archives do not fit on the box (4.7 GB free). Mac disk space is **[unknown]**. |
| Hand fit | **Low and legally awkward.** Sub-1M-revenue gate, no raw redistribution (baked finger keyframes in a shipped game are arguably extractable raw data [inference, not legal advice]), revenue-change termination, gated access. No knife-spin category in the dataset card. [known: card categories list "Martial Arts" with 20 motions, "Object Manipulation", "Gaming"] |

Finger-capture evidence:
- For: dataset card never says fingers were excluded. BVH has finger joints. The temporal labels describe hand actions ("rotates the door knob with their right hand", "holding it with both hands, moving pages"). [known: dataset card] Bones Studio lists "finger capture" in its facility infrastructure and "Full hand articulation" among its multimodal dataset contents. [known: [how-we-build](https://bones.studio/how-we-build), [datasets](https://bones.studio/datasets)] Neither says SEED or RP1 specifically used it.
- Against: NVIDIA reduced the training data to 30 joints and fills fingers with a relaxed constant. [known: Kimodo skeleton docs] No SEED page mentions gloves or finger markers. [known: dataset card, license page, `bones.studio/datasets/seed`; I grepped the card for finger/glove/thumb and found nothing]
- Direct test not possible: HF files are gated (401), the MotionBricks sample BVHs are Git LFS pointers, and a media-CDN fetch returned binary. [known]
- Decisive test, after access: variance of `RightHandIndex2` and `RightHandThumb2` rotations across several hand-action clips. Near zero means no capture. [inference]

## 6. bones.studio

Site: [bones.studio](https://bones.studio/). SEED page: [bones.studio/datasets/seed](https://bones.studio/datasets/seed).

| Item | Finding |
|---|---|
| What | Commercial mocap data vendor. SEED is the free subset. RP01 is 700+ hours, 170+ performers, 120 fps Vicon, BVH/FBX, sold commercially. [known: [datasets](https://bones.studio/datasets)] |
| Fingers | The site lists "finger capture" as facility capability. No page states RP01 or SEED hand data. [known: how-we-build] |
| Licence | SEED: above. RP01 and larger sets: paid, "Enterprise-grade, IP-clean, ready to license", contact `licensing@bones.studio`. Pricing page: bones.studio/licensing (not fetched). |
| Format | BVH, FBX, NPZ, CSV, Vicon skeleton, SOMA. [known: how-we-build] |
| Mac/CUDA | N/A (data). |
| Hand fit | Only if a paid licence for finger-captured knife or object-manipulation data can be confirmed. [unknown: availability, price] |

## 7. Alternatives (free for commercial games)

| Source | What | Finger data / joints | Licence (commercial game) | Format | Mac/CUDA | Fit |
|---|---|---|---|---|---|---|
| [Drillimpact PSX First Person Arms](https://drillimpact.itch.io/psx-first-person-arms-free) | Low-poly FPS arms rig with animations | Fingers animated (`grab`, `finger_gun_*`); bone count **[unknown]**. 1.2k triangles, 596 vertices per [Sketchfab](https://sketchfab.com/3d-models/psx-first-person-arms-efd731f559a14ab48e29c8a200d71788). Clips: relax, push, jab, guard, grab, `knife_draw`, `knife_hit_01/02`, `knife_idle` | CC0 | FBX, GLB, Blend | Blender only | **High for a first playable.** No spin or throw clip listed. Non-SOMA bone names. |
| [WRAD ARMS](https://wriks.itch.io/wrad-arms) | CC0 low-poly viewmodel arms, IK rig | 1200 triangles; finger bones **[unknown]** | CC0, no attribution | GLB, FBX, OBJ | None | Medium. Mesh and rig only; no animations stated. |
| [OGA "fps arms (rigged only)"](https://opengameart.org/content/fps-arms-rigged-only) | MakeHuman-derived arms, IK + finger-curl constraints | About 4,000 vertices / 8,000 triangles | CC0 | `.blend`, `.fbx` (7z) | None | Low. Too heavy for the budget. |
| [Rokoko free mocap packs](https://www.rokoko.com/free-resources?category=3D%2BAssets) | Free mocap clips | Gun-handling pack captured with Smartsuit Pro II + Smartgloves, "finger motions are captured too" ([gun pack](https://www.rokoko.com/resources/rokoko-mocap-11-free-gun-animations)). Same claim on [superhero pack](https://www.rokoko.com/resources/rokoko-mocap-15-free-superhero-animations). Fight/weapon pack ([page](https://www.rokoko.com/resources/motion-library-10-free-fight-and-weapon-animations)) does not state fingers. | Pages say "any ... game ... including for commercial use". Full EULA text not read. [unknown: redistribution terms] Sign-up form required. | FBX, Mixamo skeleton, 30 fps | None | Medium. Real finger curl around an object (gun grip) as grip reference; no knife spin. |
| [Mixamo](https://helpx.adobe.com/creative-cloud/faq/mixamo-faq.html) | Auto-rigger + animation library | Rig has Thumb1-4, Index1-4, Middle1-4, Ring1-4, Pinky1-4 per hand (20 per hand incl. leaf). [known: [bone list](https://github.com/Jiaxin-Lu/humoto/blob/main/human_model/bone_names.py)] Whether library clips animate fingers is **[unknown]**. | Adobe FAQ: royalty-free for personal, commercial, non-profit, including "Create video games". Needs Adobe ID. Standalone resale/redistribution of raw assets is restricted per secondary sources only ([sekin.in](https://sekin.in/is-mixamo-completely-free-pricing-commercial-use-features-and-limitations)). | FBX | Web | Low-medium. Body clips, needs extraction. |
| [CMU Graphics Lab Mocap](https://mocap.cs.cmu.edu/faqs.php) | Body mocap | **No finger capture.** 41 markers; only one finger marker per hand, on the middle-finger knuckle. [known: FAQ] | "may be copied, modified, or redistributed without permission"; home page says "free for all uses". | ASF/AMC, C3D | None | None for fingers. |
| [MANO](https://mano.is.tue.mpg.de/license.html) | Statistical hand model | 15 articulated joints plus wrist (standard; not re-verified) | **Non-commercial scientific research, education, artistic projects only.** Commercial use, incorporation in a product, or training for commercial methods prohibited. Commercial licence via `ps-license@tue.mpg.de`. | PKL | CPU | **Excluded.** Commercial game = not allowed. MANO-derived hand-pose data carries these terms too ([BLO LAB note](https://blomegalab.com/blog/open-aoe-hand-poses-mano-non-commercial-license)). [inference for specific datasets] |
| [DexCap-Data](https://huggingface.co/datasets/chenwangj/DexCap-Data) | Glove mocap of wiping/packaging | 3D hand joint positions in palm frame, not rotations | CC-BY-4.0 | Text, HDF5, raw frames | None | Very low. Wrong actions, no rig. |
| ARCTIC, GRAB, DexYCB, OakInk, etc. | Hand-object mocap | MANO-based | Not individually checked. Most are research/non-commercial. [unknown] | – | – | Excluded until each licence is read. |

## 8. Ranked recommendation for baseform

### Rig source
1. **SOMA-X `SOMAHandLayer`, low LOD (718 vertices per hand).**
   - Why: Apache-2.0, "ready for commercial use", exact SOMA joint names, bind pose and skin weights from the USD, 25-joint hierarchy.
   - Rig size: 2 hands × (wrist + 19 finger joints) = 40, plus 2 forearm and 1 camera root = 43 bones, matching `baseform_hands.md` §3.
   - Baseform vertex shader: 64 mat4 = 256 vec4. 43 bones = 172 vec4 plus mvp/model = 180 of the 256 minimum.
   - Work: pip-install `py-soma-x` offline on the Mac, export the low-LOD hand mesh and weights, bake to baseform's flat binary.
   - Open items: forearm stub, ≤4 influences, mesh quality.
2. **Drillimpact PSX First Person Arms (CC0)** as the fallback and prototyping rig.
   - Fastest path to a moving hand with knife clips. Replaces the tetrahedron immediately.
   - Cost: non-SOMA joint names, so no retarget to SOMA clips later.
3. WRAD ARMS (CC0, 1200 triangles) as the second fallback.
4. Hand-modelled in Blender on the SOMA T-pose (the old plan). Keep only if the SOMA-X hand mesh fails the checks above.

### Motion source
1. **Hand-keyed poses and clips in Blender, driven by baseform's beat clock.** Zero licence risk. Knife spin/throw/inspect cannot come from any NVIDIA source anyway.
2. **Drillimpact knife clips (CC0)** as keyframe reference for draw, stab and idle. Use as a base on that rig, or read the pose curves when keying on the SOMA hands.
3. **Rokoko glove-captured packs** for a real grip curl (gun hold as a stand-in for a handle grip). Confirm the Rokoko EULA before shipping derived clips.
4. **SOMA hand pose PCA sampling** for plausible neutral and open-hand poses. It is an articulation prior, not a gesture model, and may not cover extreme poses. [known: hand_data_assets.md]
5. **BONES-SEED**: analysis-only, behind the finger-variance test; do not ship derived keys.
6. Kimodo / MotionBricks: wrist trajectory only, if ever. Skip for now.

## 9. Known / unknown / hypothesis

**Known**
- SOMA-X hand layer: 25 joints per hand, 718-vertex low LOD, Apache-2.0, commercial use stated. [SOMA-X](https://github.com/NVlabs/SOMA-X)
- Kimodo and MotionBricks run on 30 joints and produce no finger motion. [Kimodo skeleton docs](https://research.nvidia.com/labs/sil/projects/kimodo/docs/key_concepts/skeleton.html), [MotionBricks card](https://raw.githubusercontent.com/NVlabs/motionbricks/main/docs/soma_model.md)
- BONES-SEED licence limits: academic or < 1M USD revenue, no raw redistribution, termination on revenue growth. [licence](https://bones.studio/info/seed-license)
- MANO is non-commercial. [MANO licence](https://mano.is.tue.mpg.de/license.html)
- CMU mocap has no real finger capture and is free to use. [FAQ](https://mocap.cs.cmu.edu/faqs.php)
- Drillimpact arms: CC0, knife clips, 1.2k triangles. [itch](https://drillimpact.itch.io/psx-first-person-arms-free)
- Rokoko glove-captured free packs: "commercial use" stated. [gun pack](https://www.rokoko.com/resources/rokoko-mocap-11-free-gun-animations)
- Warp macOS wheels run on CPU only. [Warp README](https://raw.githubusercontent.com/NVIDIA/warp/main/README.md)

**Unknown**
- Whether BONES-SEED has real finger capture.
- Whether the SOMA hand mesh has a forearm, and its max skin influences per vertex.
- Hand identity and pose PCA training data provenance.
- Whether `py-soma-x` installs and runs on macOS.
- Bone count of the Drillimpact and WRAD rigs; whether Mixamo clips animate fingers.
- Rokoko free-pack full EULA, including redistribution of derived clips.
- Kimodo `skin_standard.npz` licence. Avoid by using the SOMA-X assets.
- Terms difference between NVIDIA Open Model Agreement (MotionBricks) and Open Model License (Kimodo).

**Hypothesis (test cheaply)**
- H1: SOMA-X low-LOD hand, baked at 718 vertices × 2, renders acceptably flat-shaded at about 2.8k triangles. Test: export OBJ, view in Blender.
- H2: 43 bones as mat4 fit WebGL2's 256-vec4 minimum. Test: link the skinned shader and log `MAX_VERTEX_UNIFORM_VECTORS` (as in `baseform_hands.md` step 2).
- H3: SEED fingers are constant. Test: variance on finger joint rotations across about 10 grasp clips, if access is ever granted and the revenue gate is met.
- H4: Rokoko glove grip poses retarget cleanly to the SOMA finger chain via joint names, since both use 4-joint chains with a leaf. Test: load one FBX in Blender, map joints, compare.

## 10. Next steps (cheap, ordered)
1. On the Mac, `pip install py-soma-x` in a scratch venv; load `SOMAHandLayer(hand_type="right", lod="low")`; dump vertices, faces, weights and joints to NPZ. Confirm forearm and influence count.
2. Pull Drillimpact arms (CC0), key a throw and a spin on them as a placeholder while the SOMA path is validated.
3. Download a Rokoko glove pack only if grip reference is wanted. Read its EULA first.
4. Do not request BONES-SEED access unless a specific need appears, given the licence terms.

---

**Method limits:**
- I could not read gated HF files or Git-LFS BVH contents, so no per-channel finger check was possible.
- I did not install or run anything.
- I did not read the Rokoko or Mixamo full terms, only the pages cited.