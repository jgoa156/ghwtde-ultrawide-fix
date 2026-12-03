// the game-side hooks: element transform, sprite / text draw, clone and destructor.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// =========================================================================================================
	// game hooks
	// =========================================================================================================

	using DrawFn = void(__fastcall *)(void *self, void *edx);
	using CloneFn = void *(__fastcall *)(void *self, void *edx);
	using DtorFn = void *(__fastcall *)(void *self, void *edx, unsigned flags);
	using TransformFn = void(__fastcall *)(void *element, void *edx);
	DrawFn g_sprite_draw = nullptr, g_text_draw = nullptr;
	CloneFn g_sprite_clone = nullptr, g_text_clone = nullptr;
	DtorFn g_sprite_dtor = nullptr, g_text_dtor = nullptr;
	TransformFn g_transform = nullptr;

	template <typename T> T rd(const void *p, size_t off) { return *reinterpret_cast<const T *>(static_cast<const uint8_t *>(p) + off); }

	// the 2D draw object behind an Nx object pointer field, or nullptr
	void *draw_of(void *element, size_t field, uintptr_t nx_vt, size_t draw_off, uintptr_t draw_vt)
	{
		void *nx = rd<void *>(element, field);
		if (nx == nullptr || rd<uintptr_t>(nx, 0) != nx_vt)
			return nullptr;
		void *d = rd<void *>(nx, draw_off);
		return d != nullptr && rd<uintptr_t>(d, 0) == draw_vt ? d : nullptr;
	}

	// the 2D draw objects (sSprite / SText, text shadow) of a sprite or text element; returns how many
	int draw_objects_of(void *element, void **out, uint32_t &tex)
	{
		int n = 0;
		__try
		{
			const uintptr_t vt = rd<uintptr_t>(element, 0);
			if (vt == kVtSpriteElement)
			{
				tex = rd<uint32_t>(element, kElementTexture);
				if (void *d = draw_of(element, kSpriteElementNx, kVtNxSprite, kNxSpriteDraw, kVtSSprite))
					out[n++] = d;
			}
			else if (vt == kVtTextElement)
			{
				if (void *d = draw_of(element, kTextElementNx, kVtXboxText, kXboxTextDraw, kVtSText))
					out[n++] = d;
				if (void *d = draw_of(element, kTextElementShadow, kVtXboxText, kXboxTextDraw, kVtSText))
					out[n++] = d;
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return 0;
		}
		return n;
	}

	// element and its ancestors (pointer + id), up to max; returns the count (0 if the element is gone)
	int read_chain(void *element, void **elems, uint32_t *ids, int max)
	{
		int n = 0;
		__try
		{
			for (void *e = element; e != nullptr && n < max; e = rd<void *>(e, kElementParent))
			{
				elems[n] = e;
				ids[n] = rd<uint32_t>(e, kElementId);
				++n;
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return 0;
		}
		return n;
	}

	void __fastcall transform_hook(void *element, void *)
	{
		g_transform(element, nullptr);
		if (!g_element_modes)
			return;
		void *d[2];
		Info info;
		const int n = draw_objects_of(element, d, info.tex);
		if (n == 0)
			return;
		info.element = element;
		void *e[1];
		uint32_t id[1];
		if (read_chain(element, e, id, 1) == 1)
			info.id = id[0];
		std::lock_guard<std::mutex> lock(g_game_mutex);
		for (int i = 0; i < n; ++i)
			g_obj[d[i]] = info;
	}

	bool recent(const std::unordered_map<void *, uint32_t> &m, void *key, uint32_t now)
	{
		const auto it = m.find(key);
		return it != m.end() && now - it->second <= 4;
	}

	// called on the main thread when the renderer copy of a draw object is made: works out its group mode
	void note_clone(void *orig, void *clone)
	{
		Info info;
		{
			std::lock_guard<std::mutex> lock(g_game_mutex);
			const auto it = g_obj.find(orig);
			if (it == g_obj.end())
				return;
			info = it->second;
		}
		void *elems[24];
		uint32_t ids[24];
		const int n = read_chain(info.element, elems, ids, 24);
		CloneInfo ci;
		ci.orig = orig;
		ci.info = info;
#ifdef UW_DEV
		for (int i = 1; i < n && i <= 4; ++i)
			ci.chain[i - 1] = ids[i];
#endif
		bool in_hud = false;
		Mode forced = M_COUNT;
		for (int i = 0; i < n; ++i)
		{
#ifdef UW_DEV
			for (uint32_t t : kDumpTriggers)
				ci.dump_trigger = ci.dump_trigger || ids[i] == t;
#endif
			in_hud = in_hud || ids[i] == kHudRoot;
			const auto f = g_id_modes.find(ids[i]);
			if (forced == M_COUNT && f != g_id_modes.end())
				forced = f->second;            // the nearest listed ancestor decides
		}
		for (int r = 0; r < static_cast<int>(sizeof kScoped / sizeof kScoped[0]) && ci.scoped < 0; ++r)
			if (kScoped[r].tex != 0 && kScoped[r].tex == info.tex)
				for (int i = 1; i < n; ++i)
					if (ids[i] == kScoped[r].under)
					{
						ci.scoped = r;
						break;
					}
		const bool may_anchor = !(in_hud && !g_anchor_in_hud);
		const uint32_t now = g_frame.load();
		{
			std::lock_guard<std::mutex> lock(g_game_mutex);
			if (forced != M_COUNT)
				ci.group = forced;
			else if (g_auto_anchor && may_anchor)
			{
				// experimental: a sprite touching an edge pins itself and its descendants
				if (recent(g_touch_left, orig, now))
					g_group_left[info.element] = now;
				if (recent(g_touch_right, orig, now))
					g_group_right[info.element] = now;
				for (int i = 0; i < n; ++i)
				{
					if (recent(g_group_left, elems[i], now))
					{
						ci.group = M_LEFT;
						break;
					}
					if (recent(g_group_right, elems[i], now))
					{
						ci.group = M_RIGHT;
						break;
					}
				}
			}
			g_clone[clone] = ci;
			if (clone != orig)
				g_clone[orig] = ci;   // in case the original itself gets drawn
		}
	}

	void forget(void *d)
	{
		std::lock_guard<std::mutex> lock(g_game_mutex);
		g_obj.erase(d);
		g_clone.erase(d);
		g_touch_left.erase(d);
		g_touch_right.erase(d);
	}

	void begin_draw(Kind kind, void *self)
	{
		g_cur_kind = kind;
		g_cur_self = self;
		std::lock_guard<std::mutex> lock(g_game_mutex);
		const auto it = g_clone.find(self);
		g_cur_has_info = it != g_clone.end();
		if (g_cur_has_info)
			g_cur_info = it->second;
	}

	void __fastcall sprite_draw_hook(void *self, void *)
	{
		begin_draw(K_SPRITE, self);
		g_sprite_draw(self, nullptr);
		g_cur_kind = K_OTHER;
		g_cur_has_info = false;
	}

	// SText::Draw only queues glyphs; the game draws the queue when it fills up or at the end of a run of texts
	// (EndDraw), so one draw call could mix texts of different groups. Flushing here draws each text's glyphs while
	// its group is known (the flush returns at once when nothing is queued).
	using FlushFn = void(__fastcall *)(void *self, void *edx);
	constexpr uintptr_t kTextFlush = 0x6b65e0;
	constexpr uint8_t kTextFlushPrologue[] = { 0x83, 0x3D, 0x98, 0x17, 0xF8, 0x00, 0x00 };   // cmp [0xf81798], 0
	bool g_text_flush = false;

	void __fastcall text_draw_hook(void *self, void *)
	{
		begin_draw(K_TEXT, self);
		g_text_draw(self, nullptr);
		if (g_text_flush)
			reinterpret_cast<FlushFn>(kTextFlush)(self, nullptr);
		g_cur_kind = K_OTHER;
		g_cur_has_info = false;
	}

	void *__fastcall sprite_clone_hook(void *self, void *)
	{
		void *c = g_sprite_clone(self, nullptr);
		if (c != nullptr && g_element_modes)
			note_clone(self, c);
		return c;
	}

	void *__fastcall text_clone_hook(void *self, void *)
	{
		void *c = g_text_clone(self, nullptr);
		if (c != nullptr && g_element_modes)
			note_clone(self, c);
		return c;
	}

	void *__fastcall sprite_dtor_hook(void *self, void *, unsigned flags)
	{
		forget(self);
		return g_sprite_dtor(self, nullptr, flags);
	}

	void *__fastcall text_dtor_hook(void *self, void *, unsigned flags)
	{
		forget(self);
		return g_text_dtor(self, nullptr, flags);
	}

	// 5-byte jmp at site to target; the first `len` bytes (whole instructions) move to a trampoline
	void *install_jmp(uintptr_t site, size_t len, void *target)
	{
		uint8_t *tramp = static_cast<uint8_t *>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		if (!tramp)
			return nullptr;
		memcpy(tramp, reinterpret_cast<const void *>(site), len);
		tramp[len] = 0xE9;
		*reinterpret_cast<int32_t *>(tramp + len + 1) = static_cast<int32_t>((site + len) - reinterpret_cast<uintptr_t>(tramp + len + 5));
		DWORD old = 0;
		if (!VirtualProtect(reinterpret_cast<void *>(site), len, PAGE_EXECUTE_READWRITE, &old))
			return nullptr;
		uint8_t *p = reinterpret_cast<uint8_t *>(site);
		p[0] = 0xE9;
		*reinterpret_cast<int32_t *>(p + 1) = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - (site + 5));
		for (size_t i = 5; i < len; ++i)
			p[i] = 0x90;
		VirtualProtect(p, len, old, &old);
		FlushInstructionCache(GetCurrentProcess(), p, len);
		return tramp;
	}

	template <typename Fn> void patch_slot(uintptr_t vt, int slot, Fn hook, Fn &orig)
	{
		uintptr_t *p = reinterpret_cast<uintptr_t *>(vt) + slot;
		DWORD old = 0;
		VirtualProtect(p, 4, PAGE_READWRITE, &old);
		orig = reinterpret_cast<Fn>(*p);
		*p = reinterpret_cast<uintptr_t>(hook);
		VirtualProtect(p, 4, old, &old);
	}

	void install_game_hooks()
	{
		HMODULE exe = GetModuleHandleW(nullptr);
		wchar_t path[MAX_PATH] = {};
		GetModuleFileNameW(exe, path, MAX_PATH);
		const wchar_t *name = wcsrchr(path, L'\\');
		name = name ? name + 1 : path;
		if (_wcsicmp(name, L"GHWT_Definitive.exe") != 0 || reinterpret_cast<uintptr_t>(exe) != 0x400000)
		{
			g_hook_status = "not GHWT_Definitive.exe: per-element modes off";
			return;
		}
		const uintptr_t *sv = reinterpret_cast<const uintptr_t *>(kVtSSprite), *tv = reinterpret_cast<const uintptr_t *>(kVtSText);
		const bool match = sv[0] == kSSpriteFns[0] && sv[1] == kSSpriteFns[1] && sv[4] == kSSpriteFns[2] &&
			tv[0] == kSTextFns[0] && tv[1] == kSTextFns[1] && tv[4] == kSTextFns[2] &&
			memcmp(reinterpret_cast<const void *>(kTransformUpdate), kTransformPrologue, sizeof kTransformPrologue) == 0;
		if (!match)
		{
			g_hook_status = "unexpected game build (or another mod hooks the 2D draw): per-element modes off";
			return;
		}
		g_transform = reinterpret_cast<TransformFn>(install_jmp(kTransformUpdate, sizeof kTransformPrologue, reinterpret_cast<void *>(&transform_hook)));
		if (g_transform == nullptr)
		{
			g_hook_status = "transform hook failed: per-element modes off";
			return;
		}
		patch_slot<DtorFn>(kVtSSprite, 0, &sprite_dtor_hook, g_sprite_dtor);
		patch_slot<CloneFn>(kVtSSprite, 1, &sprite_clone_hook, g_sprite_clone);
		patch_slot<DrawFn>(kVtSSprite, 4, &sprite_draw_hook, g_sprite_draw);
		patch_slot<DtorFn>(kVtSText, 0, &text_dtor_hook, g_text_dtor);
		patch_slot<CloneFn>(kVtSText, 1, &text_clone_hook, g_text_clone);
		patch_slot<DrawFn>(kVtSText, 4, &text_draw_hook, g_text_draw);
		g_text_flush = memcmp(reinterpret_cast<const void *>(kTextFlush), kTextFlushPrologue, sizeof kTextFlushPrologue) == 0;
		g_hooks_ok = true;
		g_hook_status = g_text_flush ? "installed" : "installed (text flush not found: text follows its group only per batch)";
	}
