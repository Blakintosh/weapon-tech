#pragma once
// Scope-lens anti-aliasing bypass (Enhanced exe; default ON when scope_relief or scopeview is enabled).
//
// Root cause in BO3 Enhanced (verified in enh.exe + BO3-Shader-Research decompiled SMAA shaders):
//   - blak_scope_lens / blak_scope_lens_ui3d draw in the LIT / emissive pass and write depth = 0.0 (far plane in
//     reversed Z) with stencil = 128, BEFORE bloom_apply_lut (0x1D62EE0), SMAA 1x (0x1D636C0), SMAA T2x / Filmic
//     SMAA T2x (0x1D63D80), and FXAA (0x1D64900).
//   - smaa_pass3 / smaa_pass4 pick the velocity of the nearest pixel in a (+-2, +-2) cross around each pixel and
//     reproject temporalHistoryTex1 using that world/camera velocity. Camera-locked UI3D text (DAY, WFOV, CLU, CLU+,
//     TOP) and thin reticle lines therefore ghost/double and haze whenever the camera or weapon moves or jitters.
//   - Moving blak_scope_lens to VIEWMODEL_POST_BLUR (postBlur = true, list 0x17) is NOT safe by itself because:
//       1. R_SetupPostFxConsts (0x1D611A0, called at 0x1D663A2) overwrites extraCamParam (+0xC40) and
//          extraClipPlane0/1 (+0xD20/+0xD30) before VIEWMODEL_POST_BLUR (0x1D66760).
//       2. bloom_apply_lut (0x1D62CB0, inside 0x1D62EE0 at 0x1D663E6) has already tonemapped & x32768-scaled
//          the target RT, so pre-tonemap HDR sceneTexture / extracamTexture1 would have the wrong color scale.
//       3. adsblur (ADS DOF, 0x1D63100 at 0x1D663C9) would lose depth = 0.0 protection behind the lens.
//
// Clean fix:
//   - Wrap call 0x1D62EE0 at +0x1D663E6 (unique 1/1 sig): immediately after bloom_apply_lut finishes writing the
//     tonemapped, bloomed, DOF-protected, PRE-AA image into [viewInfo + 0xB0E54], copy it once (ONLY when a scoped
//     weapon is transitioning into / in ADS and r_aaTechnique != 0).
//   - Wrap call 0x1DEECD0 at +0x1D664F9 (unique 1/1 sig): immediately after SMAA 1x / SMAA T2x / Filmic SMAA T2x /
//     FXAA finish and bind [viewInfo + 0xB0E54] (+ its DSV holding stencil 128), blit the pre-AA pixels strictly
//     where stencil == 128 with a single fullscreen triangle.
//   - Result: zero temporal hazing/ghosting/shimmer on la_juliet UI3D text and all sniper reticles, exact bit-identical
//     tonemapped color, ADS DOF and eye-relief shadows preserved, rest of screen keeps full Filmic SMAA T2x, zero
//     cost on non-scoped frames or when AA is disabled.
//
// Optional config keys:
//   scope_aa_bypass=0|1   (default 1)
//   scope_aa_debug=0|1    (default 0)

namespace
{
	bool g_scopeAaEnable = true;
	bool g_scopeAaDebug = false;
	bool g_scopeAaInstalled = false;

	constexpr uintptr_t kAaSiteBloomLut = 0x1D663E6;   // call 0x1D62EE0 (bloom_blur_mip_x + bloom_apply_lut)
	constexpr uintptr_t kAaTargetBloomLut = 0x1D62EE0;
	constexpr uintptr_t kAaSitePostRt = 0x1D664F9;     // call 0x1DEECD0 (R_SetRenderTargetId([rsi + 0xB0E54]))
	constexpr uintptr_t kAaTargetSetRt = 0x1DEECD0;
	constexpr uintptr_t kAaGetTech = 0x1D634D0;        // int () -> 0 None, 1 FXAA, 2/3 SMAA 1x, 4/5 SMAA T2x
	constexpr size_t kAaViewSceneRtIdOff = 0xB0DAC;
	constexpr size_t kAaViewSceneRtIdFallbackOff = 0xB0DBA;
	constexpr size_t kAaViewRtIdOff = 0xB0E54;
	constexpr size_t kAaStateRtIdOff = 0x80C0;
	constexpr size_t kAaStateCtxOff = 0x40B8;

