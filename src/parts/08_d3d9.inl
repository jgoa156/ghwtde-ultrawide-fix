// the Direct3D 9 hooks: device, draws, render targets, shaders, present / reset, the import hook.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// =========================================================================================================
	// Direct3D 9 hooks: the game's IDirect3DDevice9 (vtable slots), found through its Direct3DCreate9 import
	// =========================================================================================================

	constexpr int kCreateDevice = 16;                                   // IDirect3D9
	constexpr int kReset = 16, kPresent = 17, kSetRenderTarget = 37,    // IDirect3DDevice9
		kDrawPrimitive = 81, kDrawIndexedPrimitive = 82, kDrawPrimitiveUP = 83, kDrawIndexedPrimitiveUP = 84,
		kCreatePixelShader = 106, kSetPixelShader = 107;
	using Create9Fn = IDirect3D9 *(WINAPI *)(UINT);
	using CreateDeviceFn = HRESULT(__stdcall *)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *, IDirect3DDevice9 **);
	using ResetFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
	using PresentFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
	using SetRTFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, DWORD, IDirect3DSurface9 *);
	using DPFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
	using DIPFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
	using DIPUPFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void *, D3DFORMAT, const void *, UINT);
	using CreatePSFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, const DWORD *, IDirect3DPixelShader9 **);
	using SetPSFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, IDirect3DPixelShader9 *);
	Create9Fn g_create9 = nullptr;
	CreateDeviceFn g_create_device = nullptr;
	ResetFn g_reset = nullptr;
	PresentFn g_present = nullptr;
	SetRTFn g_set_rt = nullptr;
	DPFn g_dp = nullptr;
	DIPFn g_dip = nullptr;
	DIPUPFn g_dipup = nullptr;
	CreatePSFn g_create_ps = nullptr;
	SetPSFn g_set_ps = nullptr;
	void **g_d3d_vt = nullptr, **g_dev_vt = nullptr;
	bool g_in_ours = false;               // map_ui's own draws (sliced / tiled pieces) pass straight through
	bool g_composite_seen = false;
	std::unordered_map<void *, uint32_t> g_ps_hash;   // pixel shader -> FNV-1a of its bytecode (render thread)

	UINT prim_vertices(D3DPRIMITIVETYPE t, UINT n)
	{
		switch (t)
		{
		case D3DPT_POINTLIST: return n;
		case D3DPT_LINELIST: return n * 2;
		case D3DPT_LINESTRIP: return n + 1;
		case D3DPT_TRIANGLELIST: return n * 3;
		case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return n + 2;
		default: return 0;
		}
	}

	void refresh_backbuffer(IDirect3DDevice9 *dev)
	{
		IDirect3DSurface9 *s = nullptr;
		g_backbuffer = nullptr;
		if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &s)) && s != nullptr)
		{
			D3DSURFACE_DESC d = {};
			if (SUCCEEDED(s->GetDesc(&d)))
				g_bw = d.Width, g_bh = d.Height;
			g_backbuffer = s;
			s->Release();                 // the swap chain keeps it alive; only compared, never used
		}
	}

	void before_draw(IDirect3DDevice9 *dev, UINT vertices, bool indexed, bool up = false)
	{
		if (g_backbuffer == nullptr)
			refresh_backbuffer(dev);
		g_draw_vertices = vertices, g_draw_indexed = indexed, g_draw_up = up;
		g_wide_pending = false;
		g_in_ours = true;
		map_ui(dev);
		g_in_ours = false;
		if (g_cur_ps == g_composite_ps && g_backbuffer != nullptr && g_cur_rt0 == g_backbuffer)
		{
			g_ui_phase = true;                // from the next draw on
			if (!g_composite_seen)
			{
				g_composite_seen = true;
				log_msg("scene composite found (pixel shader %08x): UI drawn after it is mapped", g_composite_ps);
			}
		}
	}

	HRESULT __stdcall dp_hook(IDirect3DDevice9 *dev, D3DPRIMITIVETYPE t, UINT start, UINT n)
	{
		if (!g_in_ours)
			before_draw(dev, prim_vertices(t, n), false);
		return g_dp(dev, t, start, n);
	}

	HRESULT __stdcall dip_hook(IDirect3DDevice9 *dev, D3DPRIMITIVETYPE t, INT base, UINT minv, UINT nv, UINT start, UINT n)
	{
		if (!g_in_ours)
			before_draw(dev, prim_vertices(t, n), true);
		return g_dip(dev, t, base, minv, nv, start, n);
	}

	// wide mode: a copy of the draw's vertices with x' = ox + x * k (x = the first float of each vertex, screen pixels as
	// the full-screen 2D layer lays them out), or nullptr to draw them unchanged
	const void *wide_vertices(const void *data, UINT count, UINT stride)
	{
		static uint8_t *buf = nullptr;
		static size_t cap = 0;
		if (!g_wide_pending)
			return nullptr;
		g_wide_pending = false;
		if (data == nullptr || count == 0 || stride < 8)
			return nullptr;
		const size_t bytes = static_cast<size_t>(count) * stride;
		if (bytes > cap)
		{
			delete[] buf;
			cap = bytes * 2;
			buf = new uint8_t[cap];
		}
		memcpy(buf, data, bytes);
		float x0 = 1e30f, x1 = -1e30f;
		for (UINT i = 0; i < count; ++i)
		{
			float *x = reinterpret_cast<float *>(buf + static_cast<size_t>(i) * stride);
			x0 = *x < x0 ? *x : x0, x1 = *x > x1 ? *x : x1;
			*x = g_wide_ox + *x * g_wide_k;
		}
		if (g_wide_logged < 4)
		{
			++g_wide_logged;
			log_msg("wide: %s draw, %u vertices, stride %u, x %.1f..%.1f px -> %.1f..%.1f", g_cur_kind == K_TEXT ? "text" : "sprite",
				count, stride, x0, x1, g_wide_ox + x0 * g_wide_k, g_wide_ox + x1 * g_wide_k);
		}
		return buf;
	}

	HRESULT __stdcall dpup_hook(IDirect3DDevice9 *dev, D3DPRIMITIVETYPE t, UINT n, const void *data, UINT stride)
	{
		if (g_in_ours)
			return g_up_orig(dev, t, n, data, stride);
		before_draw(dev, prim_vertices(t, n), false, true);
		const void *w = wide_vertices(data, prim_vertices(t, n), stride);
		return movie_up(dev, t, n, w != nullptr ? w : data, stride);
	}

	HRESULT __stdcall dipup_hook(IDirect3DDevice9 *dev, D3DPRIMITIVETYPE t, UINT minv, UINT nv, UINT n, const void *idx, D3DFORMAT fmt,
	                             const void *data, UINT stride)
	{
		if (g_in_ours)
			return g_dipup(dev, t, minv, nv, n, idx, fmt, data, stride);
		before_draw(dev, prim_vertices(t, n), true, true);
		const void *w = wide_vertices(data, minv + nv, stride);
		return g_dipup(dev, t, minv, nv, n, idx, fmt, w != nullptr ? w : data, stride);
	}

	HRESULT __stdcall set_rt_hook(IDirect3DDevice9 *dev, DWORD index, IDirect3DSurface9 *s)
	{
		if (index == 0)
			g_cur_rt0 = s;
		return g_set_rt(dev, index, s);
	}

	// shader bytecode size: version token, instructions, end token (0x0000ffff)
	size_t shader_size(const DWORD *code)
	{
		size_t n = 0;
		__try
		{
			while (n < 65536 && code[n] != 0x0000ffff)
				++n;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return 0;
		}
		return n < 65536 ? (n + 1) * sizeof(DWORD) : 0;
	}

	HRESULT __stdcall create_ps_hook(IDirect3DDevice9 *dev, const DWORD *code, IDirect3DPixelShader9 **out)
	{
		const HRESULT hr = g_create_ps(dev, code, out);
		if (SUCCEEDED(hr) && out != nullptr && *out != nullptr && code != nullptr)
		{
			const size_t size = shader_size(code);
			g_ps_hash[*out] = size ? fnv1a(code, size) : 0;
		}
		return hr;
	}

	HRESULT __stdcall set_ps_hook(IDirect3DDevice9 *dev, IDirect3DPixelShader9 *ps)
	{
		const auto it = g_ps_hash.find(ps);
		g_cur_ps = it != g_ps_hash.end() ? it->second : 0;
		return g_set_ps(dev, ps);
	}

	HRESULT __stdcall present_hook(IDirect3DDevice9 *dev, const RECT *src, const RECT *dst, HWND wnd, const RGNDATA *dirty)
	{
		const HRESULT hr = g_present(dev, src, dst, wnd, dirty);
		refresh_backbuffer(dev);
		g_cur_rt0 = g_backbuffer;             // a new frame starts on the back buffer
		end_frame();
		return hr;
	}

	HRESULT __stdcall reset_hook(IDirect3DDevice9 *dev, D3DPRESENT_PARAMETERS *pp)
	{
		g_backbuffer = g_cur_rt0 = nullptr;
		const HRESULT hr = g_reset(dev, pp);
		if (SUCCEEDED(hr))
			refresh_backbuffer(dev);
		return hr;
	}

	template <typename Fn> void hook_slot(void **vt, int slot, void *hook, Fn &orig)
	{
		DWORD old = 0;
		if (!VirtualProtect(&vt[slot], sizeof(void *), PAGE_EXECUTE_READWRITE, &old))
			return;
		orig = reinterpret_cast<Fn>(vt[slot]);
		vt[slot] = hook;
		VirtualProtect(&vt[slot], sizeof(void *), old, &old);
	}

	void hook_device(IDirect3DDevice9 *dev)
	{
		void **vt = *reinterpret_cast<void ***>(dev);
		if (vt == g_dev_vt)
			return;                           // this device class is hooked already
		if (g_dev_vt != nullptr)
		{
			log_msg("a second device class showed up: left alone");
			return;
		}
		g_dev_vt = vt;
		hook_slot(vt, kReset, reinterpret_cast<void *>(&reset_hook), g_reset);
		hook_slot(vt, kPresent, reinterpret_cast<void *>(&present_hook), g_present);
		hook_slot(vt, kSetRenderTarget, reinterpret_cast<void *>(&set_rt_hook), g_set_rt);
		hook_slot(vt, kDrawPrimitive, reinterpret_cast<void *>(&dp_hook), g_dp);
		hook_slot(vt, kDrawIndexedPrimitive, reinterpret_cast<void *>(&dip_hook), g_dip);
		hook_slot(vt, kDrawPrimitiveUP, reinterpret_cast<void *>(&dpup_hook), g_up_orig);
		hook_slot(vt, kDrawIndexedPrimitiveUP, reinterpret_cast<void *>(&dipup_hook), g_dipup);
		hook_slot(vt, kCreatePixelShader, reinterpret_cast<void *>(&create_ps_hook), g_create_ps);
		hook_slot(vt, kSetPixelShader, reinterpret_cast<void *>(&set_ps_hook), g_set_ps);
		refresh_backbuffer(dev);
		g_cur_rt0 = g_backbuffer;
		log_msg("device hooked (back buffer %ux%u); per-element modes: %s", g_bw, g_bh, g_hook_status.c_str());
	}

	HRESULT __stdcall create_device_hook(IDirect3D9 *d3d, UINT adapter, D3DDEVTYPE type, HWND wnd, DWORD flags,
	                                     D3DPRESENT_PARAMETERS *pp, IDirect3DDevice9 **out)
	{
		const HRESULT hr = g_create_device(d3d, adapter, type, wnd, flags, pp, out);
		if (SUCCEEDED(hr) && out != nullptr && *out != nullptr)
			hook_device(*out);
		return hr;
	}

	IDirect3D9 *WINAPI create9_hook(UINT sdk)
	{
		// The 2D hooks go in here, not in DllMain: by now every ASI plugin has started. GH5 / WoR HUD plugins up to
		// 2.19b (the 0.51 release ships 1.82) check the original bytes of the transform update (0x5a05e0) when they
		// start and stay inert if they changed, and the ASI loader starts ghwtde_ultrawide.asi first. 2.20+ no longer
		// check it; keep this point while older HUD plugins are in use. 1.0 hooked at the same point, as a ReShade
		// add-on loaded with the Direct3D runtime.
		static bool game_hooks = false;
		if (!game_hooks)
		{
			game_hooks = true;
			install_game_hooks();
			log_msg("game hooks at Direct3DCreate9: per-element modes %s", g_hook_status.c_str());
		}
		IDirect3D9 *d = g_create9(sdk);
		if (d != nullptr)
		{
			void **vt = *reinterpret_cast<void ***>(d);
			if (g_d3d_vt == nullptr)
			{
				g_d3d_vt = vt;
				hook_slot(vt, kCreateDevice, reinterpret_cast<void *>(&create_device_hook), g_create_device);
			}
		}
		return d;
	}

	const char *d3d9_provider()
	{
		static char name[MAX_PATH];
		HMODULE m = GetModuleHandleA("d3d9.dll");
		if (m == nullptr || GetModuleFileNameA(m, name, MAX_PATH) == 0)
			return "d3d9.dll not loaded yet";
		return name;
	}

	// the game's import of d3d9!Direct3DCreate9 points at our hook
	bool hook_import()
	{
		uint8_t *base = reinterpret_cast<uint8_t *>(GetModuleHandleW(nullptr));
		auto *dos = reinterpret_cast<IMAGE_DOS_HEADER *>(base);
		auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
		const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		for (auto *imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress); imp->Name != 0; ++imp)
		{
			if (_stricmp(reinterpret_cast<const char *>(base + imp->Name), "d3d9.dll") != 0)
				continue;
			auto *names = reinterpret_cast<IMAGE_THUNK_DATA *>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
			auto *iat = reinterpret_cast<IMAGE_THUNK_DATA *>(base + imp->FirstThunk);
			for (; names->u1.AddressOfData != 0; ++names, ++iat)
			{
				if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
					continue;
				const auto *by_name = reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData);
				if (strcmp(reinterpret_cast<const char *>(by_name->Name), "Direct3DCreate9") != 0)
					continue;
				DWORD old = 0;
				if (!VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &old))
					return false;
				g_create9 = reinterpret_cast<Create9Fn>(iat->u1.Function);
				iat->u1.Function = reinterpret_cast<uintptr_t>(&create9_hook);
				VirtualProtect(&iat->u1.Function, sizeof(void *), old, &old);
				return true;
			}
		}
		return false;
	}
