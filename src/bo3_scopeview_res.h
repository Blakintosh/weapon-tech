#pragma once
// Scope view: the world at a lower resolution while aimed, the scope view still at native resolution
// (scopeview_adsres=<percent>, Enhanced only, off by default). Included by bo3_scopeview.h, which drives it.
//
//   Engine side: at full ADS with a scopeview weapon, the r_sceneResolutionMultiplier read in the per-frame view setup
//   (0x14116FCD0: call 0x1423A2AA0 at +0x11715D4, then the render-target set 0x141DD1890(w * m / 100, h * m / 100))
//   returns <percent> instead: the main scene, post and all, renders smaller and the engine's own upscale (a full-screen
//   draw into the display-size target) brings it back. Both sizes' render-target sets are asked for every frame, so
//   neither is freed after 10 unused frames and switching doesn't allocate (no hitch).
//
//   That upscales the lens too: it is drawn in the main scene. So the scope view is put back at native resolution in
//   D3D, on the render thread (a DrawIndexedInstanced hook on the game's immediate context, 0x1486F0DB8):
//   - the lens draw (the one draw with the extracam bound at t12) is replayed twice into targets of our own, with
//     opaque blending and no depth: at the scene's size, and at the display's size (viewport and scissor scaled, t0 a
//     display-size texture so the shader's screen size is the display's). Both give the lens's linear colour and its
//     alpha (1 where the lens is opaque, i.e. handed over).
//   - right after the engine's upscale draw (display-size target, a scene-size R11G11B10 input at t0), a full-screen
//     pass multiplies the upscaled image by (native / scene-size-upscaled)^(1/2.2) where both replays have alpha 1:
//     the detail the scene size lost, put back on top of the engine's own tonemapped colour. Elsewhere it multiplies
//     by 1. The HUD draws after it.
//   The lens material's scope view size (cg04_z) must equal scopeview_cover, so the lens maps the target by the
//   screen's height at any scene size (0 = one texel per scene pixel, right at 100% only).
#include <d3d11.h>
#include <d3dcompiler.h>

namespace
{
	int g_svAdsRes = 0;  // scopeview_adsres: percent, 0 (or 100) = off
	float g_svAdsDetail = 1.0f;  // scopeview_adsdetail: how much of the native lens replaces the upscaled one (0 = none)

	constexpr uintptr_t kSvCallResMult = 0x11715D4;  // CG view setup: call the dvar int getter for the multiplier
	constexpr uintptr_t kSvDvarGetInt = 0x23A2AA0;
	constexpr uintptr_t kSvRtSet = 0x1DD1890;      // (w, h) -> render-target set slot, stamped as used this frame
	constexpr uintptr_t kSvD3DContext = 0x86F0DB8; // ID3D11DeviceContext * (immediate)

	int *g_svResOverride;  // in the stub page: the multiplier the stub returns, 0 = the dvar's own
	bool g_svResInstalled;

	// Published by the client thread for the render thread
	volatile int g_svDispW, g_svDispH, g_svXcSize;

	// The renderer's DrawIndexedInstanced calls (call [reg+0A0h] on the context in its gfx state +0x40B8; the contexts
	// have per-object vtables, so the call sites are redirected, not a vtable): each becomes call <stub> + nops, the stub
	// jumps to SvDrawHook (same arguments, same stack), which calls the context's own method
	struct SvDrawSite
	{
		uintptr_t rva;
		uint8_t bytes[7];
		int len;
	};
	const SvDrawSite kSvDrawSites[] = {
	    {0x1DC6A35, {0xFF, 0x90, 0xA0, 0x00, 0x00, 0x00}, 6}, {0x1DC6F7B, {0xFF, 0x90, 0xA0, 0x00, 0x00, 0x00}, 6},
	    {0x1DEDA6E, {0xFF, 0x90, 0xA0, 0x00, 0x00, 0x00}, 6}, {0x1D45CFD, {0x41, 0xFF, 0x92, 0xA0, 0x00, 0x00, 0x00}, 7},
	    {0x1D6B9EA, {0x41, 0xFF, 0x92, 0xA0, 0x00, 0x00, 0x00}, 7}};
	void STDMETHODCALLTYPE SvDrawHook(ID3D11DeviceContext *c, UINT idx, UINT inst, UINT start, INT base, UINT startInst);

	int SvScaled(int v, int m) { return ((v * m) / 100 + 7) & ~7; }  // as 0x14116FCD0 rounds it