	using AaBloomLutFn = void (*)(uint8_t *state, uint8_t *viewInfo);
	using AaSetRtFn = void (*)(uint8_t *state, uint16_t rtId);
	using AaGetTechFn = int (*)();

	AaBloomLutFn g_aaOrigBloomLut;
	AaSetRtFn g_aaOrigSetRt;
	AaGetTechFn g_aaGetTech;

	// Render-thread state (both hooks run sequentially on the render thread inside the same frame function).
	bool g_aaPreValid;
	uint16_t g_aaPreRtId;
	ID3D11DepthStencilView *g_aaSceneDsv;
	SvTarget g_aaPre;
	DXGI_FORMAT g_aaPreFmt = DXGI_FORMAT_UNKNOWN;
	ID3D11VertexShader *g_aaVs;
	ID3D11PixelShader *g_aaPs;
	ID3D11BlendState *g_aaBs;
	ID3D11DepthStencilState *g_aaDss;
	ID3D11RasterizerState *g_aaRs;
	bool g_aaD3DFailed;
	bool g_aaLoggedFirst;
	bool g_aaLoggedNoDsv;
	long g_aaDbgCap, g_aaDbgRes;

	bool ParseScopeAaLine(const char *line, bool &known)
	{
		bool *target = nullptr;
		size_t n = 0;
		if (strncmp(line, "scope_aa_bypass=", 16) == 0)
			target = &g_scopeAaEnable, n = 16;
		else if (strncmp(line, "scope_aa_debug=", 15) == 0)
			target = &g_scopeAaDebug, n = 15;
		known = target != nullptr;
		if (!known)
			return true;
		const char *v = line + n;
		if ((v[0] != '0' && v[0] != '1') || (v[1] && v[1] != ' ' && v[1] != '\t' && v[1] != '#'))
			return false;
		*target = v[0] == '1';
		return true;
	}

	const char kAaRestoreShader[] = R"(
Texture2D<float4> preAa : register(t0);
float4 vs_main(uint id : SV_VertexID) : SV_Position
{
	float2 p = float2((id << 1) & 2, id & 2);
	return float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 ps_main(float4 pos : SV_Position) : SV_Target
{
	return preAa.Load(int3(pos.xy, 0));
}
)";

