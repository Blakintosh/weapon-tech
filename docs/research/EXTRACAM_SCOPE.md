# Scope as a second view: BO3 extracam research (2026-10-10)

Headless IDA on the Enhanced exe; static only, nothing run in game. [V] = verified in the disassembly or
decompile, [I] = inferred, [?] = needs an in-game test. Addresses are Enhanced (base 0x140000000). Raw dumps and
IDA scripts: the session scratchpad `extracam\` folder.

## Verdict

Extracams can be the scope's second view. Every frame has the main view plus at most one extracam view [V]. Each
extracam renders into a fixed-size target that materials sample as `extracamTexture1..4` [V]. The extracam draws
before the main view in the same frame, so the lens samples this frame's image [V]. It doesn't re-render the sun
cascades: it binds the main view's sun shadow map, probably the previous frame's [I]. It's a full second deferred
render at the target's size, so "cheap" comes from a small target and a narrow frustum.

## 1. Architecture

### State [V]
cg is decrypted from `qword_149B25A20`, 0x342720 bytes per local client. 4 extracams per client, array at
**cg+0x2D8AE0**, 0x168 bytes each, initialised by `0x14060A780` (65 deg FOV, entity 1023, size -1).

| entry | cg (entry 0) | meaning |
|---|---|---|
| +0x00 vec3 | 0x2D8AE0 | origin, copied each frame from the camera entity's lerp origin (centity+0x40) |
| +0x0C vec3 | 0x2D8AEC | angles (centity+0x4C) |
| +0x18 int | 0x2D8AF8 | camera entity number; 1023 = unused |
| +0x1C float | 0x2D8AFC | FOV in degrees (cg_fov convention) |
| +0x20 / +0x24 | 0x2D8B00 / 0x2D8B04 | target width / height (default 1224 x 750) |
| +0x28..+0x15F | 0x2D8B08.. | xcam playback; +0x44 = active xcam index |
| +0x160 ptr | 0x2D8C40 | target image `cg%d:extracam%d` |

- cg+0x2D9080: the extracam that renders this frame. cg+0x2D9084: byte, some extracam active.
- cg+0x2D8820: this frame's image list (the renderer reads it as refdef+0x1A6B30).
- playerState `extraCam[4]` at ps+0xA00 (cg+0x11B2B0, 48 bytes each), written by GSC `ExtraCamAnimScripted`.

### Target size [V]
`0x1406012F0`, on `SetExtraCam`:
- No size: 1224 x 750; width only: h = 750w/1224; height only: w = 1224h/750.
- An existing `cg%d:extracam%d` image is reused at its old size (`0x141D7FC00`).
- Otherwise `0x141D7F6A0(w, h, format 24, flags 3, name)`, from a pool at `unk_150013CC0` (0x200 entries) that only
  reuses an entry with the same size, format and flags.
- `ClearExtraCam` frees it (`0x140602C00`). The size is fixed for the extracam's life.

### Material binding [V]
- Techsets `include/extracam_base` and `specialty/extracam` allow `mc/`, `mcs/` and `wc/` materials.
- `CodeTexture("extracamTexture1".."4")` = code textures 0x24..0x27; `extraCamParam` = code constant 0xC4.
- Bound by `0x141DD54D0` from the cg+0x2D8820 list; an inactive slot gets `qword_1486EFA98`.
- `0x140613E60` builds the list: active if the entity is valid or an xcam plays, and the entry has an image.

### Frame flow [V]
Per-client frame `sub_141477550`:
1. `CG_DrawActiveFrame 0x1411C01A0` (at 0x14147768E). Near its end:
   - `0x140605D70` (at 0x1411C96B1): copies entity poses into the entries, picks the next extracam round-robin.
   - `0x14060A870` (at 0x1411C96B8): decides whether an extra pass is needed.
   - `0x140613E60` (at 0x1411C96CF): builds the image list.
   - Main submit `0x1406E82D0`: when an extra pass is pending it builds the extra view, registers it as stream view
     slot 1 (`0x1415D1C10`), and adds its frustum planes (`0x141D81900`) to the main view's culling.
2. If the extra pass is needed, `0x1411C9940` (at 0x1414776EB):
   - saves the main refdef (`0x14060F1C0`)
   - `R_ClearScene(extra=1)` (`0x141DE2ED0`) keeps the scene entity lists, so the extracam draws the main view's
     entities
   - `0x141174C40(lc, 0)` (at 0x1411CB46A) builds the extra view. Mode 8 (extracam) via `0x1405D0810`, mode 9
     (dualRenderADS) from the eye; FOV from `0x1406044A0`, size from `0x14060D940`
   - `0x140612500` (at 0x1411CB488) fills the target descriptor
   - `0x1406EDA30` (at 0x1411CB62C) calls `R_RenderExtraCamScene 0x141DE4020`, which calls `R_RenderScene 0x141DDF580`
   - restores the refdef (`0x140610B60`)
- View mode from `0x140599A80`: 6, 7, 8 = extracam, 9 = dualRenderADS.
- Backend `0x141D46D30`: extracam view first, then main, each through `0x141D4E220`
  (loop 0x141D46D90..0x141D46DDE). One extracam per frame; several active ones share frames round-robin.

### Render-target sets [V]
`0x141DD1890(w, h)` keeps 8 size slots, each a full copy of ~110 scalable targets (gbuffer etc.).
- A matching size returns the slot and stamps it with the frame number; otherwise it evicts and allocates the chain.
- Slots 1..7 unused for more than 10 frames are freed.
- The extracam's slot follows its own w/h; the main view's follows resolution x r_sceneResolutionMultiplier.

## 2. Driving extracams

### CSC client-entity methods (table 0x1431178F0) [V]
Names matched by hash against retail.exe strings.

| method | function | effect |
|---|---|---|
| `SetExtraCam(idx[, w[, h]])` | 0x140432C40 | entry's entity = self, creates the image |
| `SetExtraCamFocalLength(idx, mm)` | 0x140434530 | FOV from a focal length |
| `ClearExtraCam()` | 0x140435E20 | frees the image, entity = 1023 |
| `PlayExtraCamXCam(...)` | 0x140437690 | plays an xcam |
| `StopExtraCamXCam()` | 0x140438F40 | stops it |

No builtin sets origin, angles or size afterwards: the camera follows its entity.

### GSC [V]
`ExtraCamAnimScripted(player, idx, xcam, time, origin, angles)` 0x141B48D50, `EndExtraCamAnimScripted` 0x141B48DE0;
`scene_shared.gsc` uses them for `extraCamSwitcher1..4`.

### Stock users [V]
- MP `mp/_multi_extracam.csc`: in-level monitors from `extracam1..4` structs, so extracams already render in game.
- Frontend: character, outfit and weapon-icon renders.
- ZM: `zm/gametypes/_globallogic.gsc:2247` has `//thread _multi_extracam::init();` commented out; no other user.
- No engine-side mode gate seen.