	// mov eax, [rip+override]; test eax, eax; jz orig; ret; orig: jmp [rip] -> the getter
	void InstallScopeViewRes()
	{
		if (g_svResInstalled || g_svAdsRes <= 0 || g_svAdsRes >= 100)
			return;
		uint8_t *site = At<uint8_t>(kSvCallResMult);
		int32_t rel;
		memcpy(&rel, site + 1, 4);
		if (site[0] != 0xE8 || site + 5 + rel != At<uint8_t>(kSvDvarGetInt))
		{
			Log("scopeview: no multiplier read at +%zx; scopeview_adsres not installed", kSvCallResMult);
			return;
		}
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return;
		static const uint8_t kCode[] = {0x8B, 0x05, 0, 0, 0, 0,               // mov eax, [rip+x]
		                                0x85, 0xC0,                           // test eax, eax
		                                0x74, 0x01,                           // jz orig
		                                0xC3,                                 // ret
		                                0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};  // orig: jmp [rip]
		memcpy(stub, kCode, sizeof(kCode));
		void *getter = site + 5 + rel;
		memcpy(stub + sizeof(kCode), &getter, 8);
		g_svResOverride = reinterpret_cast<int *>(stub + 0x40);
		*g_svResOverride = 0;
		const int32_t dataRel = static_cast<int32_t>(reinterpret_cast<uint8_t *>(g_svResOverride) - (stub + 6));
		memcpy(stub + 2, &dataRel, 4);
		FlushInstructionCache(GetCurrentProcess(), stub, 0x40);
		void *orig = nullptr;
		if (!RedirectCall(kSvCallResMult, kSvDvarGetInt, stub, &orig, "scopeview: ADS scene resolution"))
			return;
		g_svResInstalled = true;
		Log("scopeview: the world renders at %d%% at full ADS", g_svAdsRes);
		int n = 0;
		for (const SvDrawSite &d : kSvDrawSites)
		{
			uint8_t *at = At<uint8_t>(d.rva);
			if (memcmp(at, d.bytes, d.len) != 0)
			{
				Log("scopeview: draw call at +%zx isn't as expected; left alone", d.rva);
				continue;
			}
			uint8_t *jmp = stub + 0x80 + n * 16;  // jmp [rip] -> SvDrawHook
			jmp[0] = 0xFF, jmp[1] = 0x25;
			memset(jmp + 2, 0, 4);
			void *fn = reinterpret_cast<void *>(&SvDrawHook);
			memcpy(jmp + 6, &fn, 8);
			FlushInstructionCache(GetCurrentProcess(), jmp, 14);
			uint8_t patch[8];
			memcpy(patch, at, 8);
			patch[0] = 0xE8;
			const int32_t r = static_cast<int32_t>(jmp - (at + 5));
			memcpy(patch + 1, &r, 4);
			memset(patch + 5, 0x90, d.len - 5);
			DWORD old;
			VirtualProtect(at, 8, PAGE_EXECUTE_READWRITE, &old);
			memcpy(at, patch, 8);
			VirtualProtect(at, 8, old, &old);
			FlushInstructionCache(GetCurrentProcess(), at, 8);
			n++;
		}
		Log("scopeview: %d draw call(s) redirected for the native scope view", n);
	}

	// Shared main-view scope constants in PerSceneConsts (b1):
	//   +0xC40 (c46) extraCamParam:   (0, 0, ADS fraction, scope view cover fraction)
	//   +0xD20 (c89) extraClipPlane0: (reliefOffsetX, reliefOffsetY, reliefScale, activeFlag)
	//   +0xD30 (c90) extraClipPlane1: (pupilRadius, penumbraWidth, chromaStrength, parallaxScale)
	// Enhanced uses the verified 14-byte zero-store pair at +0x1DDDE8A (inside 0x1DDDC20, main-view branch only).
	// Retail resolves the unique extraCamParam one/zero pair at runtime via ExecSections(), failing closed if count != 1.
	constexpr uintptr_t kSvXcParamStores = 0x1DDDE8A;
	float *g_svXcParam;
	float *g_srlfParam0;
	float *g_srlfParam1;
	bool g_scopeParamsInstalled;

