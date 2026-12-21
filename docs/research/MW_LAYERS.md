# MW layers: additive sprints and per-hand pose layers

What MW2019 / MWII do with the sprint and attachment poses, what BO3 does instead, and how `bo3_mwlayers.h` maps one
onto the other. Config: CONFIG_REFERENCE section 19.

## IW8 (MW2019) and IW9 (MWII)

**Sprint.** The viewmodel plays `walk_to_sprint`, `sprint_loop` (+ `sprint_offset_additive`) and `sprint_to_walk` as
additive layers on top of whatever base anim is playing. The base keeps the idle (or a rechamber, a reload), so a sprint
doesn't need its own copy of the gun's pose and a gun's idle motion carries through.

**Poses.** Two additive layers in the viewmodel tree:

| Node | Holds | Hand |
|---|---|---|
| `fingers_left_root` 117 -> 118 | `pose_l_<attachment>` (foregrip, angled grip, launcher, ...) | support |
| `fingers_right_root` 119 -> 120 | `pose_r_<stock>` | firing |

Each is a one-frame pose clip. `BG_CalcFingerPoseWeights` sets the weight per frame: for every weighted base clip, its
`fingers_{in,out}_{start,end}_{left,right}_hand` curve at the clip's time (a clip without the notes = 1), averaged by the
clip's weight. `PlayAdditiveFingerPoseAnims` eases to that with a 0.1 s goal. So a reload whose support hand leaves the
foregrip has a fingers-out window, and the pose drops off and comes back with it. The weapon plays the same clips in
every configuration; only the pose layers change.

**IK** solves after the poses. Its target tag is picked per configuration, in priority order: `_akimbo`, `_foregrip`
(forceForegripIK), `_shotgun`, `_launcher`, `_robotic`, then plain `tag_ik_loc_le` / `tag_ik_loc_ri`. Its weight comes
from `ik_{in,out}_{start,end}_{left,right}_hand` notes the same way. MW2019 and MWII use the same note names. IW8 itself
errors on zero-length or inverted windows (`start >= end`); BO7 puts `*_out_start` and `*_out_end` on frame 0 for "off
from the start", so weapon_tech extends IW8's ramp rules with an end-wins hold rule on shared frames. MW4
rechambers carry only `fingers_*` notes for the firing hand's trip to the bolt, and AutoPort treats those as its IK
window too.

## BO3

The sprint is three whole-pose anims (ps anims 60 / 61 / 62, empty twins 64 / 65 / 66; viewmodel nodes in 72 / 75, loop
73 / 76, out 74 / 77). The sprint state is at `ps+0x8C`: 11 in, 12 loop, 13 out. BO3 stops writing the sprint anims while
the weapon is busy (a reload or a rechamber during a sprint), and after a busy state it goes 58 -> 59 -> loop.

There are no pose layers, so ports bake the pose into a separate clip set per configuration
(`vm_<gun>_<token>_<clip>`): one more copy of every clip for each attachment that moves a hand.

## weapon_tech

`bo3_mwlayers.h` claims one additive root over three leaves for the sprint and one root over one leaf per hand for the
poses (bo3_vmnodes.h pools `MwSprint` / `MwPose`, the roots via `VnClaimRoot`), binds the cfg's xanims into them, and
each frame, after the engine's anim update and before the IK:

- **Sprint**: the leaves take the engine's sprint nodes' weights (in / loop / out, either twin). In and out take their
  node's time, mapped past frame 0 (`(1 + t (n - 2)) / (n - 1)`). The loop runs its own phase, because its node plays
  the idle. The root weight is the sum, times the line's weight. Inactive leaves are held at 0.0011, not 0: an info under
  0.001 is freed, and rebuilding it costs a rebind.
- **Poses**: the weight per hand is `bo3_ik.h IkFingerWeights`: the IW8 average over the base leaves, eased over
  `mw_pose_blend`. It is multiplied by `1 - baked`, where `baked` is the base weight share of `mw_pose_baked=` clips.
  That share follows the engine's crossfade at once: a baked fire anim starts instantly, and easing it would double the
  pose for 0.1 s on every shot. The leaf is held on its last frame.
- **IK** runs after. A pose root counts as base only while it is fully on (`g_ikPoseW`); calibration waits for that.

**The ADS leaves.** BO3 keeps an ADS leaf (nodes 173..175; `ads_down` held at its end at the hip) at weight 1 beside
every base anim. It carries no notes, so it would read as "pose on / IK default" and halve every average. Both the IK and
the fingers averages skip it (`IkSkipAdsLeaves`).

## The additives

The BO3 linker's `"type" "additive"` subtracts frame 0 per bone, so frame 0 is the reference and frames 1..N play.

- Sprint: frame 0 is the gun's idle frame 0 (dual wield: the right idle for the right arm, the left idle for the left,
  since `vm_<gun>_r_idle` / `_l_idle` each move one arm and the two-handed sprint moves both), then every frame of the
  baked sprint clip. The out ends on the idle, so it lands on no offset.
- Pose: 2 frames. Frame 0 is the base idle. Frame 1 is the base idle with that hand's joints taken from the
  configuration's idle. Left = `j_*_le*`. Right = every other joint that differs, including the gun tags, since the gun
  hangs off the firing hand.

For a gun already ported with baked sets (`tools/gen_mw_layers.py`, `J:\mw19work\sprints\tools\karelia_mw_layers.py`),
the set's clips go back to the base clips where the base has the same clip. "The same" means the same length and the
same motion of every joint against its own frame 0, so a pose composed onto it doesn't count as a difference. A clip
with no base twin (a mag variant's reload) or a different one (a launcher set's fire) keeps its own and is listed in
`mw_pose_baked=`. A set whose fire isn't the base fire is a mode of its own (an underbarrel launcher) and only gets the
sprint. A skeleton over the linker's 255-bone limit can't carry an xanim. The MP7's base skeleton has 284 bones, so its
additives use the gun's PaP skeleton; its own base clips fail that way too.