### dualRenderADS [V]
- Weapon field at weaponDef+0xE6D. `0x140588800` returns true when it's set and ADS >= 1, giving mode 9.
- The extra view is the unbobbed eye at `cg_fov`; the main view keeps the ADS zoom (the reverse of MW2019).
- The descriptor has no target image and nothing seen reads the result [?]; possibly unfinished.
- 0 in all source GDTs. Don't set it on the scope weapon: it forces the extracam FOV to cg_fov.
- Side note: weaponDef+0xEBF is `isSniperWeapon` (bo3_additive.h treats it as the ADS-kick quartering flag).

### Frontend example [V/I]
Lua requests a job; a CSC `CodeCallback_ExtraCamRender*` callback stages models and a script_origin and calls
`SetExtraCam`; `0x1413951E0` advances the job; the backend copies the result into the UI image (`0x141D45560`);
script gets `render_complete_%u_%u`.

## 3. What an extracam render does

**CG side [V]:** no second CG frame (no entity adding or animation); it only builds and submits the view, reusing
the main view's DObjs.

**Renderer front end [V]:**
- Own culling, light picking and draw lists (`0x141DB98E0` -> `0x141DB6E10`).
- Main view only: spot/omni shadow lists (`0x141DEC520`), `0x141D83040`, `0x141E01EF0`.
- Sun shadow mode (viewInfo+0x304): main 3, extracam 2 (`0x141DDD1B0`). Only 3 builds and renders cascades
  (0x141DE0958, 0x141D898C4, gbuffer 0x141D5CB72). Any non-zero mode binds the map (near 0x141D5CE57).