	// Locate the main-view 14-byte zero-store pair writing [baseReg+0xC40] and [baseReg+0xC48] on Retail.
	// Returns the RVA and fills *outBaseReg (0..7, never 4/rsp) and *outRexB (REX.B bit if r8..r15).
	uintptr_t FindRetailScopeParamStores(uint8_t *outBaseReg, uint8_t *outRexB)
	{
		Section secs[8];
		int texts = 0;
		const int n = ExecSections(secs, &texts);
		uintptr_t found = 0;
		uint8_t foundBase = 0, foundRexB = 0;
		int count = 0;
		for (int i = 0; i < n; i++)
		{
			const uint8_t *start = secs[i].start;
			const uint8_t *end = start + secs[i].size;
			// Match mov dword [reg+0xC40], 1.0f (0x3F800000): [REX.B?] C7 (80..87) 40 0C 00 00 00 00 80 3F
			for (const uint8_t *p = start; p + 0x50 < end; p++)
			{
				if (p[0] != 0xC7 || (p[1] & 0xF8) != 0x80 || p[1] == 0x84)
					continue;
				if (memcmp(p + 2, "\x40\x0C\x00\x00\x00\x00\x80\x3F", 8) != 0)
					continue;
				const uint8_t oneBase = p[1] & 7;
				const uint8_t oneRexB = (p > start && (p[-1] & 0xF0) == 0x40) ? (p[-1] & 1) : 0;
				// Within the next 0x60 bytes, look for the matching main-view zero-store pair:
				//   mov [base+0xC40], reg64; mov [base+0xC48], reg64 (14 bytes total)
				const uint8_t *searchEnd = (std::min)(end - 14, p + 0x60);
				for (const uint8_t *q = p + 10; q <= searchEnd; q++)
				{
					if ((q[0] & 0xF8) != 0x48 || q[1] != 0x89 || (q[2] & 0xC0) != 0x80)
						continue;
					if (q[7] != q[0] || q[8] != 0x89 || q[9] != q[2])
						continue;
					if (memcmp(q + 3, "\x40\x0C\x00\x00", 4) != 0 || memcmp(q + 10, "\x48\x0C\x00\x00", 4) != 0)
						continue;
					const uint8_t zBase = q[2] & 7;
					const uint8_t zRexB = q[0] & 1;
					if (zBase == 4 || zBase != oneBase || zRexB != oneRexB)
						continue;
					found = static_cast<uintptr_t>(q - g_base);
					foundBase = zBase;
					foundRexB = zRexB;
					count++;
					break;
				}
			}
		}
		if (count != 1)
		{
			Log("scope_params: retail extraCamParam store pair found %d time(s) (expected 1); not installed", count);
			return 0;
		}
		*outBaseReg = foundBase;
		*outRexB = foundRexB;
		return found;
	}

