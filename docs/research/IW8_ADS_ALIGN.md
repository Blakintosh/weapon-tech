# How MW2019 (IW8) places the gun in ADS, and a BO3 translation (2026-10-11)

Static only: the IW8 Xbox One Test build with its PDB (`E:\JDRIVE\Modding\Tools\IDA\IW8_xbone`, disassembled with
`work\disfunc.py`), plus a headless decompile of BO3 Enhanced `0x14126D750`. [V] = read in the disassembly,
[I] = inferred, [?] = needs an in-game test. IW8 addresses are RVAs in `1-game_test.exe`.

## Verdict

IW8 does not rely on each ADS animation putting every sight on the eye. The animation brings a shared reference bone
(`tag_align_gun`) to the eye, and the code then **measures the sight bone in the viewmodel's bind pose and shifts the
whole gun by the difference**, per frame, eased by the ADS fraction. Swapping an optic therefore re-centres itself, and
the eye relief (how far back the gun sits) is a per-weapon / per-attachment number (`adsAlignOffset`,
`adsForwardOffset`), not something baked into animations. BO3 has none of this: its gun placement is the animation
plus three global dvars [V]. The same computation can be added at the existing `CG_CalculateWeaponPosition` hook.

## 1. The IW8 pipeline (`CG_Weapons_CalculateMovement 0x1DF00E0`)

All of these write a gun-space offset that is added to the viewmodel origin (`cg+0x4A338`, then
`CG_SetViewModelPose 0x1DE18D0` adds it to the view origin). The caller's third argument is the viewmodel basis
(`tmat43`), used to rotate gun-local vectors into view space.

| step | function | what it adds |
|---|---|---|
| 1 | `CG_CalculateWeaponMovement_FovCompensation 0x1DCE8F0` | hip only: `cg_gun_fovcomp_x/y/z` (-6, 0, 0) x `CG_View_CalcFovCompensation` (below). Fades to 0 at full ADS. |
| 2 | `cg_gun_x/y/z` | dvar nudges (0 by default). |
| 3 | `CG_CalculateWeaponMovement_ProceduralAdsMovement 0x1DCF710` | **forward/up eye relief**: `(WeaponDef.adsForwardOffset + attachment forwards) * ease` along the gun's forward axis, `(WeaponDef+0x320 + attachment ups) * ease` on view Z. `ease = 0.5 * (1 + sin((adsFrac - 0.5) * pi))`. Attachments override or blend (sine-weighted by the hybrid-scope fraction) with the base values. |
| 4 | `CG_CalculateWeaponMovement_GetAdsOffset 0x1DCEC40` (x2 for hybrid scopes, blended by the hybrid fraction), gated by `cg_enableAdsAlignOffset` (true) | **sight alignment** (section 2). |
| 5 | `CG_CalculateWeaponMovement_GetFOVXOffset 0x1DCF2D0` | ADS only: shifts the gun sideways by `zoomFovXOffset` (per zoom level, blended through reload) so a wide-FOV zoom doesn't push the sight off-centre. |

`WeaponDef` fields [V, `type_WeaponDef.txt`]: `adsForwardOffset +0x31C`, `+0x320` (named `adsRoll` in the PDB but applied
as an up offset), `adsAlignEnabled +0x681`, `disableTagAlignX +0x682`, `adsAlignOffset +0x684` (vec3),
`adsAlignOffsetLerpType +0x690`, `adsAlignLerpType +0x694`. Attachments carry the same block in `AttADSSettings`
(`+0xC1..+0xD4`), selected by `BG_GetAdsAlign 0x10E1510`, which blends two settings with the hybrid fraction and
**negates Y** of the offset on the way out.

## 2. The sight alignment (`GetAdsOffset`)