- The extracam renders first, so the map it samples is the previous frame's [I]; whether the lookup matrices
  match it [?].
- LOD scales with target height and view tangents: a small target and narrow FOV pick lower LODs.

**Backend [V]:**
- Full gbuffer, lighting, transparency and FX.
- Off for the extracam (flag viewInfo+0xB24C8): TAA history and jitter (`0x141D6DD20`, `0x141D6DCC0`,
  `0x141D6DDB0`, `0x141D66110`, `0x141DDC6C0`), `0x141D65290`, `0x141D4DAB0`, `0x141D4DCA0`, the group
  0x141D4C090..0x141D4D3C0, and cached sun lists 81..83.
- Ends with `0x141D69720(view, 4)`, then a blit into the target (`0x141DEF480` + `0x141D517A0`).
- DOF and motion blur on the extracam [?].

**Dvars:** none are extracam-specific for resolution, LOD or shadows.

| dvar (hash) | global | default | role |
|---|---|---|---|
| r_zfar (0xD58C7539) | qword_1486BF748 | ? | far plane, both views |
| cg_fov (0x64197457) | qword_143823F08 | ? | mode-9 extra view FOV |
| unnamed float (0x00D31D5F) | qword_1486BF830 | ~1.0 (1..5?) [I] | extra-view aspect; 1.0 = square frustum |
| unnamed (0x427F1538) | qword_143B06B40 | ? | FOV for extra views other than modes 8/9 |
| unnamed bool (0xC641BDDE) | qword_1486BF210 | ? | kill switch for the extracam pass |
| unnamed bool (0xBAE3C620) | qword_1486BF618 | ? | debug cull-view freeze |
| r_sceneResolutionMultiplier (0xBB27457F) | qword_1486BF608 | 100 (50..200) | main view only |

## 4. Gotcha: CG functions that check their caller

Most CG functions decrypt `qword_149B25A20` (or `xmmword_149B25B30[lc]`) along paths that depend on the PEB and on
the caller's return address: above 0x160000000, below 0x140000000, or whether the byte at retaddr-5 is `0xE8`. Seen
in 0x140432C40, 0x140605D70, 0x140612500, 0x14060A870, 0x141174C40, CG_CalcFov 0x1405AFA30, 0x140599B00,
0x1406E63C0, 0x1406E82D0 and others.