	void InstallScopeParams()
	{
		if (g_scopeParamsInstalled)
			return;
		uintptr_t rva = 0;
		uint8_t baseReg = 0;  // rax
		uint8_t rexB = 0;
		if (IsEnhancedExe())
		{
			static const uint8_t kExpect[] = {0x4C, 0x89, 0xA0, 0x40, 0x0C, 0x00, 0x00, 0x4C, 0x89, 0xA0, 0x48, 0x0C, 0x00, 0x00};
			if (!FastReadable(At<uint8_t>(kSvXcParamStores), sizeof(kExpect)) ||
			    memcmp(At<uint8_t>(kSvXcParamStores), kExpect, sizeof(kExpect)) != 0)
			{
				Log("scope_params: extraCamParam stores at +%zx aren't as expected; not installed", kSvXcParamStores);
				return;
			}
			rva = kSvXcParamStores;
		}
		else if (IsRetailExe())
		{
			rva = FindRetailScopeParamStores(&baseReg, &rexB);
			if (!rva)
				return;
		}
		else
			return;

		uint8_t *at = At<uint8_t>(rva);
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(at), 0x100));
		if (!stub)
			return;
		// Data slots: 3 x float4 (16-byte aligned) at +0x80, +0x90, +0xA0.
		g_svXcParam = reinterpret_cast<float *>(stub + 0x80);
		g_srlfParam0 = reinterpret_cast<float *>(stub + 0x90);
		g_srlfParam1 = reinterpret_cast<float *>(stub + 0xA0);
		memset(g_svXcParam, 0, 48);

		// Pick scratch register != baseReg (rcx unless baseReg is rcx/r9, in which case rdx).
		const bool useRdx = (baseReg == 1);
		const uint8_t pushOp = useRdx ? 0x52 : 0x51;
		const uint8_t popOp = useRdx ? 0x5A : 0x59;
		const uint8_t loadModRm = useRdx ? 0x15 : 0x0D;  // mov rdx/rcx, [rip+disp32]
		const uint8_t storeRex = static_cast<uint8_t>(0x48 | rexB);
		const uint8_t storeModRm = static_cast<uint8_t>(0x80 | ((useRdx ? 2 : 1) << 3) | baseReg);

		uint8_t *p = stub;
		*p++ = pushOp;
		static const uint32_t kDstOffs[6] = {0x0C40, 0x0C48, 0x0D20, 0x0D28, 0x0D30, 0x0D38};
		static const uint32_t kSrcOffs[6] = {0x80, 0x88, 0x90, 0x98, 0xA0, 0xA8};
		for (int i = 0; i < 6; i++)
		{
			// mov scratch, [rip+disp32]
			p[0] = 0x48;
			p[1] = 0x8B;
			p[2] = loadModRm;
			const int32_t srcRel = static_cast<int32_t>((stub + kSrcOffs[i]) - (p + 7));
			memcpy(p + 3, &srcRel, 4);
			p += 7;
			// mov [baseReg+dstOff], scratch
			p[0] = storeRex;
			p[1] = 0x89;
			p[2] = storeModRm;
			memcpy(p + 3, &kDstOffs[i], 4);
			p += 7;
		}
		*p++ = popOp;
		*p++ = 0xC3;
		FlushInstructionCache(GetCurrentProcess(), stub, static_cast<SIZE_T>(p - stub));

		uint8_t patch[14];
		memset(patch, 0x90, sizeof(patch));
		patch[0] = 0xE8;
		const int32_t rel = static_cast<int32_t>(stub - (at + 5));
		memcpy(patch + 1, &rel, 4);
		DWORD old;
		VirtualProtect(at, 14, PAGE_EXECUTE_READWRITE, &old);
		memcpy(at, patch, 14);
		VirtualProtect(at, 14, old, &old);
		FlushInstructionCache(GetCurrentProcess(), at, 14);
		g_scopeParamsInstalled = true;
		Log("scope_params: installed at +%zx (%s, base %s%d); publishing extraCamParam (+0xC40) and extraClipPlane0/1 (+0xD20/+0xD30)",
		    rva, WtExeName(), rexB ? "r" : "g", static_cast<int>(baseReg));
	}

	void SvSetShaderParams(float ads, float cover)
	{
		if (!g_svXcParam)
			return;
		g_svXcParam[2] = ads < 0.0f ? 0.0f : ads > 1.0f ? 1.0f : ads;
		g_svXcParam[3] = cover;
	}

	void SvSetAdsFrac(float ads)
	{
		if (!g_svXcParam)
			return;
		g_svXcParam[2] = ads < 0.0f ? 0.0f : ads > 1.0f ? 1.0f : ads;
	}

	void SrlfSetShaderParams(float x0, float y0, float reliefScale, float active, float pupilR, float penumbra,
	                         float chroma, float parallax)
	{
		if (g_srlfParam0)
		{
			g_srlfParam0[0] = x0;
			g_srlfParam0[1] = y0;
			g_srlfParam0[2] = reliefScale;
			g_srlfParam0[3] = active;
		}
		if (g_srlfParam1)
		{
			g_srlfParam1[0] = pupilR;
			g_srlfParam1[1] = penumbra;
			g_srlfParam1[2] = chroma;
			g_srlfParam1[3] = parallax;
		}
	}

	// ---- render thread --------------------------------------------------------------------------------------------
	using SvDrawIdxInstFn = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT, UINT, INT, UINT);
	SvDrawIdxInstFn SvOrig(ID3D11DeviceContext *c) { return reinterpret_cast<SvDrawIdxInstFn>((*reinterpret_cast<void ***>(c))[20]); }
	ID3D11ShaderResourceView *g_svLensSrv;  // the extracam's view as the lens binds it (compared by pointer)
	ID3D11PixelShader *g_svUpscalePs;

	struct SvTarget
	{
		ID3D11Texture2D *tex;
		ID3D11RenderTargetView *rtv;
		ID3D11ShaderResourceView *srv;
		UINT w, h;
	};
	SvTarget g_svLo, g_svHi, g_svDummy, g_svBase;
	ID3D11BlendState *g_svOpaque, *g_svMul, *g_svRgb;
	ID3D11DepthStencilState *g_svNoDepth;
	ID3D11RasterizerState *g_svNoCull;
	ID3D11SamplerState *g_svLinear;
	ID3D11VertexShader *g_svVs;
	ID3D11PixelShader *g_svPs;
	bool g_svD3DFailed;

	void SvRelease(SvTarget &t)
	{
		if (t.srv) t.srv->Release();
		if (t.rtv) t.rtv->Release();
		if (t.tex) t.tex->Release();
		t = {};
	}

	bool SvEnsure(ID3D11Device *dev, SvTarget &t, UINT w, UINT h, DXGI_FORMAT fmt, bool rtv)
	{
		if (t.tex && t.w == w && t.h == h)
			return true;
		SvRelease(t);
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = w, d.Height = h, d.MipLevels = 1, d.ArraySize = 1, d.Format = fmt, d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (rtv ? D3D11_BIND_RENDER_TARGET : 0);
		if (FAILED(dev->CreateTexture2D(&d, nullptr, &t.tex)) || FAILED(dev->CreateShaderResourceView(t.tex, nullptr, &t.srv)) ||
		    (rtv && FAILED(dev->CreateRenderTargetView(t.tex, nullptr, &t.rtv))))
		{
			SvRelease(t);
			return false;
		}
		t.w = w, t.h = h;
		return true;
	}

	const char kSvShader[] = R"(