Bones come from `DObjGetBasePoseMatrix` (the model's bind pose, not the animated one), so there is no frame lag [V]:

- `A` = `tag_align_gun` (scr_const +0x6CC), the reference point the ADS animation brings to the eye.
- `S` = `tag_reticle_attach` (+0x1874); for a hybrid scope `S` = lerp(`tag_reticle_attach`, `tag_reticle_attach2`
  (+0x1878), sine-ease of the hybrid fraction). No `tag_align_gun` or reticle tag: the tag part is skipped.

```
offset = R * ( adsAlignOffset * ease(adsFrac, adsAlignOffsetLerpType)
             + [A - S, with x zeroed if disableTagAlignX] * ease(adsFrac, adsAlignLerpType) )
```

`R` is the viewmodel basis; `ease` is `BG_CalculateEaseMotionFactor 0x10D74F0`, nine curves (linear, sine, smoother-step,
cubic/quartic/expo in and out). So with defaults the sight ends up exactly where the reference tag was: left/up and
depth are all taken from the model, and `disableTagAlignX` keeps the animation's forward distance instead.
`adsAlignOffset` is the designer's trim on top. The two ease types let the lateral/vertical glide and the depth
move run on different curves.

## 3. Things that matter for scopes

- **The sight is placed by geometry, not by the zoom.** FOV is separate: `CG_View_ADSZoomFov`, plus an optional second
  projection for the gun (`depthHackZoomFov`, `BG_ShowViewModelInDualFOV`). Position and zoom never feed each other
  except through `zoomFovXOffset` (step 5).
- **Hip FOV compensation** (`CG_View_CalcFovCompensation 0x1D9A010`): `clamp((clamp(fov, cg_fov_default_nocomp, cg_fov_comp_max)
  - default) / (max - default)) * (1 - adsFrac)`, times `cg_gun_fovcomp`. Already modelled in `bo3_vmfov.h`.
- **Depth is a free parameter per weapon.** For a sniper the eye relief is what makes the scope look big or small, so
  it sits in `adsForwardOffset` and the attachment's `AttADSSettings`, not in the animation.

## 4. What BO3 does today [V]

`CG_CalculateWeaponPosition 0x14126D750(cg, placement, ang)` (Enhanced; retail `0x1199C80`):
- rotates the incoming view-space offset by the view basis (`cg+0x2E7794..`), adds the kick / slide terms,
- adds the global dvars `cg_gun_x/y/z` along forward/left/up and BO3's own hip FOV pull,
- no read of any bone or of the weapon's sights. The ADS pose is entirely the ADS animation.

`placement+0x10..0x18` is the view-space offset (forward, left, up). Everything in `bo3_sway.h`, `bo3_vmfov.h` and
`bo3_scopeview.h` (`scopeview_back`) already adds to it through the hook chain.

## 5. Translating it to weapon-tech

### Option A: per-weapon trim, no bones (small, safe)
A cfg line per weapon, `ads_align=<weapon>,fwd=,left=,up=[,ease=]`, added to `placement[4..6]` scaled by an eased ADS
fraction. This is IW8's step 3 and the `adsAlignOffset` term, and it is what `scopeview_back`/`forward=` already is for
one number. It fixes "this sight sits too close / too far / off-centre" per weapon, and the ease curve lets the depth
move later than the lateral move. No engine reads beyond the ADS fraction.

### Option B: measured sight alignment (what IW8 actually does)
Per frame at the `CalcWeaponPosHook`, for the held weapon with an `ads_align` entry naming a sight bone `S`
(e.g. the scope's tag, `tag_reticle`-like; the BO3 name must be found in the model, [?]) and a reference point `A`:

1. Read `S` (and `A`, which can be the eye itself: the camera-space origin) in view space from the viewmodel skeleton.
   BO3 builds the skeleton **after** the gun is placed, so the live bone lags one frame. IW8 avoids that with the bind
   pose; BO3's ADS pose is animated, so the bind pose is wrong. Use the live bone and remove what we applied last frame:
   `err = S_view(prev frame) - applied_prev - target`, `applied = -err * ease`. This is a fixed-point iteration with
   gain 1: it converges in one frame at steady ADS and tracks the animation smoothly, as long as `applied_prev` is
   subtracted (otherwise it cancels itself and oscillates).
2. Zero the forward component (IW8's `disableTagAlignX`) unless a depth target is given; then
   `target = (0, 0, depth)` in view space and the forward term pulls the sight to that eye relief.
3. Add `applied` to `placement[4..6]`, eased by the ADS fraction with the chosen curve.

`bo3_ik.h` already has everything for the read: `IkBone(dobj, name)` (`DObjGetBoneIndex`), the viewmodel DObj, the
`DObjAnimMat` array at `DObj+0x58` and the calculated-bits at `+0xC8`. The measurement should run after
`DObjCalcSkel` (the hook in `bo3_ik.h`) and be stashed for the next `CalcWeaponPosHook`, like the sway hook does with
its state. Needs: bone name -> hash (the IK code has the hashing), a one-frame latch, and a reset on weapon switch.

### Scope-specific payoff
- `scopeview` currently takes `back=` and `forward=` numbers by hand per weapon. With B the eyepiece is placed from the
  measured scope tag, so `forward` / `back` become eye relief in real units and survive a re-rig.
- The lens size on screen is a function of the eye relief, so computing it from `S` (rather than a hand-tuned
  `cover=`) removes the "peephole" mismatch noted in `EXTRACAM_SCOPE.md`.
- Same code works for iron sights and red dots (centre the front post / dot on the eye line) with no per-weapon
  animation edits, which is the point of IW8's design.

### Recommended order
1. Option A, with the IW8 ease curves (nine functions, all closed form, copy from `0x10D74F0`). One cfg key family,
   a few dozen lines at the existing hook; verify on a sniper in the harness with a screenshot at full ADS.
2. Option B behind `ads_align_mode=measure`, default off, starting with the scope bone only. Check first that the
   skeleton read really lags exactly one frame and that `applied_prev` removal converges (log `err` for 60 frames).
3. Feed B's eye-relief number into `scopeview` in place of `cover=`.

## Open questions [?]
- The BO3 viewmodel sight bone names (scope / reticle / sight). `ModelBones` or the harness's bone dump will say.
- Whether the ADS animation in BO3 already bakes in a per-weapon depth (then B's forward term must start from the
  measured value, not zero).
- `WeaponDef+0x320` is labelled `adsRoll` in the PDB but is used as an up offset here; harmless, just don't trust the name.

## 6. Gun FOV: how IW8 separates it, and where BO3 could (2026-10-15)

IW8 [V]: `RefdefView` carries `fov` (tanHalfFovX/Y at +0x00) and `depthHackFov` (+0x3C). `GfxViewParms` is 0x180 bytes
(view, projection +0x40, viewProjection +0x80, inverse +0xC0, `GfxCamera` +0x100 with the tan FOV at camera+0x30/0x34 and
zNear at +0x48). `R_GetDepthHackViewParms 0x2252EC0` copies the camera block, **overwrites the tan FOV with the camera's
depthHackFov** and re-runs `R_SetupPerspectiveViewProjectionMatrices`: the gun's lists are drawn with a genuinely
different projection. The near-clip toggle (`R_ChangeDepthHackNearClip 0x238C160`) only flips the `isDepthHack` code
constant. Which weapons get it: `CG_View_ShouldRenderGunAtDifferentFov 0x1DA4EF0` (a camera FOV override, or the
weapon's `zoomSettings` depthHack FOV > 0, or `cg_fov_viewmodel >= 1`, or dual-FOV sync).

BO3 Enhanced [V unless marked]:
- `R_SetupViewParms 0x141DE3510(refdef, viewParms, flag)` builds one projection from refdef `+0x78/+0x7C`: viewParms
  `+0x40` (1/tanX, 1/tanY), `+0x80` (the same scale with the z range, `100000 / (100000 - near)`), `+0x180` (a copy of
  `+0x40`), then `0x141DD52B0` turns them into three view-projection products (`+0xC0`, `+0x100`, `+0x1C0`) and inverses.
  No depth-hack variant exists, and the refdef has no second FOV pair.
- Depth hack is a shader affair: code constants `zNear` (index 0x15), `adsZScale` (0xB0) and `isDepthHack` (0xD4),
  next to `viewMatrix` / `projectionMatrix` / `viewProjectionMatrix` (names at 0x142ECE9E0..). Neither the setter of
  `isDepthHack` nor where the depth-hack lists bind the view-projection constant is found yet [?].
- So a true independent gun FOV in BO3 means swapping the projection constants when the backend starts the depth-hack
  lists (0, 1, 14, 15, 21..23), i.e. the BO3 counterpart of `R_GetDepthHackViewParms` + `R_ChangeDepthHackNearClip`:
  scale entries `[0][0]` and `[1][1]` by `tan(world/2) / tan(gun/2)` in the matrix those lists use. The current
  `vmfov` forward shift stays the safe fallback.

Next step for that: find the writer of code constant 0xD4 (`isDepthHack`) in the BO3 backend: it is the place where the
lists switch, and the neighbouring code constant writes show which matrix they read.

### 6.1 Where the BO3 seam search stands (2026-10-15)

Looked for the writer of code constant `isDepthHack` (0xD4) and for the list-start switch statically. Dead ends:
- The shader code-constant name table (`zNear` 0x15, `adsZScale` 0xB0, `isDepthHack` 0xD4, entries 0x20 bytes: name ptr, index,
  0, 0) is data only; no `mov reg, 0xD4 / call` setter exists, so the writer addresses the constant array by
  displacement or through a source-type switch.
- The draw-list names (`GBUFFER_DEPTH_HACK` .. at 0x1430FA7D0) are a name table with no reader to follow.
- IW8's version is `R_ChangeDepthHackNearClip` (flag bit in `GfxCmdBufSourceState.renderFlags`, float in
  `input` slot 3, three version counters). BO3 has no vblendvps and a different state layout, so a signature scan
  for it matched hundreds of small functions.
Cheaper ways in, none done: a RenderDoc capture of an ADS frame (the harness supports `--renderdoc`) to read the
projection constants the gun's draws actually bind, then a write watch from the DLL on the matching source-state slot.

## 7. How MW decides the gun's FOV, with real MW2019 data (2026-10-16)

Code [V] (`CG_View_CalcFov 0x1D99BE0`, `CG_GetViewFovBySpace 0x1D96510`, `CG_View_GetEffectiveFOVForWeapon 0x1DA06E0`):
two FOV spaces, `Scene` (the world) and `DepthHack` (the gun). Each weapon / optic has `zoomSettings.scene` (3 ADS FOVs,
lerp type, `adsZoomInFrac` / `adsZoomOutFrac`) and `zoomSettings.weapon` (the gun's own `adsZoomFov` and fracs). A gun
FOV <= 0 means the gun follows the scene FOV. `cg_dualViewScopeFOV` (63) is only the gun's fallback for a dual-FOV
optic that has no gun FOV. The zoom runs over the last `inFrac` of the ADS fraction: `t = (ads - (1 - inFrac)) / inFrac`.

Data, from the MW2019 weapon / attachment dumps (`E:\JDRIVE\Modding\Tools\mwweapons`, 2679 attachments); scene / gun FOV in
degrees, cg_fov's convention (hip 65):

| optic | dual FOV | scene | gun | scene / gun in-frac |
|---|---|---|---|---|
| ar_galima base (iron sights) | no | 50 | -1 (= scene) | 0.6 / -1 |
| minireddot / reflex | no | -1 (inherits the weapon's) | 45..50 | -1 / 1.0 |
| holo | no / yes | 40 | 33..45 | -1 / 1.0 |
| acog_* | yes | 25..32 | 26 (23..26) | 0.7 / 1.0 |
| hybrid_thermal / hybrid_west | yes | 30 | 23..29 | 0.7 / 1.0 |
| snprscope_* | yes | 12..23 | 13..24 | 0.6..0.8 / 0.6..1.0 |
| vzscope_* (2 zoom levels) | yes | 32, 19 (or 22, 10) | 25 | 0.6 / 1.0 |
| thermalvz | yes | 22 / 10 | 13..17 | 0.6 / 0.6 |

What it says:
- **The gun is within a few degrees of the world's FOV** (about 0..4 deg narrower, i.e. 0..13% larger on screen), never
  the fixed 63. Stock BO3, where the gun shares the world's projection, is already close; the gap is a small extra
  magnification of the gun, and the in-frac timing.
- **The main view in MW's dual optics still zooms** to the scene FOV (ACOG 25..32, sniper 12..23); only the lens shows more.
- BO3's ports already carry this: Galima's variant focal length is 20 mm = 2 atan(7 / (20 * 0.75)) = 49.9 deg, MW's 50;
  India's 34 mm = 30.7 deg, an ACOG-like 30. BO3 FOV comes from the focal length (refdef tan ~ 1 / focal), absolute like MW's.
  So `scopeview_hipfov=1` (main view at the hip FOV while aimed) is **not** MW; MW keeps the scene zoom.
- weapon_tech: `scopeview_mainfov=<deg>` (per weapon `mainfov=`) sets the absolute main-view FOV at full ADS from the
  weapon's focal length (`focal = hipFocal * hipTanY / (0.75 tan(fov/2))`); use the optic's `scene.adsZoomFov0`.
  Tested on India (hip refdef tan 0.719): asked 63, got tan 0.455 against 0.460 (lens table / focus breathing, about 1%).
  The earlier 63 was the wrong reference (the gun-less fallback).
- Not done: the gun's own FOV (`weapon.adsZoomFov`, needs section 6's projection or `vmfov`'s shift per weapon), the
  in-frac timing, f-stop (MW's dual view keeps `hipFstop` / `hipFocusDistance` for the main view: `GfxDualViewScopeState`;
  BO3's refdef f-stop at ADS, e.g. India f/9, blurs the surroundings, Galima's third level f/3.8) [?].

### 7.1 Galima parity check (ar_galima_kar_zm against iw8_ar_galima_mp.json, 2026-10-16)

| parameter | MW2019 | BO3 port | |
|---|---|---|---|
| ADS FOV (scene) | 50 deg | focal 20 mm = 49.9 deg | match |
| gun FOV | -1 (follows the scene) | follows the world | match |
| FOV blend | linear in FOV degrees, sine ease | the same shape (fits at 0.87..0.99 of the ADS fraction to < 1 deg) | match |
| zoom window | `CG_GetWeaponZoom`: only weapons with a scope overlay (`BG_UsingSniperScope` = overlay set) use `adsZoomInFrac` / `OutFrac`; every other weapon zooms over the whole ADS | 0.5 / 0.4 (variant +0x250 / +0x254) applied to all weapons | **differs** |
| ADS in / out | 280 / 300 ms | 283 / 283 ms | ~match |
| ADS DOF | f/30, focus 15 (reload f/25, 20) | f/24, f/24, f/3.75 per zoom level, `lensMin/MaxFocalLength` 14.64 (the 65 deg hip lens) | close |
| sight alignment | `adsAlignEnabled`, offsets 0 (tag alignment only), `adsForwardOffset` 0 | from the ADS animation | n/a |

The window is the one real difference. Measured on the port (hip refdef tanY 0.719, ADS 0.341): at ADS fraction 0.62 the FOV
is still 84.6 deg (MW would be 61.8), 0.69 -> 74.4 (58.3), 0.75 -> 68.4 (55.5), 0.87 -> 55.3 (52.6). So BO3 zooms late and
fast; MW zooms across the whole transition. `scopeview_zoomin=1` / `scopeview_zoomout=1` (or `zoomin=` / `zoomout=` on the
`scopeview=` line) set the window live on the variant (`scopeview=ar_galima_kar_zm,0,1.8,zoomin=1,zoomout=1` plus
`scopeview_hipfov=0`); with it the port was at tanY 0.450 at 0.53 (MW 0.497), 0.416 at 0.64 (MW 0.441), 0.359 at 0.88
(MW 0.359). The harness machine was loaded (Cordycep running), so only a handful of frames per ADS were sampled; treat the
mid-transition numbers as +-3 deg. The permanent fix is in the port: AutoPort should write `adsZoomInFrac` / `OutFrac` = 1
for weapons whose MW `zoomSettings` are not a scope overlay, and the scoped ones keep the MW values.
`scopeview_debug=1` now logs `ads / tanY / focal / fstop` every frame of the transition, and the variant floats after the optics.
