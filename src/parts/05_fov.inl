// 3D field of view: Hor+.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// ---- 3D field of view (1.1): Hor+ ----
	// The engine builds its perspective frustums (camera projection 0x70d910, a second one at 0x710b80) as
	// width = 2 near tan(fov / 2), height = width / aspect: the horizontal FOV is fixed, so a screen wider than 16:9
	// loses picture at the top and bottom (the highway, the band and the venue look zoomed in, the highway runs off the
	// bottom of the screen and no longer matches the 16:9 HUD). Each tan() call is redirected to a thunk that scales its
	// result by aspect / (16/9) on viewports wider than 16:9: 16:9's vertical FOV is kept and the sides show more.
	constexpr uintptr_t kTanThunk = 0x7be1c4;                  // jmp MSVCR80!_CItan (x87: argument and result in st0)
	uintptr_t g_tan_thunk = kTanThunk;                         // the thunks below call it through this variable (inline asm)
	constexpr uintptr_t kTanCamera = 0x70dd00, kTanCamera2 = 0x710e5c;
	// fld [esp+14h] / call tan / fstp [esp+14h] / fld [esp+14h] / movss xmm1, [esp+20h] (the aspect)
	const uint8_t kTanCameraBytes[] = { 0xd9, 0x44, 0x24, 0x14, 0xe8, 0xbf, 0x04, 0x0b, 0x00, 0xd9, 0x5c, 0x24, 0x14,
	                                    0xd9, 0x44, 0x24, 0x14, 0xf3, 0x0f, 0x10, 0x4c, 0x24, 0x20 };
	// fld [esp+0Ch] / call tan / fstp [esp+0Ch] / fld [esp+0Ch] / cvtss2sd xmm1, [ebp+14h] (the aspect)
	const uint8_t kTanCamera2Bytes[] = { 0xd9, 0x44, 0x24, 0x0c, 0xe8, 0x63, 0xd3, 0x0a, 0x00, 0xd9, 0x5c, 0x24, 0x0c,
	                                     0xd9, 0x44, 0x24, 0x0c, 0xf3, 0x0f, 0x5a, 0x4d, 0x14 };
	// 1.2 (user 2026-10-27: "the ultrawide fix never really fixed the zoomed in band members"): three more projections
	// built the same way (tan(fov / 2) -> width, height = width / aspect), all with 16:9's vertical FOV now:
	// 0x7118d0 (a twin of 0x710b80, aspect at [ebp+14h]), 0x70d490 (4 callers, aspect float at [ebp+14h]) and 0x64aca0
	// (aspect = viewport width / height, [esp+20h] / [esp+24h])
	constexpr uintptr_t kTanCamera3 = 0x711bac, kTanCamera4 = 0x70d6dd, kTanCamera5 = 0x64ae7d;
	const uint8_t kTanCamera3Bytes[] = { 0xd9, 0x44, 0x24, 0x0c, 0xe8, 0x13, 0xc6, 0x0a, 0x00, 0xd9, 0x5c, 0x24, 0x0c,
	                                     0xd9, 0x44, 0x24, 0x0c, 0xf3, 0x0f, 0x5a, 0x4d, 0x14 };
	// fld [esp+14h] / call tan / fstp [esp+14h] / mov eax, [esi+100h] / fld [esp+14h] / mov esi, [esi+0fch] /
	// fld [esp+0ch] / movss xmm1, [ebp+14h] (the aspect)
	const uint8_t kTanCamera4Bytes[] = { 0xd9, 0x44, 0x24, 0x14, 0xe8, 0xe2, 0x0a, 0x0b, 0x00, 0xd9, 0x5c, 0x24, 0x14,
	                                     0x8b, 0x86, 0x00, 0x01, 0x00, 0x00, 0xd9, 0x44, 0x24, 0x14, 0x8b, 0xb6, 0xfc, 0x00,
	                                     0x00, 0x00, 0xd9, 0x44, 0x24, 0x0c, 0xf3, 0x0f, 0x10, 0x4d, 0x14 };
	// fld [esp+18h] / call tan / fstp [esp+18h] / mov eax, [esi+100h] / fld [esp+18h] / mov ecx, [esi+0fch] /
	// fld [esp+1ch] / cvtss2sd xmm1, [esp+20h] (viewport width) ... cvtss2sd xmm6, [esp+24h] (height)
	const uint8_t kTanCamera5Bytes[] = { 0xd9, 0x44, 0x24, 0x18, 0xe8, 0x42, 0x33, 0x17, 0x00, 0xd9, 0x5c, 0x24, 0x18,
	                                     0x8b, 0x86, 0x00, 0x01, 0x00, 0x00, 0xd9, 0x44, 0x24, 0x18, 0x8b, 0x8e, 0xfc, 0x00,
	                                     0x00, 0x00, 0xd9, 0x44, 0x24, 0x1c, 0xf3, 0x0f, 0x5a, 0x4c, 0x24, 0x20 };
	// which projections get Hor+ (bit 0 = 0x70dd00 ... bit 4 = 0x64ae7d). 1.2 with all five crashed the game at boot
	// (2026-10-27, 0xc0000005 at 0x4d7022, three runs): 0x70d6dd and 0x64ae7d stay off by default until one is cleared
	int g_hor_sites = 0x07;
	bool g_hor_plus = true;
	std::string g_fov_status = "not installed";
	float g_fov_seen[8] = {};
	std::atomic<int> g_fov_seen_n{0};

	float __cdecl hor_factor(float aspect)
	{
		constexpr float k169 = 16.0f / 9.0f;
		const bool wide = g_hor_plus && aspect > k169 * 1.001f && aspect < 10.0f;
		const int n = g_fov_seen_n.load();
		if (n < 8)
		{
			bool seen = false;
			for (int i = 0; i < n && !seen; ++i)
				seen = std::fabs(g_fov_seen[i] - aspect) < 0.001f;
			if (!seen)
			{
				g_fov_seen[n] = aspect;
				g_fov_seen_n = n + 1;
				log_msg("3D projection aspect %.4f: %s", aspect, wide ? "Hor+ (16:9 vertical FOV)" : "unchanged");
			}
		}
		return wide ? aspect / k169 : 1.0f;
	}

	__declspec(naked) void tan_camera_thunk()
	{
		__asm
		{
			call g_tan_thunk               // st0 = tan(fov / 2)
			sub esp, 4
			fstp dword ptr [esp]
			push dword ptr [esp + 28h]     // the caller's [esp+20h]: + return address + our slot
			call hor_factor
			add esp, 4
			fmul dword ptr [esp]
			add esp, 4
			ret
		}
	}

	__declspec(naked) void tan_camera2_thunk()
	{
		__asm
		{
			call g_tan_thunk
			sub esp, 4
			fstp dword ptr [esp]
			push dword ptr [ebp + 14h]
			call hor_factor
			add esp, 4
			fmul dword ptr [esp]
			add esp, 4
			ret
		}
	}

	float __cdecl hor_factor_wh(float w, float h)
	{
		return h > 0.0f ? hor_factor(w / h) : 1.0f;
	}

	// 0x64aca0: the aspect is the viewport's width / height, the caller's [esp+20h] / [esp+24h]
	__declspec(naked) void tan_camera5_thunk()
	{
		__asm
		{
			call g_tan_thunk
			sub esp, 4
			fstp dword ptr [esp]
			push dword ptr [esp + 2Ch]     // the caller's [esp+24h]: + return address + our slot
			push dword ptr [esp + 2Ch]     // the caller's [esp+20h] (one more push above it)
			call hor_factor_wh
			add esp, 8
			fmul dword ptr [esp]
			add esp, 4
			ret
		}
	}

	// the call at `call_site` (5 bytes, inside `expect` starting 4 bytes earlier) goes to `target`
	bool redirect_call(uintptr_t call_site, const uint8_t *expect, size_t len, void *target)
	{
		if (memcmp(reinterpret_cast<const void *>(call_site - 4), expect, len) != 0)
			return false;
		DWORD old = 0;
		if (!VirtualProtect(reinterpret_cast<void *>(call_site), 5, PAGE_EXECUTE_READWRITE, &old))
			return false;
		*reinterpret_cast<int32_t *>(call_site + 1) = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - (call_site + 5));
		VirtualProtect(reinterpret_cast<void *>(call_site), 5, old, &old);
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(call_site), 5);
		return true;
	}

	void install_fov_hooks()
	{
		if (!g_hor_plus)
		{
			g_fov_status = "off (HorPlus=0)";
			return;
		}
		if (reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) != 0x400000)
		{
			g_fov_status = "not GHWT_Definitive.exe: off";
			return;
		}
		const int on = g_hor_sites;
		const bool a = (on & 1) && redirect_call(kTanCamera, kTanCameraBytes, sizeof kTanCameraBytes, reinterpret_cast<void *>(&tan_camera_thunk));
		const bool b = (on & 2) && redirect_call(kTanCamera2, kTanCamera2Bytes, sizeof kTanCamera2Bytes, reinterpret_cast<void *>(&tan_camera2_thunk));
		const bool c = (on & 4) && redirect_call(kTanCamera3, kTanCamera3Bytes, sizeof kTanCamera3Bytes, reinterpret_cast<void *>(&tan_camera2_thunk));
		const bool d = (on & 8) && redirect_call(kTanCamera4, kTanCamera4Bytes, sizeof kTanCamera4Bytes, reinterpret_cast<void *>(&tan_camera2_thunk));
		const bool e = (on & 16) && redirect_call(kTanCamera5, kTanCamera5Bytes, sizeof kTanCamera5Bytes, reinterpret_cast<void *>(&tan_camera5_thunk));
		const int n = a + b + c + d + e;
		char buf[96];
		sprintf_s(buf, "Hor+ on %d of 5 projections (%d%d%d%d%d, HorPlusSites=%d)", n, a, b, c, d, e, on);
		g_fov_status = n ? buf : "unexpected game build: Hor+ off";
	}