Calling one from DLL code (return address 0x7FF...) takes the wrong path: a garbage pointer or an endless loop
(matches weapon_tech's 0x140599B00 spin [I]).

Safe pattern: point an existing `E8` call site at a stub, do the work there without calling these functions, then
restore registers and tail-jump to the original, so it sees the game's call site as its return address. Renderer
functions (`0x141DD1890`, `0x141D7F6A0`, `0x141DE3510`, R_RenderScene) don't check and can be called directly.

## 5. Hook points

- **(a) Scope camera every frame: easy to moderate.** Redirect `E8 @0x1411C96B8` (call to `0x14060A870`); write
  entry 0's origin (cg+0x2D8AE0), angles (+0x2D8AEC) and FOV (+0x2D8AFC), then tail-jump. This runs after the pose
  copy and before the stream registration, the cull union and the extracam pass. The main refdef is final there
  (origin cg+0x131D78, axis cg+0x131D94).
  - Pose: the eye with the main axis (exact at full ADS), or gun placement x the scope tag offset (a live tag read
    lags a frame, as the viewmodel skeleton is built later [I]).
  - Anchor: a CSC script_origin with `SetExtraCam(0, N, N)` (stock path), or the DLL writes the local clientNum as
    the entity and creates the image itself with `0x141D7F6A0(N, N, 24, 3, "cg0:extracam0")` [I, test].
  - Exact tangents or aspect: a late redirect of `E8 @0x1411CB488` sees the extra view in the refdef (origin +0x88,
    axis +0xA4, tangents +0x78/+0x7C, FOV +0x84). Too late for the stream and cull copies.
- **(b) Main view FOV unzoomed while ADS: easy.** Set adsZoomFov1..3 to the world FOV, or overwrite refdef
  +0x78/+0x7C/+0x84 in the existing CalculateWeaponPosition hook. CG_CalcFov is caller-checked (section 4).
- **(c) Culling cost: mostly free.** The extracam frustum comes from its FOV, so a 5-15 deg scope culls hard and LOD
  drops with it. The cull union adds nothing while the scope frustum is inside the main one. A per-view far plane
  needs a patch between `0x1411CB488` and R_SetupViewParms `0x141DE3510`; field offset [?].
- **(d) Main view's sun shadow: already happens.** Checking the stale map lines up is moderate (test 2).
- **(e) Viewmodel inside the scope view: moderate.** The shared scene lists mean the gun's depth-hack lists may
  draw in it [?]. Cheapest: camera at the objective lens; otherwise skip the depth-hack lists when viewInfo+0xB24C8
  is set.

## 6. r_sceneResolutionMultiplier [V]

- Int at 0x141D97A5A: default 100, range 50..200, `qword_1486BF608`, settings name "ResolutionPercent". Also set by
  graphics presets (0x141DA9620) and safe mode (50, 0x141DAA490).
- Each frame `0x14116FCD0` picks the main RT-set slot from `0x141DD1890(w*m/100, h*m/100)`, rounded to 8.
- Changing it claims a new slot and allocates a full RT chain (the hitch); the old slot goes after 10 unused frames.
- No path renders a smaller scene inside a fixed target; the refdef viewport is only for splitscreen.
- The extracam ignores it.

## 7. Other gotchas

- **RT-set eviction:** an extracam rendered only while ADS loses its slot after 10 hip frames, and the next ADS
  reallocates it (hitch). Keep it rendering, or call `0x141DD1890(N, N)` each frame.
- **One extracam per frame:** MP monitors or UI render jobs would share frames with the scope.
- The pass borrows the main refdef and restores origin, angles, axis, tangents and FOV, but not width, height or the
  RT slot (the next frame resets those).
- `dword_14A333F50` is forced to 0 during the pass; meaning [?].
- A lens visible in its own extracam view reads its own target and shows black [I].
- Mode 7 (`0x140583F70`) also forces an extra pass, probably a killstreak or remote camera [?].
- Retail RVAs (graph match, not checked by hand): `0x141174C40` -> 0x10AE3C0, `0x1406044A0` -> 0x4DAE30,
  `0x140588800` -> 0x4F4260, `0x141DD1890` -> 0x1CD0EF0, `0x14060A870` -> 0x4F5AF0, `0x140599A80` -> 0x4FEEB0.

## 8. Implementation path

1. **Prototype, no DLL.** In CSC, spawn a script_origin, `SetExtraCam(0, 512, 512)`, `SetExtraCamFocalLength`, and
   each frame set origin/angles from `GetCamPos(lc)` / `GetCamAngles(lc)` (one frame of lag). Put an `mc/` lens
   material on `specialty/extracam` (extracamSelect = 1) and set adsZoomFov near hip. Proves the image, the binding
   and the cost.
2. **DLL driver.** Redirect 0x1411C96B8 to a stub that writes the scope pose and FOV, then tail-jumps; keep the RT
   set alive at hip.
3. **Main FOV:** in the asset or the existing hook.
4. **Polish:** aspect/tangents (late redirect at 0x1411CB488, or the aspect dvar), keep the viewmodel out, custom
   lens shader (reticle, vignette, parallax) sampling extracamTexture1.

## 9. In-game tests

1. **Cost:** frame and GPU time at 256^2 / 512^2 / 1024^2 x 5 / 15 / 30 deg, hip vs ADS; backend view renders per
   frame (expect 2); RT-set slot of both views (refdef+0x24).
2. **Sun shadow in the scope:** present, lags a frame while strafing, offset? Log viewInfo+0x304 for both views.
3. **Viewmodel** in the scope view, camera at the eye vs at the objective.
4. **Aspect:** refdef +0x78/+0x7C at 0x1411CB488 and the 0x00D31D5F dvar; stretch with a non-square target?
5. **Hitch:** first ADS after more than 10 hip frames, with and without the RT-set refresh.
6. **Anchor:** with the local clientNum as the entity, cg+0x2D9084 = 1 and cg+0x2D9080 = 0?
7. **Format 24:** washed out or dark vs the main view (sRGB)?
8. **Streaming:** distant textures sharp in the scope (stream slot 1)?
9. **dualRenderADS = 1** on a test sniper: what appears?
10. **ZM:** does `SetExtraCam` work from a ZM CSC script, with no other extracam active?

## 10. In-game prototype results (2026-10-11)

zm_repl prototype (bo3-harness `a96a6ff`, `43fd817`): a CSC script_origin with `SetExtraCam(0, N, N)` follows the
player camera; a 2D LUI panel (techset `blak_uie_extracam_plain`) shows extracamTexture1.

- It works: right view, right magnification, renders every frame. Stock `uie_extracam` samples by screen position
  (tiles on a plain panel), hence the custom techset.
- Cost on zm_repl (uncapped, ~±0.1 ms noise): 256^2 and 512^2 within noise at 30/100/300 mm; 1024^2 +0.7 / +0.2 /
  +0.05 ms. A narrow scope culls hard. Karelia still to measure.
- **"Black" shaded surfaces were a display artefact, not missing lighting.** The extracam target is linear HDR and a
  2D draw comes after the tonemap. RenderDoc PickPixel on the lit buffers: shaded pillar faces 0.05 (main) vs
  0.014..0.07 (extracam), the same per unit albedo. With exposure + Reinhard + gamma in the panel shader they look
  right with no engine patches. A real lens (3D material in the main view) gets the main view's tonemap for free.
  The patches tried on the way (scene-struct fill 0x141DE4134, sun mode 3 0x141DDD51A, probe accept 0x141DB878B /
  0x141DB87E4, cull flags 0x141DDFF21, shadow-light list 0x141DE15ED) are not needed for this; they do change
  constants (e.g. numRefProbes 0 -> 1) and may matter for exact parity later.
- The extracam's sun-shadow constants (splitPinTransform FLT_MAX, sun shadow tree unset) are still empty in mode 2;
  copying the main view's viewInfo+0x1440..0x1F10 block after 0x141E069A0 (only call at 0x141DDF7F4) would give the
  scope correct sun shadows if they turn out to be visibly wrong.
- RenderDoc works on Enhanced: `bo3h boot --preload <renderdoc>\renderdoc.dll`, then scripts/rd_trigger.py,
  rd_cbdiff.py, rd_savetex.py, rd_pick.py in bo3-harness. The game build has no D3DPERF markers; the tiled deferred
  lighting is the DispatchIndirect run (most tiles in CS 5b010863...), extracam passes before the main view's.

## 11. Native resolution, no main-view zoom, exterior resolution (2026-10-11)

In zm_repl with the india (720p harness window).

**The hip-FOV restore never worked.** Writing the refdef tangents (+0x78/+0x7C/+0x80/+0x84) at the decision call
(0x1411C96B8) only changes the crosshair spread. Test: scaling them by 0.5 in hip doubled the crosshair gap, and the
world and the gun stayed the same. The frame's projection is already built by then: the main submit's viewparms copy
(0x141DE37A0) doesn't even read +0x78. The earlier "hip FOV kept" result (section 10) came from the log, not the
picture. Section 5 (b)'s "overwrite refdef +0x78/+0x7C/+0x84" is wrong for the same reason.

**What zooms the view: the weapon variant's focal length [V, in game].**
- ADS optics live on the weapon variant at +0x22C: {focal length mm, f-stop} for zoom levels 1..3
  (`adsZoom1..3_focalLength` / `_fStop`; the india: 34/24, 34/24, 34/9).
- CG_CalcFov turns the focal length into the FOV.
- Refdef +0x3C: focal length (hip 9.55 at the 720p default FOV, ADS 34). +0x44: f-stop (9 at ADS). +0x4C: focus
  distance (100). +0x1CC..+0x1D8: DOF ranges. +0x0C / +0x10: the scene width / height.
- scopeview sets the three focal lengths to the hip one (times `scopeview_adszoom`) while the weapon is held, and keeps
  the originals for the lens. The engine then gives the hip FOV at full ADS (refdef tan 0.719, focal 9.55) for the
  world and the gun.
- The DOF keeps the weapon's f-stop and focus distance, so the blurred world around the scope remains.
- The gun stays at its hip size on screen, so the eyepiece is small at full ADS (lens radius ~0.14 of the screen
  height, from 0.5). The lens material's full-ADS size (`cg03_w`) must match it, or the exit pupil stays a peephole
  (debug views 6 and 7 added to the shader to set it).

**Native resolution.** The lens shader maps the extracam one texel per scene pixel around the screen centre: uv =
(position - screen / 2) x distortion / target size + 0.5, and black past the target's edge.
- The DLL sizes the square target from the scene height (`scopeview_cover`, default 0.6, rounded to 8). Its FOV is
  then the weapon's ADS view / zoom over size / height half screen heights, with tan ~ 1 / focal length from the hip
  view.
- A 3x crop shows 1-pixel stair-steps on edges, with no upscale blur; the earlier 512^2 target over 1.6 screen
  heights was ~3.4x magnified at 1080p.
- No TAA in the extracam, so edges alias.
- One pool image per size, cached (the pool has no free).

**Exterior at lower resolution, interior native: done (`scopeview_adsres`, bo3_scopeview_res.h).**
- **The frame** (RenderDoc at 70%, 1280x720):
  - everything up to the post composite (event 4024) runs at scene size;
  - one full-screen draw (pixel shader "3325") upscales the R11G11B10 post output into the display-size RGBA8
    target;
  - the HUD draws after it, at display size.
- **Multiplier:** at full ADS the `r_sceneResolutionMultiplier` read at +0x11715D4 (call 0x1423A2AA0, the dvar int
  getter) is redirected to a stub that returns the ADS percent. The next call, 0x141DD1890(w*m/100, h*m/100),
  picks the render-target set (refdef +0x0C/+0x10 hold the display size). The client thread also calls
  0x141DD1890 each frame for the size not in use, so neither set is freed (switching costs one ~16 ms frame
  against ~9 ms).
- **D3D:**
  - The device is at 0x1486F0DB0 and the immediate context at 0x1486F0DB8. The renderer records on contexts with
    per-object vtables (heap), so hooking a vtable caught nothing.
  - Its DrawIndexedInstanced calls are five `call [reg+0A0h]` sites (+0x1DC6A35, +0x1DC6F7B, +0x1DEDA6E,
    +0x1D45CFD, +0x1D6B9EA, reached from the gfx state +0x40B8). Each becomes `call stub` + nops, and the stub
    jumps to the hook with the same arguments.
  - The lens draw is the one with the extracam's view at t12. It is replayed with opaque blending and no depth
    into an RGBA16F target at scene size, and again at display size (viewport and scissor scaled, t0 swapped for a
    display-size texture so the shader's screen size is the display's).
  - After the upscale draw (learned by its render target and input sizes and formats), a full-screen pass blends
    2 x src x dst with src = (native / scene-size bilinear)^(0.75/2.2) / 2 where both replays have alpha 1, else
    0.5. Then both targets are cleared.
  - Full ratio over-sharpened (Laplacian 10.3 vs native 7.5), since TAA softens the engine's own upscaled lens;
    0.75 gives 8.4.
- **Lens mapping:** the lens maps the target by the screen height (`cg04_z` = cover), so it is right at any scene
  size.
- **Measured** (720p zm_repl, full ADS, RenderDoc EventGPUDuration summed):

  | | 100% | 50% |
  |---|---|---|
  | Frame GPU time | 2.89 ms | 2.42 ms |
  | Main gbuffer draw | 0.21 ms | 0.07 ms |
  | Tiled lighting dispatch | 0.08 ms | 0.03 ms |

  Lens sharpness: native 7.5, 50% upscaled 4.0, 50% put back 8.4. The world around it: 11.1 -> 3.4.
- **The extracam is now the most expensive single draw** (event 199, 0.27 ms at 432^2): the next thing to look at
  for cost.

**Asset loop note:** `bo3h relink` only links. GDT edits need `gdtdb.exe /update` first (from Git Bash:
`MSYS_NO_PATHCONV=1`, or `/update` becomes a path). Shader edits are picked up by the link alone.

## 12. Artifacts and the gun in the scope view (2026-10-11)

**Diamond and block artifacts with scopeview_adsres.** The composite divided the native lens replay by a
scene-size replay, bilinearly upscaled. That replay has no TAA, so its 2x2 blocks came through, inverted, onto smooth
gradients.
- The composite now divides by the native replay's own Gaussian blur, at ~0.75 scene pixels (9x9 taps, lens pixels
  only), and the scene-size replay is gone.
