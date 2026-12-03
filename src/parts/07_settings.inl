// reading ghwtde_ultrawide.ini.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// ---- settings (ghwtde_ultrawide.ini, else ReShade.ini's [GHWTDE_ULTRAWIDE] as in 1.0) ----
	char g_ini[MAX_PATH] = {}, g_ini_reshade[MAX_PATH] = {};

	bool read_string(const char *key, char *buf, size_t size)
	{
		for (const char *ini : { g_ini, g_ini_reshade })
		{
			if (ini[0] == 0)
				continue;
			GetPrivateProfileStringA("GHWTDE_ULTRAWIDE", key, "\x01", buf, static_cast<DWORD>(size), ini);
			if (!(buf[0] == 1 && buf[1] == 0))
				return true;
		}
		buf[0] = 0;
		return false;
	}

	void read_bool(const char *key, bool &v)
	{
		char buf[16];
		if (read_string(key, buf, sizeof buf))
			v = atoi(buf) != 0;
	}

	void read_int(const char *key, int &v)
	{
		char buf[16];
		if (read_string(key, buf, sizeof buf))
			v = atoi(buf);
	}

	Mode parse_mode(const char *s, Mode fallback)
	{
		for (int i = 0; i < M_COUNT; ++i)
			if (_stricmp(s, kModeNames[i]) == 0)
				return static_cast<Mode>(i);
		return fallback;
	}

	// "ID[:a:b], ID[:a:b], ..." (hex ids; a/b = band for slice / tile)
	template <typename F> void for_each_item(const char *key, F f)
	{
		char buf[4096] = {};
		if (!read_string(key, buf, sizeof buf))
			return;
		for (char *ctx = nullptr, *tok = strtok_s(buf, ", ;", &ctx); tok != nullptr; tok = strtok_s(nullptr, ", ;", &ctx))
		{
			char *rest = nullptr;
			const uint32_t id = static_cast<uint32_t>(strtoul(tok, &rest, 16));
			float a = -1, b = -1, c = 0;
			if (rest != nullptr && *rest == ':')
			{
				a = static_cast<float>(strtod(rest + 1, &rest));
				if (rest != nullptr && *rest == ':')
				{
					b = static_cast<float>(strtod(rest + 1, &rest));
					if (rest != nullptr && *rest == ':')
						c = static_cast<float>(strtod(rest + 1, &rest));
				}
			}
			f(id, a, b, c);
		}
	}

	void read_tex(const char *key, Mode m)
	{
		for_each_item(key, [m](uint32_t id, float a, float b, float c) {
			TexRule r;
			r.mode = m;
			r.feather = c;
			if (a >= 0 && b > a && b <= 1)
				r.a = a, r.b = b;
			else if (m == M_SLICE || m == M_TILE)
				r.a = 0.25f, r.b = 0.75f;
			g_tex_rules[id] = r;
		});
	}

	void read_ids(const char *key, Mode m)
	{
		for_each_item(key, [m](uint32_t id, float, float, float) { g_id_modes[id] = m; });
	}

	void read_mode(const char *key, Mode &m)
	{
		char buf[32] = {};
		if (read_string(key, buf, sizeof buf))
			m = parse_mode(buf, m);
	}

	void load_settings()
	{
		read_bool("Enabled", g_enabled);
		read_bool("ElementModes", g_element_modes);
		read_bool("LoadingFill", g_loading_fill);
		read_bool("AutoAnchor", g_auto_anchor);
		read_bool("AnchorInHud", g_anchor_in_hud);
		read_bool("HorPlus", g_hor_plus);
		read_int("HorPlusSites", g_hor_sites);
		read_int("MinImageSize", g_min_image);
		read_mode("FullScreenImages", g_full_image);
		read_mode("FullWidth", g_full_other);
		char hex[16] = {};
		if (read_string("CompositePS", hex, sizeof hex))
			g_composite_ps = static_cast<uint32_t>(strtoul(hex, nullptr, 16));
		g_tex_rules.clear();
		g_id_modes.clear();
		for (const auto &r : kDefaultTex)
			g_tex_rules[r.first] = r.second;
		for (const auto &f : kNamedFrames)
			for (int n = 0; n < f.count; ++n)
			{
				char name[96];
				sprintf_s(name, "%s%d", f.prefix, n);
				g_tex_rules[qbkey(name)] = f.rule;
			}
		for (const auto &r : kDefaultIds)
			g_id_modes[r.id] = r.mode;
		read_tex("Stretch", M_STRETCH);
		read_tex("Cover", M_COVER);
		read_tex("Slice", M_SLICE);
		read_tex("Tile", M_TILE);
		read_tex("Keep", M_KEEP);
		read_ids("Left", M_LEFT);
		read_ids("Right", M_RIGHT);
		read_ids("Centre", M_CENTRE);
		read_ids("Bars", M_BARS);
		read_ids("Wide", M_WIDE);
#ifdef UW_DEV
		read_bool("Catalog", g_catalog_on);
		// DumpFrames: dump these frames' 2D draws (frame numbers, comma-separated; for test runs without a keyboard)
		g_dump_frames.clear();
		char buf[512] = {};
		if (read_string("DumpFrames", buf, sizeof buf))
			for (char *ctx = nullptr, *tok = strtok_s(buf, ", ;", &ctx); tok != nullptr; tok = strtok_s(nullptr, ", ;", &ctx))
				g_dump_frames.insert(static_cast<uint32_t>(strtoul(tok, nullptr, 10)));
#endif
	}
