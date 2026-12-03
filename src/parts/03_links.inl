// shader tracking and element links (main thread writes, render thread reads).
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// ---- shader tracking (render thread) ----
	std::mutex g_map_mutex;
	std::unordered_map<uint64_t, uint32_t> g_shader_hash;   // shader object -> FNV-1a of its bytecode

	uint32_t fnv1a(const void *data, size_t size)
	{
		uint32_t h = 2166136261u;
		for (size_t i = 0; i < size; ++i)
			h = (h ^ static_cast<const uint8_t *>(data)[i]) * 16777619u;
		return h;
	}

	uint32_t g_cur_ps = 0;
	void *g_cur_rt0 = nullptr;          // render target 0 the game set (surface pointer)
	void *g_backbuffer = nullptr;       // the swap chain's back buffer (not AddRef'd; refreshed every Present)
	uint32_t g_bw = 0, g_bh = 0;        // its size
	bool g_ui_phase = false;           // the composite was drawn this frame: later back-buffer draws are UI
	D3DVIEWPORT9 g_vp_game = {}, g_vp_set = {};   // the game's viewport / the one we last set
	bool g_vp_ours = false;            // the device holds g_vp_set (else the game's own viewport)
	RECT g_sc_game = {}, g_sc_set = {};
	bool g_sc_ours = false;
	bool g_bars_done = false;          // side bars cleared this frame
	uint32_t g_mapped = 0, g_mapped_last = 0, g_known = 0, g_known_last = 0, g_special = 0, g_special_last = 0;
	bool g_logged = false;
	std::atomic<uint32_t> g_frame{ 0 };

	// ---- element links (main thread writes, render thread reads) ----
	struct Info
	{
		void *element = nullptr;
		uint32_t id = 0, tex = 0;
	};
	struct CloneInfo
	{
		void *orig = nullptr;
		Mode group = M_CENTRE;
		Info info;
		int scoped = -1;               // kScoped index whose element scope matched
#ifdef UW_DEV
		uint32_t chain[4] = {};        // ancestor ids, for the catalog / dump
		bool dump_trigger = false;     // under a screen whose untagged (movie) draw we want to see in a dump
#endif
	};
#ifdef UW_DEV
	// screens that play a full-screen movie through a draw the add-on can't tag: dumped once when they show up
	constexpr uint32_t kDumpTriggers[] = { 0xaed7cd2e /* loading_screen_container */, 0x04c9631b /* you_rock_container */ };
#endif
	std::mutex g_game_mutex;
	std::unordered_map<void *, Info> g_obj;              // original draw object -> owning element
	std::unordered_map<void *, CloneInfo> g_clone;       // renderer clone (or original) -> group mode
	std::unordered_map<void *, uint32_t> g_touch_left, g_touch_right;   // original draw object -> frame it touched an edge
	std::unordered_map<void *, uint32_t> g_group_left, g_group_right;   // element (group) -> frame
	bool g_hooks_ok = false;
	std::string g_hook_status = "not installed";

	// the draw object being drawn right now (render thread)
	Kind g_cur_kind = K_OTHER;
	void *g_cur_self = nullptr;
	CloneInfo g_cur_info;
	bool g_cur_has_info = false;

	// wide mode (map_ui -> the UP draw hooks): this draw's vertices get x' = g_wide_ox + x * g_wide_k
	bool g_wide_pending = false, g_draw_up = false;
	float g_wide_ox = 0, g_wide_k = 1;
	uint32_t g_wide_logged = 0;
	uint32_t g_draw_vertices = 0;
	bool g_draw_indexed = false;

	// The loading screen's background is a movie drawn with DrawPrimitiveUP (4 vertices: float4 position, colour,
	// float2 uv) drawn outside the sprite / text objects. In the device's DrawPrimitiveUP hook (movie_up below),
	// when map_ui flags that draw, its quad's height is scaled by the cover factor (its width already spans the
	// screen, the draw gets the full viewport), so the movie fills the screen without distortion.
	using DrawUpFn = HRESULT(__stdcall *)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, const void *, UINT);
	DrawUpFn g_up_orig = nullptr;
	bool g_cover_up_pending = false, g_up_logged = false;
	float g_cover_scale = 1;
	uint32_t g_movie_screen_frame = 0x80000000u, g_movie_covered_frame = 0x80000000u;

	HRESULT movie_up(IDirect3DDevice9 *dev, D3DPRIMITIVETYPE type, UINT prims, const void *data, UINT stride)
	{
		if (g_cover_up_pending && data != nullptr && prims == 2 && stride >= 28 && stride <= 64)
		{
			g_cover_up_pending = false;
			uint8_t buf[4 * 64];
			memcpy(buf, data, 4 * stride);
			float miny = 1e30f, maxy = -1e30f;
			for (int i = 0; i < 4; ++i)
			{
				const float y = *reinterpret_cast<const float *>(buf + i * stride + 4);
				miny = y < miny ? y : miny;
				maxy = y > maxy ? y : maxy;
			}
			const float cy = (miny + maxy) * 0.5f;
			for (int i = 0; i < 4; ++i)
			{
				float *y = reinterpret_cast<float *>(buf + i * stride + 4);
				*y = cy + (*y - cy) * g_cover_scale;
			}
			if (!g_up_logged)
			{
				g_up_logged = true;
				const float *v = static_cast<const float *>(data);
				char msg[220];
				sprintf_s(msg, "ghwtde_ultrawide: movie quad covered (x %.1f..%.1f, y %.1f..%.1f, w %.2f, stride %u, scale %.3f)",
					v[0], *reinterpret_cast<const float *>(static_cast<const uint8_t *>(data) + 2 * stride), miny, maxy, v[3], stride, g_cover_scale);
				log_msg("%s", msg);
			}
			return g_up_orig(dev, type, prims, buf, stride);
		}
		g_cover_up_pending = false;
		return g_up_orig(dev, type, prims, data, stride);
	}

	// the movie's vertex layout: float4 position at 0, D3DCOLOR at 16, float2 uv at 20
	bool is_movie_layout(IDirect3DDevice9 *dev)
	{
		IDirect3DVertexDeclaration9 *decl = nullptr;
		if (FAILED(dev->GetVertexDeclaration(&decl)) || decl == nullptr)
			return false;
		D3DVERTEXELEMENT9 el[MAXD3DDECLLENGTH + 1];
		UINT n = 0;
		bool ok = SUCCEEDED(decl->GetDeclaration(el, &n)) && n >= 4 &&
			el[0].Offset == 0 && el[0].Type == D3DDECLTYPE_FLOAT4 && el[0].Usage == D3DDECLUSAGE_POSITION &&
			el[1].Offset == 16 && el[1].Type == D3DDECLTYPE_D3DCOLOR &&
			el[2].Offset == 20 && el[2].Type == D3DDECLTYPE_FLOAT2 && el[2].Usage == D3DDECLUSAGE_TEXCOORD;
		decl->Release();
		return ok;
	}