- Strength is `scopeview_adsdetail` (default 0.7; recompiled live). Lens sharpness at 50% (mean absolute Laplacian):
  native 9.3, 0.8 -> 11.2, 1.0 -> 12.9. Smooth walls show no pattern.

**The gun flickering into the scope.** Reproduced in an ADS burst: during the india's bolt cycle the gun and scope
body fill much of the scope view, with the camera 24 units ahead.
- In the extracam the viewmodel is drawn with the world, not in the depth-hack lists, so the list-emptying stub at
  0x141DE18EB does nothing for it.
- The camera 60 or 40 units ahead: clean through two fire and bolt cycles.
- Other routes, not taken:
  - hiding the DObj's bones: applied at skinning, once a frame, so it would hide the gun in both views;
  - the cull context's main-view flag (0x141DB9A81, rbp-0x44 -> +0x5C): it gates Umbra light occlusion, not models.
- Default forward is now 40. The trade-off: nothing nearer than that shows in the scope.
- A per-view near plane, or finding where the main view routes depth-hack DObjs, would avoid it.

**The remaining facets were the lens shader's eye relief, not the composite** (present at 100% too, fixed to the lens
UV, not the scene). Bisected with defines:
- With the reticle off: still there. With the vignette off: still there. With the relief off: gone.
- With the relief on but its tube offset forced to 0: gone. So it's the offset, not the texture.
- The offset's frame comes from screen-space derivatives, constant per triangle, and the india's lens mesh isn't
  flat. So the offset jumped per triangle, amplified by the 3-diameter virtual tube.
- The stock thermal_scope vertex shader's tangent and normal outputs don't line up with the lens (dot ~0), so there
  is no smooth frame to use instead.
- Fix: with weapon_tech's ADS fraction, the offset fades out over the last quarter of the raise; at full ADS the eye
  is centred.
- The texture itself (model_export/tbd/iw8/common/images/i_weapon_ads_scope_lens_r.png, 1024^2, BC4 "compressed")
  has faint block steps baked into its near-black tail from the IW8 rip; they didn't show here.

**The composite now replaces the lens** instead of multiplying in detail:
out = native x blur(engine) / blur(native), with both blurs over ~1.25 scene pixels, in display-linear. That's read
from a copy of the upscale target. The engine's upscale blocks and the scene-size aliasing of the pupil edge don't
survive, and the engine's tonemap still sets the look.