	bool AaEnsureShared(ID3D11Device *dev)
	{
		if (g_aaVs)
			return true;
		ID3DBlob *vs = nullptr, *ps = nullptr, *err = nullptr;
		if (!g_svCompile ||
		    FAILED(g_svCompile(kAaRestoreShader, sizeof(kAaRestoreShader) - 1, "scope_aa", nullptr, nullptr, "vs_main", "vs_5_0", 0, 0, &vs, &err)))
		{
			Log("scope_aa: vs compile failed: %s", err ? static_cast<const char *>(err->GetBufferPointer()) : "no d3dcompiler_47.dll");
			if (err) err->Release();
			return false;
		}
		if (err) err->Release(), err = nullptr;
		if (FAILED(g_svCompile(kAaRestoreShader, sizeof(kAaRestoreShader) - 1, "scope_aa", nullptr, nullptr, "ps_main", "ps_5_0", 0, 0, &ps, &err)))
		{
			Log("scope_aa: ps compile failed: %s", err ? static_cast<const char *>(err->GetBufferPointer()) : "compile error");
			if (err) err->Release();
			vs->Release();
			return false;
		}
		if (err) err->Release();
		bool ok = SUCCEEDED(dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_aaVs)) &&
		          SUCCEEDED(dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_aaPs));
		vs->Release();
		ps->Release();

		D3D11_BLEND_DESC b = {};
		b.RenderTarget[0].BlendEnable = FALSE;
		b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
		ok = ok && SUCCEEDED(dev->CreateBlendState(&b, &g_aaBs));

		D3D11_DEPTH_STENCIL_DESC ds = {};
		ds.DepthEnable = FALSE;
		ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		ds.StencilEnable = TRUE;
		ds.StencilReadMask = 0xFF;
		ds.StencilWriteMask = 0x00;
		ds.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
		ds.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
		ds.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
		ds.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
		ds.BackFace = ds.FrontFace;
		ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&ds, &g_aaDss));

		D3D11_RASTERIZER_DESC rs = {};
		rs.FillMode = D3D11_FILL_SOLID;
		rs.CullMode = D3D11_CULL_NONE;
		rs.ScissorEnable = FALSE;
		rs.DepthClipEnable = TRUE;
		ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rs, &g_aaRs));

		if (!ok)
			Log("scope_aa: D3D11 state creation failed");
		return ok;
	}

	bool AaShouldBypass()
	{
		if (!g_scopeAaEnable || g_aaD3DFailed)
			return false;
		const bool srlfAds = g_srlfAdsForAa.load(std::memory_order_relaxed);
		const bool svAds = g_svXcParam && g_svXcParam[2] > 0.01f && g_svXcParam[3] > 0.0f;
		return srlfAds || svAds;
	}

	void AaCapture(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rtv, uint16_t rtId);
	void AaRestore(ID3D11DeviceContext *ctx, uint16_t rtId, ID3D11RenderTargetView *rtv, ID3D11DepthStencilView *origDsv, ID3D11DepthStencilView *sceneDsv);
	// LibreOps3 hands the picture and the scene's stencil over, before its anti-aliasing and after it.
	void AaBeforeLo(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *picture, ID3D11DepthStencilView *)
	{
		g_aaPreValid = false;
		if (AaShouldBypass())
			AaCapture(ctx, picture, 2);
	}
	void AaAfterLo(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *picture, ID3D11DepthStencilView *sceneDepth)
	{
		if (!g_aaPreValid || g_aaD3DFailed || !g_aaPre.srv)
			return;
		g_aaPreValid = false;
		// AaRestore lets go of all three, as its other caller got them
		ID3D11DepthStencilView *bound = nullptr;
		ID3D11RenderTargetView *target = nullptr;
		ctx->OMGetRenderTargets(1, &target, &bound);
		if (target != picture)
		{
			if (target) target->Release();
			if (bound) bound->Release();
			return;
		}
		sceneDepth->AddRef();
		AaRestore(ctx, 2, target, bound, sceneDepth);
	}

	void AaPreHook(uint8_t *state, uint8_t *viewInfo)
	{
		g_aaOrigBloomLut(state, viewInfo);
		g_aaPreValid = false;
		if (g_aaSceneDsv)
		{
			g_aaSceneDsv->Release();
			g_aaSceneDsv = nullptr;
		}
		if (!AaShouldBypass() || !state || !viewInfo)
			return;
		const int aaTech = g_aaGetTech ? g_aaGetTech() : 0;
		if (aaTech == 0)
			return;
		ID3D11DeviceContext *ctx = *reinterpret_cast<ID3D11DeviceContext **>(state + kAaStateCtxOff);
		if (!ctx)
			return;
		const uint16_t sceneRtId = *reinterpret_cast<const uint16_t *>(viewInfo + kAaViewSceneRtIdOff);
		const uint16_t sceneRtFallback = *reinterpret_cast<const uint16_t *>(viewInfo + kAaViewSceneRtIdFallbackOff);
		const uint16_t rtId = *reinterpret_cast<const uint16_t *>(viewInfo + kAaViewRtIdOff);
		const uint16_t prevRtId = *reinterpret_cast<const uint16_t *>(state + kAaStateRtIdOff);
		if (rtId <= 1)
			return;
		if (sceneRtId > 1 && sceneRtId != rtId)
		{
			g_aaOrigSetRt(state, sceneRtId);
			ctx->OMGetRenderTargets(0, nullptr, &g_aaSceneDsv);
		}
		if (!g_aaSceneDsv && sceneRtFallback > 1 && sceneRtFallback != rtId && sceneRtFallback != sceneRtId)
		{
			g_aaOrigSetRt(state, sceneRtFallback);
			ctx->OMGetRenderTargets(0, nullptr, &g_aaSceneDsv);
		}
		g_aaOrigSetRt(state, rtId);
		ID3D11RenderTargetView *rtv = nullptr;
		ID3D11DepthStencilView *rtDsv = nullptr;
		ctx->OMGetRenderTargets(1, &rtv, &rtDsv);
		if (!g_aaSceneDsv && rtDsv)
			g_aaSceneDsv = rtDsv;
		else if (rtDsv)
			rtDsv->Release();
		if (rtv)
		{
			AaCapture(ctx, rtv, rtId);
			rtv->Release();
		}
		if (prevRtId != rtId)
			g_aaOrigSetRt(state, prevRtId <= 1 ? 0 : prevRtId);
	}

	void AaCapture(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rtv, uint16_t rtId)
	{
		{
			ID3D11Resource *res = nullptr;
			rtv->GetResource(&res);
			UINT w = 0, h = 0;
			const DXGI_FORMAT fmt = SvTexInfo(rtv, w, h);
			if (res && w > 0 && h > 0 && fmt != DXGI_FORMAT_UNKNOWN)
			{
				ID3D11Device *dev = nullptr;
				ctx->GetDevice(&dev);
				if (dev)
				{
					if (g_aaPreFmt != fmt)
						SvRelease(g_aaPre), g_aaPreFmt = fmt;
					if (SvEnsure(dev, g_aaPre, w, h, fmt, false))
					{
						ctx->CopyResource(g_aaPre.tex, res);
						g_aaPreValid = true;
						g_aaPreRtId = rtId;
						g_aaDbgCap++;
					}
					else
					{
						g_aaD3DFailed = true;
						Log("scope_aa: failed to allocate pre-AA copy (%ux%u fmt %u)", w, h, static_cast<unsigned>(fmt));
					}
					dev->Release();
				}
			}
			if (res) res->Release();
		}
	}

	void AaPostHook(uint8_t *state, uint16_t rtId)
	{
		g_aaOrigSetRt(state, rtId);
		ID3D11DepthStencilView *sceneDsv = g_aaSceneDsv;
		g_aaSceneDsv = nullptr;
		if (!g_aaPreValid || rtId <= 1 || !state)
		{
			if (sceneDsv) sceneDsv->Release();
			return;
		}
		g_aaPreValid = false;
		if (g_aaD3DFailed || !g_aaPre.srv)
		{
			if (sceneDsv) sceneDsv->Release();
			return;
		}
		ID3D11DeviceContext *ctx = *reinterpret_cast<ID3D11DeviceContext **>(state + kAaStateCtxOff);
		if (!ctx)
		{
			if (sceneDsv) sceneDsv->Release();
			return;
		}
		ID3D11RenderTargetView *rtv = nullptr;
		ID3D11DepthStencilView *origDsv = nullptr;
		ctx->OMGetRenderTargets(1, &rtv, &origDsv);
		AaRestore(ctx, rtId, rtv, origDsv, sceneDsv);
	}

	// Lets go of the three views.
	void AaRestore(ID3D11DeviceContext *ctx, uint16_t rtId, ID3D11RenderTargetView *rtv, ID3D11DepthStencilView *origDsv, ID3D11DepthStencilView *sceneDsv)
	{
		ID3D11DepthStencilView *useDsv = origDsv ? origDsv : sceneDsv;
		if (!rtv || !useDsv)
		{
			if (!g_aaLoggedNoDsv)
			{
				g_aaLoggedNoDsv = true;
				Log("scope_aa: no DSV bound at post-AA target (rtId %u, rtv %p, origDsv %p, sceneDsv %p); skipping restore",
				    rtId, rtv, origDsv, sceneDsv);
			}
			if (rtv) rtv->Release();
			if (origDsv) origDsv->Release();
			if (sceneDsv) sceneDsv->Release();
			return;
		}
		UINT rw = 0, rh = 0;
		const DXGI_FORMAT rfmt = SvTexInfo(rtv, rw, rh);
		if (rw != g_aaPre.w || rh != g_aaPre.h)
		{
			rtv->Release();
			if (origDsv) origDsv->Release();
			if (sceneDsv) sceneDsv->Release();
			return;
		}

		ID3D11Device *dev = nullptr;
		ctx->GetDevice(&dev);
		const bool ok = dev && AaEnsureShared(dev);
		if (dev) dev->Release();
		if (!ok)
		{
			g_aaD3DFailed = true;
			rtv->Release();
			if (origDsv) origDsv->Release();
			if (sceneDsv) sceneDsv->Release();
			return;
		}

		const bool reboundDsv = (useDsv != origDsv);
		if (reboundDsv)
			ctx->OMSetRenderTargets(1, &rtv, useDsv);

		// Save pipeline state touched by the stencil-128 restore pass.
		ID3D11VertexShader *vs = nullptr;
		ID3D11PixelShader *ps = nullptr;
		ctx->VSGetShader(&vs, nullptr, nullptr);
		ctx->PSGetShader(&ps, nullptr, nullptr);
		ID3D11ShaderResourceView *srv0 = nullptr;
		ctx->PSGetShaderResources(0, 1, &srv0);
		ID3D11BlendState *bs = nullptr;
		float bf[4];
		UINT mask;
		ctx->OMGetBlendState(&bs, bf, &mask);
		ID3D11DepthStencilState *dss = nullptr;
		UINT ref;
		ctx->OMGetDepthStencilState(&dss, &ref);
		ID3D11RasterizerState *rs = nullptr;
		ctx->RSGetState(&rs);
		ID3D11InputLayout *il = nullptr;
		ctx->IAGetInputLayout(&il);
		D3D11_PRIMITIVE_TOPOLOGY topo;
		ctx->IAGetPrimitiveTopology(&topo);
		D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
		UINT nvp = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		ctx->RSGetViewports(&nvp, vp);

		D3D11_VIEWPORT fullVp = {0.0f, 0.0f, static_cast<float>(rw), static_cast<float>(rh), 0.0f, 1.0f};
		ctx->RSSetViewports(1, &fullVp);
		ctx->RSSetState(g_aaRs);
		ctx->IASetInputLayout(nullptr);
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx->VSSetShader(g_aaVs, nullptr, 0);
		ctx->PSSetShader(g_aaPs, nullptr, 0);
		ctx->PSSetShaderResources(0, 1, &g_aaPre.srv);
		ctx->OMSetBlendState(g_aaBs, bf, 0xFFFFFFFF);
		ctx->OMSetDepthStencilState(g_aaDss, 128);
		ctx->Draw(3, 0);

		ctx->RSSetViewports(nvp, vp);
		ctx->RSSetState(rs);
		ctx->IASetInputLayout(il);
		ctx->IASetPrimitiveTopology(topo);
		ctx->VSSetShader(vs, nullptr, 0);
		ctx->PSSetShader(ps, nullptr, 0);
		ctx->PSSetShaderResources(0, 1, &srv0);
		ctx->OMSetBlendState(bs, bf, mask);
		ctx->OMSetDepthStencilState(dss, ref);
		if (reboundDsv)
			ctx->OMSetRenderTargets(1, &rtv, origDsv);

		rtv->Release();
		if (origDsv) origDsv->Release();
		if (sceneDsv) sceneDsv->Release();

		for (IUnknown *u : {static_cast<IUnknown *>(vs), static_cast<IUnknown *>(ps), static_cast<IUnknown *>(srv0),
		                    static_cast<IUnknown *>(bs), static_cast<IUnknown *>(dss), static_cast<IUnknown *>(rs),
		                    static_cast<IUnknown *>(il)})
			if (u) u->Release();

		g_aaDbgRes++;
		if (!g_aaLoggedFirst)
		{
			g_aaLoggedFirst = true;
			Log("scope_aa: active (rtId %u, %ux%u fmt %u, aa %d)", rtId, rw, rh, static_cast<unsigned>(rfmt),
			    g_aaGetTech ? g_aaGetTech() : -1);
		}
		else if (g_scopeAaDebug)
		{
			static double s_lastLog;
			const double now = GameNow();
			if (now - s_lastLog > 1.0)
			{
				s_lastLog = now;
				Log("scope_aa: captures %ld restores %ld (aa %d, %ux%u)", g_aaDbgCap, g_aaDbgRes,
				    g_aaGetTech ? g_aaGetTech() : -1, rw, rh);
			}
		}
	}

	void InstallScopeAaBypass()
	{
		if (g_scopeAaInstalled || !g_scopeAaEnable)
			return;
		if (IsLibreOpsExe())
		{
			g_scopeAaInstalled = g_hostListen("AfterAntiAliasing", reinterpret_cast<void *>(&AaAfterLo)) &&
			                     g_hostListen("BeforeAntiAliasing", reinterpret_cast<void *>(&AaBeforeLo));
			Log("scope_aa: %s", g_scopeAaInstalled ? "connected; stencil-128 scopes bypass the anti-aliasing" : "OFF: this build doesn't offer it");
			return;
		}
		if (!IsEnhancedExe())
		{
			Log("scope_aa: only Enhanced exe sites are verified; not installed on %s", WtExeName());
			return;
		}
		static const uint8_t kExpectPre[] = {0xE8, 0xF5, 0xCA, 0xFF, 0xFF};
		static const uint8_t kExpectPost[] = {0xE8, 0xD2, 0x87, 0x08, 0x00};
		if (!FastReadable(At<uint8_t>(kAaSiteBloomLut), sizeof(kExpectPre)) ||
		    memcmp(At<uint8_t>(kAaSiteBloomLut), kExpectPre, sizeof(kExpectPre)) != 0 ||
		    !FastReadable(At<uint8_t>(kAaSitePostRt), sizeof(kExpectPost)) ||
		    memcmp(At<uint8_t>(kAaSitePostRt), kExpectPost, sizeof(kExpectPost)) != 0)
		{
			Log("scope_aa: hook sites (+%zx / +%zx) do not match expected bytes; not installed", kAaSiteBloomLut, kAaSitePostRt);
			return;
		}
		g_aaGetTech = reinterpret_cast<AaGetTechFn>(At<uint8_t>(kAaGetTech));
		g_aaOrigBloomLut = reinterpret_cast<AaBloomLutFn>(At<uint8_t>(kAaTargetBloomLut));
		g_aaOrigSetRt = reinterpret_cast<AaSetRtFn>(At<uint8_t>(kAaTargetSetRt));
		void *origPre = nullptr;
		void *origPost = nullptr;
		if (!RedirectCall(kAaSiteBloomLut, kAaTargetBloomLut, reinterpret_cast<void *>(&AaPreHook), &origPre, "scope_aa: pre-AA capture"))
			return;
		if (!RedirectCall(kAaSitePostRt, kAaTargetSetRt, reinterpret_cast<void *>(&AaPostHook), &origPost, "scope_aa: post-AA stencil restore"))
		{
			g_scopeAaEnable = false;
			return;
		}
		g_aaOrigBloomLut = reinterpret_cast<AaBloomLutFn>(origPre);
		g_aaOrigSetRt = reinterpret_cast<AaSetRtFn>(origPost);
		g_scopeAaInstalled = true;
		Log("scope_aa: installed (pre-AA +%zx, post-AA +%zx); stencil-128 scopes bypass FXAA/SMAA/Filmic SMAA T2x",
		    kAaSiteBloomLut, kAaSitePostRt);
	}
}