#ifndef DETAIL
#define DETAIL 1.0
#endif
Texture2D<float4> hi : register(t0);    // the lens replayed at the display's size: linear colour, alpha = lens
Texture2D<float4> base : register(t1);  // a copy of the engine's upscaled frame (display-encoded)
Texture2D<float4> lo : register(t2);    // only its size: the scene's
float4 vs_main(uint id : SV_VertexID) : SV_Position
{
	float2 p = float2((id << 1) & 2, id & 2);
	return float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
}
// The lens pixels are replaced by the native replay, brought to the engine's own look by a smooth gain: the engine's
// upscaled lens and the native replay, both blurred over ~1.25 scene pixels (so the upscale's 2x2 blocks and the
// scene-size aliasing of the pupil edge don't survive), give per-channel display-linear / scene-linear.
// out = native x blur(engine) / blur(native). DETAIL mixes it with the engine's own pixel (1 = all native).
float4 ps_main(float4 pos : SV_Position) : SV_Target
{
	int2 p = int2(pos.xy);
	float4 h = hi.Load(int3(p, 0));
	if (h.a < 0.999)
		discard;
	float2 size, scene;
	hi.GetDimensions(size.x, size.y);
	lo.GetDimensions(scene.x, scene.y);
	float sigma = 1.25 * size.y / max(scene.y, 1.0);
	int spacing = max(1, (int)(sigma * 0.5 + 0.5));
	float k = -0.5 / (sigma * sigma);
	float3 sb = 0, sh = 0;
	[loop] for (int y = -4; y <= 4; y++)
		[loop] for (int x = -4; x <= 4; x++)
		{
			int2 o = int2(x, y) * spacing;
			int2 q = clamp(p + o, 0, int2(size) - 1);
			float4 t = hi.Load(int3(q, 0));
			float w = exp(k * dot(float2(o), float2(o))) * step(0.999, t.a);  // lens pixels only
			sb += pow(base.Load(int3(q, 0)).rgb, 2.2) * w;
			sh += t.rgb * w;
		}
	float3 g = (sb + 1e-5) / (sh + 1e-5);
	float3 native = pow(saturate(h.rgb * g), 1.0 / 2.2);
	return float4(lerp(base.Load(int3(p, 0)).rgb, native, DETAIL), 1.0);
}
)";

	using D3DCompileFn = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT,
	                                       ID3DBlob **, ID3DBlob **);
	D3DCompileFn g_svCompile = [] {
		HMODULE dc = LoadLibraryA("d3dcompiler_47.dll");
		return dc ? reinterpret_cast<D3DCompileFn>(GetProcAddress(dc, "D3DCompile")) : nullptr;
	}();
	float g_svPsDetail = -1.0f;  // the strength g_svPs was compiled with (scopeview_adsdetail is live)

	bool SvCompilePs(ID3D11Device *dev)
	{
		char v[32];
		sprintf_s(v, "%.3f", g_svAdsDetail);
		const D3D_SHADER_MACRO defs[] = {{"DETAIL", v}, {nullptr, nullptr}};
		ID3DBlob *ps = nullptr, *err = nullptr;
		g_svPsDetail = g_svAdsDetail;  // tried once per value, even if it fails
		if (!g_svCompile || FAILED(g_svCompile(kSvShader, sizeof(kSvShader) - 1, "scopeview", defs, nullptr, "ps_main", "ps_5_0", 0, 0, &ps, &err)))
		{
			Log("scopeview: composite shader: %s", err ? static_cast<const char *>(err->GetBufferPointer()) : "no d3dcompiler_47.dll");
			return false;
		}
		ID3D11PixelShader *n = nullptr;
		const bool ok = SUCCEEDED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &n));
		ps->Release();
		if (ok)
		{
			if (g_svPs)
				g_svPs->Release();
			g_svPs = n;
			g_svPsDetail = g_svAdsDetail;
		}
		return ok;
	}

	bool SvCreateShared(ID3D11Device *dev)
	{
		ID3DBlob *vs = nullptr, *err = nullptr;
		if (!g_svCompile || FAILED(g_svCompile(kSvShader, sizeof(kSvShader) - 1, "scopeview", nullptr, nullptr, "vs_main", "vs_5_0", 0, 0, &vs, &err)))
		{
			Log("scopeview: composite shader: %s", err ? static_cast<const char *>(err->GetBufferPointer()) : "no d3dcompiler_47.dll");
			return false;
		}
		bool ok = SUCCEEDED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_svVs)) && SvCompilePs(dev);
		vs->Release();
		D3D11_BLEND_DESC b = {};
		b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		ok = ok && SUCCEEDED(dev->CreateBlendState(&b, &g_svOpaque));
		b.RenderTarget[0].BlendEnable = TRUE;
		b.RenderTarget[0].SrcBlend = D3D11_BLEND_DEST_COLOR, b.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_COLOR;
		b.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO, b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
		b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
		ok = ok && SUCCEEDED(dev->CreateBlendState(&b, &g_svMul));
		b.RenderTarget[0].BlendEnable = FALSE;
		ok = ok && SUCCEEDED(dev->CreateBlendState(&b, &g_svRgb));  // plain write, colour only
		D3D11_DEPTH_STENCIL_DESC ds = {};
		ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&ds, &g_svNoDepth));
		D3D11_RASTERIZER_DESC rs = {};
		rs.FillMode = D3D11_FILL_SOLID, rs.CullMode = D3D11_CULL_NONE, rs.DepthClipEnable = TRUE;
		ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rs, &g_svNoCull));
		D3D11_SAMPLER_DESC sd = {};
		sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd.MaxLOD = D3D11_FLOAT32_MAX;
		ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &g_svLinear));
		if (!ok)
			Log("scopeview: composite state objects failed");
		return ok;
	}

	DXGI_FORMAT SvTexInfo(ID3D11View *v, UINT &w, UINT &h)
	{
		w = h = 0;
		ID3D11Resource *r = nullptr;
		v->GetResource(&r);
		if (!r)
			return DXGI_FORMAT_UNKNOWN;
		D3D11_RESOURCE_DIMENSION dim;
		r->GetType(&dim);
		DXGI_FORMAT f = DXGI_FORMAT_UNKNOWN;
		if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
		{
			D3D11_TEXTURE2D_DESC d;
			static_cast<ID3D11Texture2D *>(r)->GetDesc(&d);
			w = d.Width, h = d.Height, f = d.Format;
		}
		r->Release();
		return f;
	}

	// The lens again, into our scene-size and display-size targets
	void SvReplayLens(ID3D11DeviceContext *c, UINT idx, UINT inst, UINT start, INT base, UINT startInst)
	{
		D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
		UINT nvp = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		c->RSGetViewports(&nvp, vp);
		const int dw = g_svDispW, dh = g_svDispH;
		if (!nvp || dw <= 0 || dh <= 0 || static_cast<int>(vp[0].Width) >= dw)
			return;  // the scene is at the display's size: nothing to put back
		ID3D11Device *dev = nullptr;
		c->GetDevice(&dev);
		if (!dev)
			return;
		const bool ok = (g_svVs || SvCreateShared(dev)) &&
		                SvEnsure(dev, g_svLo, static_cast<UINT>(vp[0].Width), static_cast<UINT>(vp[0].Height), DXGI_FORMAT_R16G16B16A16_FLOAT, true) &&
		                SvEnsure(dev, g_svHi, dw, dh, DXGI_FORMAT_R16G16B16A16_FLOAT, true) && SvEnsure(dev, g_svDummy, dw, dh, DXGI_FORMAT_R8_UNORM, false);
		dev->Release();
		if (!ok)
		{
			g_svD3DFailed = true;
			return;
		}
		ID3D11RenderTargetView *rtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
		ID3D11DepthStencilView *dsv = nullptr;
		c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtv, &dsv);
		ID3D11BlendState *bs = nullptr;
		float bf[4];
		UINT mask;
		c->OMGetBlendState(&bs, bf, &mask);
		D3D11_RECT sc[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
		UINT nsc = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		c->RSGetScissorRects(&nsc, sc);
		ID3D11ShaderResourceView *t0 = nullptr;
		c->PSGetShaderResources(0, 1, &t0);

		c->OMSetBlendState(g_svOpaque, bf, 0xFFFFFFFF);

		D3D11_VIEWPORT hv = vp[0];
		const float sx = dw / vp[0].Width, sy = dh / vp[0].Height;
		hv.TopLeftX *= sx, hv.TopLeftY *= sy, hv.Width = static_cast<float>(dw), hv.Height = static_cast<float>(dh);
		c->RSSetViewports(1, &hv);
		if (nsc)
		{
			D3D11_RECT hs = {static_cast<LONG>(sc[0].left * sx), static_cast<LONG>(sc[0].top * sy), static_cast<LONG>(sc[0].right * sx + 0.5f),
			                 static_cast<LONG>(sc[0].bottom * sy + 0.5f)};
			c->RSSetScissorRects(1, &hs);
		}
		c->PSSetShaderResources(0, 1, &g_svDummy.srv);
		c->OMSetRenderTargets(1, &g_svHi.rtv, nullptr);
		SvOrig(c)(c, idx, inst, start, base, startInst);

		c->PSSetShaderResources(0, 1, &t0);
		c->RSSetViewports(nvp, vp);
		if (nsc)
			c->RSSetScissorRects(nsc, sc);
		c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtv, dsv);
		c->OMSetBlendState(bs, bf, mask);
		if (t0) t0->Release();
		if (bs) bs->Release();
		if (dsv) dsv->Release();
		for (auto *r : rtv)
			if (r) r->Release();
	}

	// After the engine's upscale: multiply in the lost detail
	void SvComposite(ID3D11DeviceContext *c)
	{
		if (g_svPsDetail != g_svAdsDetail)
		{
			ID3D11Device *dev = nullptr;
			c->GetDevice(&dev);
			if (dev)
				SvCompilePs(dev), dev->Release();
		}
		// the engine's upscaled frame, to read while writing over it
		{
			ID3D11RenderTargetView *rtv = nullptr;
			c->OMGetRenderTargets(1, &rtv, nullptr);
			if (!rtv)
				return;
			D3D11_RENDER_TARGET_VIEW_DESC vd;
			rtv->GetDesc(&vd);
			ID3D11Resource *res = nullptr;
			rtv->GetResource(&res);
			rtv->Release();
			ID3D11Device *dev = nullptr;
			c->GetDevice(&dev);
			const bool ok = res && dev && SvEnsure(dev, g_svBase, g_svHi.w, g_svHi.h, vd.Format, false);
			if (ok)
				c->CopyResource(g_svBase.tex, res);
			if (dev) dev->Release();
			if (res) res->Release();
			if (!ok)
				return;
		}
		ID3D11VertexShader *vs = nullptr;
		ID3D11PixelShader *ps = nullptr;
		c->VSGetShader(&vs, nullptr, nullptr);
		c->PSGetShader(&ps, nullptr, nullptr);
		ID3D11ShaderResourceView *srv[3] = {};
		c->PSGetShaderResources(0, 3, srv);
		ID3D11SamplerState *smp = nullptr;
		c->PSGetSamplers(0, 1, &smp);
		ID3D11BlendState *bs = nullptr;
		float bf[4];
		UINT mask;
		c->OMGetBlendState(&bs, bf, &mask);
		ID3D11DepthStencilState *dss = nullptr;
		UINT ref;
		c->OMGetDepthStencilState(&dss, &ref);
		ID3D11RasterizerState *rs = nullptr;
		c->RSGetState(&rs);
		ID3D11InputLayout *il = nullptr;
		c->IAGetInputLayout(&il);
		D3D11_PRIMITIVE_TOPOLOGY topo;
		c->IAGetPrimitiveTopology(&topo);

		ID3D11ShaderResourceView *ours[3] = {g_svHi.srv, g_svBase.srv, g_svLo.srv};
		c->IASetInputLayout(nullptr);
		c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		c->VSSetShader(g_svVs, nullptr, 0);
		c->PSSetShader(g_svPs, nullptr, 0);
		c->PSSetShaderResources(0, 3, ours);
		c->PSSetSamplers(0, 1, &g_svLinear);
		c->OMSetBlendState(g_svRgb, bf, 0xFFFFFFFF);
		c->OMSetDepthStencilState(g_svNoDepth, 0);
		c->RSSetState(g_svNoCull);
		c->Draw(3, 0);

		c->IASetInputLayout(il);
		c->IASetPrimitiveTopology(topo);
		c->VSSetShader(vs, nullptr, 0);
		c->PSSetShader(ps, nullptr, 0);
		c->PSSetShaderResources(0, 3, srv);
		c->PSSetSamplers(0, 1, &smp);
		c->OMSetBlendState(bs, bf, mask);
		c->OMSetDepthStencilState(dss, ref);
		c->RSSetState(rs);
		// emptied for the next frame: a frame without the lens composites nothing (alpha 0)
		const float zero[4] = {};
		c->ClearRenderTargetView(g_svLo.rtv, zero);
		c->ClearRenderTargetView(g_svHi.rtv, zero);
		for (IUnknown *u : {static_cast<IUnknown *>(vs), static_cast<IUnknown *>(ps), static_cast<IUnknown *>(srv[0]),
		                    static_cast<IUnknown *>(srv[1]), static_cast<IUnknown *>(srv[2]), static_cast<IUnknown *>(smp), static_cast<IUnknown *>(bs),
		                    static_cast<IUnknown *>(dss), static_cast<IUnknown *>(rs), static_cast<IUnknown *>(il)})
			if (u) u->Release();
	}

	volatile long g_svDbgDraws, g_svDbgT12, g_svDbgLens, g_svDbgUp;
	void STDMETHODCALLTYPE SvDrawHook(ID3D11DeviceContext *c, UINT idx, UINT inst, UINT start, INT base, UINT startInst)
	{
		SvOrig(c)(c, idx, inst, start, base, startInst);
		g_svDbgDraws++;
		if (g_svD3DFailed || !g_svResOverride || g_svAdsDetail <= 0.0f)
			return;
		// The lens: the extracam's view at t12
		ID3D11ShaderResourceView *t12 = nullptr;
		c->PSGetShaderResources(12, 1, &t12);
		if (t12)
		{
			g_svDbgT12++;
			// most draws leave some other texture at t12: remembered so they cost one compare
			static ID3D11ShaderResourceView *s_not[16];
			static unsigned s_notNext;
			bool lens = t12 == g_svLensSrv, known = false;
			for (auto *n : s_not)
				known |= n == t12;
			if (!lens && !known)
			{
				UINT w, h;
				SvTexInfo(t12, w, h);
				const int xs = g_svXcSize;
				lens = xs > 0 && w == static_cast<UINT>(xs) && h == static_cast<UINT>(xs);
				if (lens)
					g_svLensSrv = t12;  // compared by pointer only (the image lives as long as the game)
				else
					s_not[s_notNext++ % 16] = t12;
			}
			t12->Release();
			if (lens)
			{
				g_svDbgLens++;
				SvReplayLens(c, idx, inst, start, base, startInst);
				return;
			}
		}
		if (!g_svLo.tex)
			return;
		// The upscale: display-size target, the scene-size post output (R11G11B10) at t0
		ID3D11PixelShader *ps = nullptr;
		c->PSGetShader(&ps, nullptr, nullptr);
		bool up = false;
		if (ps && ps == g_svUpscalePs)
		{
			// and this frame's scene size (the lens replays are for it)
			ID3D11ShaderResourceView *t0 = nullptr;
			c->PSGetShaderResources(0, 1, &t0);
			UINT iw = 0, ih = 0;
			if (t0)
				SvTexInfo(t0, iw, ih), t0->Release();
			up = iw == g_svLo.w && ih == g_svLo.h;
		}
		else if (ps && !g_svUpscalePs)
		{
			ID3D11RenderTargetView *rtv = nullptr;
			c->OMGetRenderTargets(1, &rtv, nullptr);
			ID3D11ShaderResourceView *t0 = nullptr;
			c->PSGetShaderResources(0, 1, &t0);
			UINT rw = 0, rh = 0, iw = 0, ih = 0;
			if (rtv)
				SvTexInfo(rtv, rw, rh);
			const DXGI_FORMAT f = t0 ? SvTexInfo(t0, iw, ih) : DXGI_FORMAT_UNKNOWN;
			up = rw == g_svHi.w && rh == g_svHi.h && f == DXGI_FORMAT_R11G11B10_FLOAT && iw == g_svLo.w && ih == g_svLo.h;
			if (up)
			{
				g_svUpscalePs = ps;
				Log("scopeview: the engine's upscale found (%ux%u -> %ux%u)", iw, ih, rw, rh);
			}
			if (rtv) rtv->Release();
			if (t0) t0->Release();
		}
		if (ps)
			ps->Release();
		if (up)
		{
			g_svDbgUp++;
			SvComposite(c);
		}
	}

	// Client thread, once per frame (ScopeViewFrame): the multiplier for this frame, the render-target sets kept, the
	// D3D hook put in once
	void ScopeViewResFrame(const uint8_t *refdef, bool fullAds, int xcSize, bool debug)
	{
		if (!g_svResInstalled)
			return;
		const int w = *reinterpret_cast<const int32_t *>(refdef + 0x0C), h = *reinterpret_cast<const int32_t *>(refdef + 0x10);
		g_svDispW = w, g_svDispH = h, g_svXcSize = xcSize;
		const int m = g_svAdsRes > 0 && g_svAdsRes < 100 ? g_svAdsRes : 0;
		*g_svResOverride = fullAds ? m : 0;
		if (m && w > 0 && h > 0)
		{
			// both sets stay alive (the engine asks for this frame's one itself)
			using RtSetFn = int (*)(int, int);
			auto rt = reinterpret_cast<RtSetFn>(At<uint8_t>(kSvRtSet));
			if (fullAds)
				rt(SvScaled(w, 100), SvScaled(h, 100));
			else
				rt(SvScaled(w, m), SvScaled(h, m));
		}
		static double s_dbg, s_maxMs;
		static LARGE_INTEGER s_last;
		LARGE_INTEGER now, f;
		QueryPerformanceCounter(&now), QueryPerformanceFrequency(&f);
		if (s_last.QuadPart)
		{
			const double ms = (now.QuadPart - s_last.QuadPart) * 1000.0 / f.QuadPart;
			s_maxMs = ms > s_maxMs ? ms : s_maxMs;
		}
		s_last = now;
		if (debug && GameNow() - s_dbg > 1.0)
		{
			s_dbg = GameNow();
			Log("scopeview: d3d draws %ld t12 %ld lens %ld composites %ld, override %d, xc %d, longest frame %.1f ms", g_svDbgDraws,
			    g_svDbgT12, g_svDbgLens, g_svDbgUp, *g_svResOverride, xcSize, s_maxMs);
			s_maxMs = 0.0;
		}
	}
}
