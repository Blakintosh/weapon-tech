// The retail exe's addresses (BlackOps3.exe Steam build 24784313, SizeOfImage 0x1D75BC00, TimeDateStamp 0x6A7B6355).
//
// Mapped 2026-10-03 from a runtime dump of the Arxan-decrypted image against the Enhanced IDB (for the previous retail
// exe, 0x1D74B000 / 0x693D731E); per-item evidence and register contracts are in the author's mapping notes. Ported
// 2026-10-04 to the current exe by diffing the two decrypted retail dumps function by function: 97% of functions are
// identical apart from relocated operands, and everything here moved by +0 or -0x6C0 (each one checked in the dump).
// Each header keeps its Enhanced values as the default; ApplyRetailAddresses() overwrites them once, before anything is
// installed. Everything here is still checked against the code at install time (the same shape checks as on Enhanced,
// with retail's bytes where the compile differs), so a wrong value fails closed with a log line.
#pragma once

namespace
{
	void ApplyRetailAddresses()
	{
		// ---- core (bo3_additive.h) --------------------------------------------------------------------------------------
		kUpdateViewWeaponAnim = 0x45D480;  // obfuscated state machine at the top, as on Enhanced: never wrap it
		kAfterUpdateCall = 0x44B460;       // call at 0x44B45B in CG_UpdateViewModelAnims (0x449B40)
		kSetGoalWeight = 0x22CC500;
		kGetInfoIndex = 0x22C8C80;         // (tree, node) wrapper over the (node, root info) worker 0x22C8CA0
		kXAnimInfo = 0x17DF81E0;
		kSyncTime = 0x22CCEF0;
		kWeaponVariants = 0x19BF4310;
		kVariantCount = 0x19BF5314;        // NOT table-0x10 on retail: table+0x1004
		kSLTable = 0x505D2D0;
		kClipSlotWeapon = 0x266E030;
		kClipEmpty = 0x266EC30;
		kMeleeOwnGun = 0x2677777;          // in BG_GetMeleeWeapon 0x2677720
		{
			static const uint8_t ctx[] = {0x83, 0xB8, 0xCC, 0x15, 0x00, 0x00, 0x00};  // cmp dword [rax+15CCh], 0
			memcpy(kMeleeCtx, ctx, sizeof(ctx));
			kMeleeJzRel = 0xC5;
		}
		kEmptyRaiseCall = 0x2665E60;
		kEmptyDropCall = 0x265B3A0;
		kDObjGetBoneIndex = 0x22C4240;
		kSLGetString = 0x12D7B40;          // (text, user, type): SlString passes type 3
		kXAnimInfoRef = 0x22CC584;         // lea r9, XAnimInfo (in XAnimSetGoalWeight)
		kSLTableRef = 0x12D7184;           // mov rax, [SL table]
		kVariantCountRef = 0x267119A;      // mov edx, [variant count] in the registration block
		kGetViewmodelWeapon = 0x2657770;
		kGetViewmodelWeaponCall = 0x45EE32;

		// ---- view / gun / fire / kick return (bo3_additive.h) -----------------------------------------------------------
		kCallCalcWeaponPos = 0x117C290;    // in CG_AddViewWeapon 0x117A710; (cg, placement, ang) as on Enhanced
		kCalcWeaponPos = 0x1199C80;
		kCallViewAxis[0] = 0x10AE259;      // retail has ONE AnglesToAxis call in CG_CalcViewValues (both paths reach it)
		kCallViewAxis[1] = 0;
		kCallViewAxisCount = 1;
		kCallFireRecoil = 0x11BBBD1;       // in CG_FireWeapon 0x11B9F40
		kFireRecoil = 0x26599B0;
		kAnglesToAxis = 0x224E620;
		kAxisToAngles = 0x2248780;
		kKickCopy = 0x10C170B;             // call setter 0x132DED0 (getter + the three kickAngles stores; returns clientActive)
		kKickSetter = 0x132DED0;
		kClientActiveGetter = 0x71BD0;     // obfuscated: only checked (inside the setter), never called or wrapped
		kCallAfterKickCopy = 0x10C1729;    // -> 0x11D7520 (cg, ps, ..); rax = clientActive, rcx = cg
		kAfterKickCopyTarget = 0x11D7520;
		kKickAdsScaleCheck = 0x26597E9;    // in helper 0x26597E0(ps)
		kGetWeaponDef = 0x2670E50;
		kFinishMoveAngles = 0x134075F;     // the same bytes as Enhanced
		kTwinGetterCall = 0x612FDD;        // the twin kickAngles copy in 0x6114A0: call setter ... call 0x11D7520
		kTwinCopyCall = 0x612FFF;
		kTwinCopyTarget = 0x11D7520;

		// ---- perf: registration + tree build (bo3_perf.h) ----------------------------------------------------------------
		kRegisterBlock = 0x267119A;
		kRegisterCall = 0x26711B2;
		kSetupVariant = 0x2671FE0;
		kTreeBuild = 0x444C80;
		kTreeBuildInner = 0x444BB0;
		kTreeBuildCalls[0] = 0x119BF71;    // weapon change
		kTreeBuildCalls[1] = 0x1281623;    // respawn
		kGetVariantDef = 0x26712E0;

		// ---- slots (bo3_slots.h) -----------------------------------------------------------------------------------------
		kSlotGroupTable = 0x2F289E0;
		kSlotGroupLoopEnd = 0x444B7B;      // in 0x444AB0 (retail split the group loop out of the inner build)
		kSlotGroupLoopEndField = 0xC;
		kSlotBaseLoop = 0x444C17;
		kSlotRootInit = 0x444BED;
		kSlotRootInitFn = 0x22C6010;
		kSlotCreateStores = 0x22C774B;     // in XAnimCreate 0x22C7720
		kSlotEnsureInfo = 0x22C5CEB;

		// ---- inspect + akimbo + HUD (bo3_inspect.h, bo3_inspect_hud.h) ---------------------------------------------------
		kInsSite = 0x44B446;               // 21 bytes, then the call at 0x44B45B
		kInsCallUpdate = 0x44B45B;
		kInsKeyCatchers = 0x5359BC4;
		kInsKeyCatchersRef = 0x133D333;
		kInsIsDualWield = 0x267AAF0;
		kInsDualWieldWeapon = 0x26762A0;
		kInsAkLastAnim = 0x460A71;
		kInsAkCmpAnim = 0x460A78;
		kInsAkSetNode = 0x460AE9;
		kInsAkIdle = 0x459C86;             // in the left idle function 0x459C30 (+0x12: the 0A8h store)
		kInsAkLeftState = 0x26585D1;
		kInsAkIsDualCall = 0x460A90;
		kInsAkDualCall = 0x459C54;
		kInsAkClipCall = 0x459C5F;         // -> clip-ammo helper 0x266D5E0, which calls the clip weapon fn at +0xC
		kInsAkClipAmmo = 0x266D5E0;
		kInsHudRoots = 0x1626C03C;
		kInsHudRootsAccessor = 0x200CEE0;
		kInsHudCreateModel = 0x200C840;    // (parent, path): the two extra arguments are ignored
		kInsHudSetInt = 0x200D590;

		// ---- interrupts + interrupt_empty_melee (bo3_interrupt.h) ---------------------------------------------------------
		kIntPmWeapon = 0x265F720;
		kIntPmWeaponSites[0] = 0x265F6AE;  // in 0x265F690: hand 0
		kIntPmWeaponSites[1] = 0x265F6BF;  //                hand 1
		kIntAnimToNode = 0x267B390;        // takes a 5th (byte) argument, passed as 0
		kIntNodeTimes = 0x325F550;         // all 197 entries identical to Enhanced's
		kIntNode41TimeFn = 0x26785F0;
		kIntIsSegmented = 0x267AFF0;
		kIntPostMeleeEmptyCall = 0x2664275;  // in PM_Weapon_CheckForReload 0x26641E0

		// ---- segmented reloads (bo3_segreload.h) ---------------------------------------------------------------------------
		kSrBeginReload = 0x265B6C0;
		kSrLoopBegin = 0x265D160;          // reads its first argument (pm) on retail
		kSrLoopDone = 0x26655C0;
		kSrStartDone = 0x26658C0;
		kSrReloadEmptyTime = 0x26785F0;
		kSrIsSegmented = 0x267AFF0;
		kSrBeginSites[0] = {0x26644D8, kSrBeginReload};
		kSrBeginSites[1] = {0x26620DF, kSrBeginReload};
		kSrLoopSites[0] = {0x265B9E2, kSrLoopBegin};
		kSrLoopSites[1] = {0x2665983, kSrLoopBegin};
		kSrLoopSites[2] = {0x2665822, kSrLoopBegin};
		kSrLoopDoneSites[0] = {0x265FBC4, kSrLoopDone};
		kSrLoopDoneSites[1] = {0x266096D, kSrLoopDone};
		kSrStartDoneSites[0] = {0x265FBB1, kSrStartDone};

		// ---- IK (bo3_ik.h; its DObj anchors are a retail table in InstallIk) ------------------------------------------------
		kDObjCalcSkel = 0x22C0480;
		kCallSkelCalcBone = 0x1ABB5C;
		kCallSkelCalcPose = 0x99DA09;

		// ---- viewmodel nodes (bo3_vmnodes.h): the tree build's count into XAnimCreateAnims 0x22C7790 -----------------------
		kVnAllocImm = kVnMemsetImm = 0;    // no size immediates: the callee computes size and memset from the count
		kVnCountImm = 0x444D2E;            // mov edx, 0C5h at 0x444D2D, then call 0x22C7790 (in the tree build 0x444C80)
		kVnXAnimCreate = 0x22C7720;
		kVnFindAsset = 0x1420EF0;
		kVnRate = 0x44F210;                // base rate split out into 0x44D660 (reads entry +0x10 the same way)
		kVnRateCalls[0] = 0x45B9E6;        // in 0x45A170
		kVnRateCalls[1] = 0x45A147;        // in 0x45A0B0 (inline in CG_UpdateViewWeaponAnim on Enhanced)
		kVnRateCalls[2] = 0x44B53D;        // in CG_UpdateViewModelAnims 0x449B40

		// ---- scripted reloads (bo3_screload.h; the reload-begin sites are segreload's kSrLoopSites) ----------------------
		kSrlClipSize = 0x266D8A0;
		kSrlAmmoWeapon = 0x266E0D0;        // not its neighbour 0x266E030 (kClipSlotWeapon)
		kSrlPerkMods = 0x2678200;
		kSrlDelayDone = 0x266A220;         // reads pm on retail (byte [pm+2ACh]): the hook passes it through
		kSrlDelayDoneSites[0] = 0x266590D; // in StartDone 0x26658C0
		kSrlDelayDoneSites[1] = 0x2665631; // in LoopDone 0x26655C0
		kSrlNeedsRechamber = 0x2658A00;

		// ---- toggle-ADS kept through a reload (bo3_screload.h): the getter calls before each clear of clientActive+0x7C ---
		// Retail clears it on the reload button (down and up, in the button handler 0x12F7xxx and the +usereload / -usereload
		// handlers) and in its cgame reload event, through the setter 0x1326F80 (lc, value) instead of inline as Enhanced
		// does (the call at 0x77CA07, the same compare-and-test as Enhanced's 0x859A8A). leaveads (0x12F7EE5) stays.
		kSrlToggleSetterCall = 0x77CA07;
		kSrlToggleSetter = 0x1326F80;
		kSrlClGetter = 0x71BD0;            // obfuscated: only ever jumped to with the engine's return address
		{
			static const uintptr_t calls[] = {0x12F73FD, 0x12F747D, 0x131BB44, 0x131BB94};
			static const uint32_t at[] = {0x28, 0x25, 5, 5};
			for (int i = 0; i < kSrlToggleSites; i++)
				kSrlToggleClearCalls[i] = calls[i], kSrlToggleClearAt[i] = at[i];
		}

		// ---- gestures (bo3_gestures.h) -------------------------------------------------------------------------------------
		kGesSLGetStringOfSize = 0x12D8830;
		kGesSLFree = 0x12D7800;
		kGesRebind = 0x22CBBA0;            // plain code
		kGesRebindSites[0] = 0x22BE26D;    // jne rel32 in DObjSetTree 0x22BE260 (Enhanced's two inlined copies call it here)
		kGesRebindSites[1] = 0x22BCE6A;    // call, DObj init
		kGesRebindSiteCount = 2;
		kGesSetDvarFn = 0x435EC0;          // CSC builtin table entry 0x325F450 (hash 0x6C1294B8)
		{
			static const uint8_t first[] = {0x40, 0x57, 0x48, 0x81, 0xEC, 0x40, 0x08, 0x00, 0x00};  // push rdi; sub rsp, 840h
			memcpy(kGesSetDvarFirst, first, sizeof(first));
			kGesSetDvarLen = sizeof(first);
		}
		kGesScrGetConstString = 0x12EB210;
		kGesNumParams = 0x512D2B8;         // scrVmPub 0x5124840 + 0x8A40 + 0x38
		kGesStackTop = 0x512D2A0;          //                              + 0x20
		kGesVmWeapon = 0x2657770;          // the same head as Enhanced (F6 41 18 02 74 1B)
		kGesBgLo = 0x25F5B50, kGesBgHi = 0x2685160;
		kGesBgLo2 = 0x160000, kGesBgHi2 = 0x168000;  // the two low BG callers (0x160702, 0x167CF6) and no other caller
		kGesDObjSite = 0x119BFA8;          // in the weapon change 0x119A1D0; r8 (tree) is loaded just before
		kGesDObjCall = 0x119BFB8;
		kGesDObjCreate = 0x20F3D40;        // obfuscated: only reached through its call
		{
			static const uint8_t args[] = {0x48, 0x8D, 0x4D, 0x90, 0x45, 0x8B, 0xCF, 0x41, 0x0F, 0xB7, 0xD6, 0x44, 0x89, 0x64, 0x24, 0x20};
			static const uint8_t lea[] = {0x48, 0x8D, 0x4D, 0x90}, cnt[] = {0x41, 0x0F, 0xB7, 0xD6};  // rbp-70h; r14w
			memcpy(kGesDObjArgs, args, sizeof(args));
			kGesDObjArgsLen = sizeof(args);
			memcpy(kGesDObjModelsLea, lea, 4);
			memcpy(kGesDObjCountLoad, cnt, 4);
		}

		// ---- LUI crosshair models (bo3_reticle.h): one wrapper call per quad, a stretch-pic for the centre --------------
		kRtShouldDraw = 0x6E9C90;
		kRtShouldDrawSite = 0x6D062A;      // in CG_DrawCrosshair 0x6CEC00 (its other caller, 0x13D6EEA, isn't hooked)
		kRtCenterAds = 0x6CCBC0;
		kRtCenterAdsSite = 0x6D59F5;
		kRtApplyRect = 0x13E4D90;          // no calls inside the crosshair parts on retail
		kRtRotatedPic = 0x6F00E0;
		kRtGetSpread = 0x26575E0;
		kRtModelNodes = 0x16293160;        // not right after the roots table, as it is on Enhanced
		kRtSetReal = 0x200D5E0;
		kRtSetString = 0x200D630;
		kRtCentrePic = 0x1320D60;          // (placement, x, y, z, w, h, horz, vert, s0, t0, s1, t1, color, material, image)
		kRtCentrePicSite = 0x6D79B4;       // in CG_DrawReticleCenter 0x6D6030
		kRtQuad = 0x6F0360;                // (placement, x, y, z, w, h, horz, vert, angle, color, material, image)
		{
			static const uintptr_t cook[] = {0x6D9662, 0x6D96B1, 0x6D972E, 0x6D9786, 0x6D97F3, 0x6D9854, 0x6D98C4, 0x6D993F};
			static const uintptr_t sides[] = {0x6DB6C0, 0x6DB72D, 0x6DB790, 0x6DB7F9};  // top, right, bottom, left
			for (int p = 0; p < kRtParts; p++)
				kRtApplyCount[p] = kRtRotatedCount[p] = kRtQuadCount[p] = 0;
			memcpy(kRtQuadSites[kRtCookOff], cook, sizeof(cook));
			kRtQuadCount[kRtCookOff] = static_cast<int>(std::size(cook));
			memcpy(kRtQuadSites[kRtSides], sides, sizeof(sides));
			kRtQuadCount[kRtSides] = static_cast<int>(std::size(sides));
		}

		// ---- slide (bo3_slide.h) ------------------------------------------------------------------------------------------
		kSlImageSize = kRetailImageSize;
		kSlUpdate = 0x1692C0;
		kSlEndCheck = 0x168F50;
		kSlCanSlide = 0x1683A0;
		kSlCheckJump = 0x25FCE10;
		kSlFriction = 0x2613540;
		kSlAccelerate = 0x260ECD0;
		kSlCmdScale = 0x26113D0;
		kSlSprintOk = 0x2615E60;
		kSlStepSlide = 0x2620A20;
		kSlMoveScale = 0x2672DE0;
		const uintptr_t slideCalls[] = {0x261F477, 0x169300, 0x169342, 0x1692F1, 0x261A3B2, 0x2614971,
		                                0x261A42D, 0x261A6D0, 0x261168F, 0x2617D87, 0x261A773};
		const uintptr_t slideTargets[] = {kSlUpdate, kSlEndCheck, kSlCanSlide, kSlCheckJump, kSlCheckJump, kSlCheckJump,
		                                  kSlFriction, kSlAccelerate, kSlCmdScale, kSlSprintOk, kSlStepSlide};
		static_assert(std::size(slideCalls) == std::size(kSlSites), "one retail call site per Enhanced one");
		for (size_t i = 0; i < std::size(kSlSites); i++)
		{
			kSlSites[i].call = slideCalls[i];
			kSlSites[i].target = slideTargets[i];
		}

		// ---- dive to prone (bo3_dtp.h) ------------------------------------------------------------------------------------
		kDtpAnimEvent = 0x25DA500;
		kDtpPlaySound = 0x1035B10;
		kDtpFallCall = 0;
		kDtpCrashLand = 0x2611A30;  // still calls the emptied Dtp_AdjustDamage
	}
}
