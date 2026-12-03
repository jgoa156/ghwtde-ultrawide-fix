// the 2D layer: sprite geometry, per-mode transforms, banding, map_ui, frame end.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// =========================================================================================================
	// D3D side
	// =========================================================================================================

	struct SpriteGeom
	{
		uint8_t *v = nullptr;
		size_t stride = 0x1c;
		float minx = 0, maxx = 0, miny = 0, maxy = 0;
		int tw = 0, th = 0;
	};

	bool sprite_geom(void *self, SpriteGeom &g)
	{
		__try
		{
			g.stride = (rd<uint32_t>(self, kSpriteFlags) >> 3 & 1) ? 0x24 : 0x1c;
			g.v = reinterpret_cast<uint8_t *>(kSpriteVerts);
			g.minx = g.miny = 1e30f;
			g.maxx = g.maxy = -1e30f;
			for (int i = 0; i < 4; ++i)
			{
				const float x = *reinterpret_cast<float *>(g.v + i * g.stride), y = *reinterpret_cast<float *>(g.v + i * g.stride + 4);
				g.minx = x < g.minx ? x : g.minx;
				g.maxx = x > g.maxx ? x : g.maxx;
				g.miny = y < g.miny ? y : g.miny;
				g.maxy = y > g.maxy ? y : g.maxy;
			}
			const uint8_t *tex = rd<const uint8_t *>(self, kSpriteTex);
			if (tex != nullptr)
				g.tw = rd<uint16_t>(tex, 0xe), g.th = rd<uint16_t>(tex, 0x10);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	void text_pos(void *self, float &x, float &y)
	{
		__try
		{
			x = rd<float>(self, kTextPos), y = rd<float>(self, kTextPos + 4);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
		}
	}

	bool same_vp(const D3DVIEWPORT9 &a, const D3DVIEWPORT9 &b) { return memcmp(&a, &b, sizeof a) == 0; }
	bool same_rc(const RECT &a, const RECT &b) { return memcmp(&a, &b, sizeof a) == 0; }

	// x placement of each mode: x' = off + x * scale
	void mode_xform(Mode m, float bw, float w169, float &off, float &scale)
	{
		const float k = w169 / bw, ox = (bw - w169) * 0.5f;
		switch (m)
		{
		case M_LEFT: off = 0, scale = k; break;
		case M_RIGHT: off = 2 * ox, scale = k; break;
		case M_STRETCH: case M_COVER: case M_SLICE: case M_TILE: case M_SPAN: case M_FILL_LEFT: case M_FILL_RIGHT:
			off = 0, scale = 1;
			break;
		default: off = ox, scale = k; break;
		}
	}

	void apply_mode(IDirect3DDevice9 *dev, Mode m, float bw, float w169)
	{
		float off, scale;
		mode_xform(m, bw, w169, off, scale);   // wide: the scissor as centre (the vertices move there too)

		DWORD scissor = FALSE;
		if (SUCCEEDED(dev->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissor)) && scissor)
		{
			RECT r;
			if (SUCCEEDED(dev->GetScissorRect(&r)))
			{
				if (!(g_sc_ours && same_rc(r, g_sc_set)))
					g_sc_game = r;            // the game set a new one
				RECT t = g_sc_game;
				t.left = static_cast<LONG>(off + g_sc_game.left * scale + 0.5f);
				t.right = static_cast<LONG>(off + g_sc_game.right * scale + 0.5f);
				// wide: a clip window wider than the screen comes clamped to the backbuffer on the right (its left
				// edge comes through negative and maps past the screen's left edge), so a right edge at the full
				// width stays there instead of landing on the 16:9 edge (GH5 / WoR HUD 2.13 run 2026-12-02: notes
				// cut at 2240 of 2560)
				if (m == M_WIDE && g_sc_game.right >= static_cast<LONG>(bw) - 1)
					t.right = static_cast<LONG>(bw);
				if (!same_rc(t, r))
					dev->SetScissorRect(&t);
				g_sc_set = t;
				g_sc_ours = true;
			}
		}

		D3DVIEWPORT9 vp = {};
		if (FAILED(dev->GetViewport(&vp)))
			return;
		if (!(g_vp_ours && same_vp(vp, g_vp_set)))
			g_vp_game = vp;
		if (m == M_WIDE)
			off = 0, scale = 1;                      // wide: the full viewport, the vertices remapped instead
		D3DVIEWPORT9 t = g_vp_game;
		t.X = static_cast<DWORD>(off + g_vp_game.X * scale + 0.5f);
		t.Width = static_cast<DWORD>(g_vp_game.Width * scale + 0.5f);
		if (!same_vp(t, vp))
			dev->SetViewport(&t);
		g_vp_set = t;
		g_vp_ours = true;
	}

	// black over the screen outside the centred 16:9 picture (once per frame)
	void clear_bars(IDirect3DDevice9 *dev, uint32_t bw, uint32_t bh, float w169)
	{
		if (g_bars_done)
			return;
		g_bars_done = true;
		const LONG ox = static_cast<LONG>((bw - w169) * 0.5f + 0.5f);
		DWORD scissor = FALSE;
		dev->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissor);
		if (scissor)
			dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
		D3DVIEWPORT9 full = { 0, 0, bw, bh, 0.0f, 1.0f };
		dev->SetViewport(&full);
		const D3DRECT r[2] = { { 0, 0, ox, static_cast<LONG>(bh) }, { static_cast<LONG>(bw) - ox, 0, static_cast<LONG>(bw), static_cast<LONG>(bh) } };
		dev->Clear(2, r, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 1.0f, 0);
		if (g_vp_ours)
			dev->SetViewport(&g_vp_set);
		if (scissor)
			dev->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
	}

	// one piece of a full-screen sprite: the image's [f0, f1] (fractions of its width) drawn at screen x [x0, x1].
	// Vertices left of mid are the sprite's left corners. draw = issue it now (else leave it for the game's draw).
	void sprite_piece(IDirect3DDevice9 *dev, SpriteGeom &g, const uint8_t *orig, float mid, float ul, float ur,
		float x0, float x1, float f0, float f1, bool draw, float alpha0 = 1, float alpha1 = 1)
	{
		memcpy(g.v, orig, 4 * g.stride);
		for (int i = 0; i < 4; ++i)
		{
			float *x = reinterpret_cast<float *>(g.v + i * g.stride), *u = reinterpret_cast<float *>(g.v + i * g.stride + kVertU);
			const bool left = *x < mid;
			*x = left ? x0 : x1;
			*u = ul + (ur - ul) * (left ? f0 : f1);
			const float am = left ? alpha0 : alpha1;
			if (am < 1)
			{
				uint32_t *c = reinterpret_cast<uint32_t *>(g.v + i * g.stride + 0x10);   // ARGB
				*c = (*c & 0x00ffffffu) | static_cast<uint32_t>((*c >> 24) * am + 0.5f) << 24;
			}
		}
		if (draw)
			dev->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, g.v, static_cast<UINT>(g.stride));
	}

	// slice: [0,a] keeps its proportions at the left edge, [b,1] at the right edge, [a,b] stretches in between.
	// span: the same between the sprite's own edges once they are pinned to the screen's left / right edges.
	// tile: [a,b] repeats at its true proportions across the screen, mirrored every other copy so neighbours meet
	// seamlessly, anchored so the first copy continues the image right where [0,a] ends; [0,a] and [b,1] stay where
	// the centred picture puts them, [0,a]'s left edge fading in over the copies (feather).
	void draw_banded(IDirect3DDevice9 *dev, SpriteGeom &g, Mode m, const TexRule &rule, float fw, float w169)
	{
		uint8_t orig[4 * 0x24];
		memcpy(orig, g.v, 4 * g.stride);
		const float mid = (g.minx + g.maxx) * 0.5f;
		float ul = 0, ur = 1;
		for (int i = 0; i < 4; ++i)
		{
			const float x = *reinterpret_cast<const float *>(orig + i * g.stride), u = *reinterpret_cast<const float *>(orig + i * g.stride + kVertU);
			(x < mid ? ul : ur) = u;
		}
		const float k = w169 / fw, ox = (fw - w169) * 0.5f;
		const float tw = (g.maxx - g.minx) * k;               // the image's width at its true proportions
		const float a = rule.a, b = rule.b;
		if (m == M_SLICE || m == M_SPAN)
		{
			// span: the left edge pinned left, the right edge pinned right (left / right modes), stretched between
			const float x0 = m == M_SPAN ? g.minx * k : g.minx, x1 = m == M_SPAN ? 2 * ox + g.maxx * k : g.maxx;
			const float xa = x0 + a * tw, xb = x1 - (1 - b) * tw;
			if (a > 0)
				sprite_piece(dev, g, orig, mid, ul, ur, x0, xa, 0, a, true);
			if (b < 1)
				sprite_piece(dev, g, orig, mid, ul, ur, xb, x1, b, 1, true);
			sprite_piece(dev, g, orig, mid, ul, ur, xa, xb, a, b, false);
			return;
		}
		// tile
		const float band = (b - a) * tw, start = ox + g.minx * k, anchor = start + a * tw;
		if (band > 8)
		{
			const int j0 = static_cast<int>(std::floor((g.minx - anchor) / band)), j1 = static_cast<int>(std::ceil((g.maxx - anchor) / band));
			for (int j = j0; j < j1; ++j)
			{
				const float x0 = anchor + j * band, xs = x0 < g.minx ? g.minx : x0, xe = x0 + band > g.maxx ? g.maxx : x0 + band;
				const bool flip = (j & 1) != 0;
				const auto f = [&](float x) { const float t = (x - x0) / band; return flip ? b - (b - a) * t : a + (b - a) * t; };
				if (xe > xs)
					sprite_piece(dev, g, orig, mid, ul, ur, xs, xe, f(xs), f(xe), true);
			}
		}
		if (b < 1)
			sprite_piece(dev, g, orig, mid, ul, ur, start + b * tw, start + tw, b, 1, true);
		const float fe = rule.feather > 0 && rule.feather < a ? rule.feather : 0;
		if (fe > 0)
			sprite_piece(dev, g, orig, mid, ul, ur, start, start + fe * tw, 0, fe, true, 0, 1);
		sprite_piece(dev, g, orig, mid, ul, ur, start + fe * tw, start + a * tw, fe, a, false);
	}

	const TexRule *tex_rule(uint32_t tex)
	{
		const auto it = g_tex_rules.find(tex);
		return it != g_tex_rules.end() ? &it->second : nullptr;
	}

#ifdef UW_DEV
#include "dev_dump.inl"
#else
	void dev_draw(IDirect3DDevice9 *, Mode, const SpriteGeom *, float, float) {}
	void dev_end_frame(uint32_t) {}
	void dev_paths(const char *) {}
	void dev_exit() {}
#endif

	void map_ui(IDirect3DDevice9 *dev)
	{
		if (!g_enabled || !g_ui_phase || g_backbuffer == nullptr || g_cur_rt0 != g_backbuffer)
			return;
		const uint32_t bw = g_bw, bh = g_bh;
		if (bh == 0 || bw * 9 <= bh * 16 + 9)
			return;                                       // 16:9 or narrower
		const float fw = static_cast<float>(bw), fh = static_cast<float>(bh), w169 = fh * 16.0f / 9.0f;
		g_cover_up_pending = false;
		g_cover_scale = fw / w169;

		Mode m = M_CENTRE;
		SpriteGeom g;
		bool have_geom = false, bars = false;
		const TexRule *rule = nullptr;
		float tx = 0, ty = 0;
		const bool modes = g_element_modes && g_hooks_ok;
		if (modes && g_cur_kind == K_SPRITE && (have_geom = sprite_geom(g_cur_self, g)) != false)
		{
			const float edge = fw * 0.004f;
			const bool full_w = g.minx <= edge && g.maxx >= fw - edge;
			const bool full_h = g.miny <= fh * 0.01f && g.maxy >= fh * 0.99f;
			const Mode group = g_cur_has_info ? g_cur_info.group : M_CENTRE;
			rule = tex_rule(g_cur_has_info ? g_cur_info.info.tex : 0);
			if (g_cur_has_info && g_cur_info.scoped >= 0)
			{
				const ScopedRule &sr = kScoped[g_cur_info.scoped];
				const float c = 1280.0f / fw;              // screen px -> canvas units
				if (std::fabs(g.minx * c - sr.cx0) <= 4 && std::fabs(g.maxx * c - sr.cx1) <= 4)
					rule = &sr.rule;
			}
			if (group == M_BARS && g_loading_fill && rule != nullptr && rule->mode == M_COVER && ((full_w && full_h) || rule->aspect > 0))
				m = M_COVER;                         // a full-screen picture with its own cover rule wins over the bars
			else if (group == M_BARS)
				m = M_CENTRE, bars = true;
			else if (group == M_COVER)
				m = M_COVER;                         // the whole layout scales evenly (x as stretched, y by the same)
			else if (rule != nullptr && (rule->mode == M_SPAN || rule->mode == M_FILL_LEFT || rule->mode == M_FILL_RIGHT))
				m = rule->mode;
			else if (rule != nullptr && (rule->mode == M_LEFT || rule->mode == M_RIGHT || rule->mode == M_KEEP || rule->mode == M_CENTRE))
				m = rule->mode == M_KEEP ? M_CENTRE : rule->mode;
			else if (full_w)
			{
				const bool image = full_h && g.tw >= g_min_image && g.th >= g_min_image / 2;
				m = rule != nullptr ? rule->mode : image ? g_full_image : g_full_other;
				if ((m == M_COVER || m == M_SLICE || m == M_TILE) && !full_h)
					m = M_STRETCH;                       // a full-width band: those need the full screen
			}
			else
			{
				m = group;
				if (g_auto_anchor && g_cur_has_info && g.maxx - g.minx < fw * 0.8f)
				{
					const uint32_t now = g_frame.load();
					std::lock_guard<std::mutex> lock(g_game_mutex);
					if (g.minx <= edge)
						g_touch_left[g_cur_info.orig] = now;
					if (g.maxx >= fw - edge)
						g_touch_right[g_cur_info.orig] = now;
				}
			}
		}
		else if (modes && g_cur_kind == K_TEXT)
		{
			m = g_cur_has_info ? g_cur_info.group : M_CENTRE;
			if (m == M_BARS)
				m = M_CENTRE, bars = true;
			if (m == M_COVER)
				m = M_CENTRE;                            // glyphs can't be rescaled here; text stays centred
			text_pos(g_cur_self, tx, ty);
		}
		const uint32_t frame_now = g_frame.load();
		if (bars)
			g_movie_screen_frame = frame_now;
		bool movie = false;
		if (modes && g_cur_kind == K_OTHER && g_up_orig != nullptr && !g_draw_indexed && g_draw_vertices == 4 &&
			frame_now - g_movie_screen_frame <= 30 && is_movie_layout(dev))
		{
			movie = true;
			if (g_loading_fill)
			{
				m = M_STRETCH;                            // full viewport; movie_up_hook scales the height
				g_cover_up_pending = true;
				g_movie_covered_frame = frame_now;
			}
			else
				m = M_CENTRE;                             // 16:9 in the middle; the bars keep the sides black
		}
		if (m == M_KEEP)
			m = M_CENTRE;
		if (m == M_WIDE && !g_draw_up)
			m = M_CENTRE;                                 // drawn from a vertex buffer: can't move its vertices
		if (m == M_WIDE)
		{
			g_wide_pending = true;
			g_wide_ox = (fw - w169) * 0.5f;
			g_wide_k = w169 / fw;
		}

		apply_mode(dev, m, fw, w169);
		if (bars && g_movie_covered_frame != frame_now)
			clear_bars(dev, bw, bh, w169);              // no covered movie this frame: keep the sides black
		++g_mapped;
		if (g_cur_has_info && g_cur_kind != K_OTHER)
			++g_known;
		if (m != M_CENTRE || bars || movie)
			++g_special;
		dev_draw(dev, bars ? M_BARS : m, have_geom ? &g : nullptr, tx, ty);   // developer catalog / dump (UW_DEV)

		if (have_geom && m == M_COVER)
		{
			// uniform scale: full width, height grows the same around the rule's anchor (default: the middle); a rule
			// with the picture's own aspect makes the height width/aspect instead (never shorter than the screen)
			const bool own = rule != nullptr && rule->mode == M_COVER;
			float s = fw / w169;
			if (own && rule->aspect > 0)
				s = fw / rule->aspect / fh > 1.0f ? fw / rule->aspect / fh : 1.0f;
			const float cy = fh * (own ? rule->ay : 0.5f);
			for (int i = 0; i < 4; ++i)
			{
				float *y = reinterpret_cast<float *>(g.v + i * g.stride + 4);
				*y = cy + (*y - cy) * s;
			}
		}
		else if (have_geom && (m == M_SLICE || m == M_TILE || m == M_SPAN) && rule != nullptr)
			draw_banded(dev, g, m, *rule, fw, w169);
		else if (have_geom && (m == M_FILL_LEFT || m == M_FILL_RIGHT))
		{
			// fill left: from the screen's left edge to the sprite's centred right edge; fill right: from its centred
			// left edge to the screen's right edge. Height scales by the same factor around the screen's middle.
			const float k = w169 / fw, ox = (fw - w169) * 0.5f, mid = (g.minx + g.maxx) * 0.5f;
			const float x0 = m == M_FILL_LEFT ? 0 : ox + g.minx * k, x1 = m == M_FILL_LEFT ? ox + g.maxx * k : fw;
			const float sc = (x1 - x0) / ((g.maxx - g.minx) * k), cy = fh * 0.5f;
			for (int i = 0; i < 4; ++i)
			{
				float *x = reinterpret_cast<float *>(g.v + i * g.stride), *y = x + 1;
				*x = *x < mid ? x0 : x1;
				*y = cy + (*y - cy) * sc;
			}
		}

		if (!g_logged)
		{
			g_logged = true;
			char msg[200];
			sprintf_s(msg, "ghwtde_ultrawide: back buffer %ux%u, UI drawn at x %.0f, width %.0f; per-element modes: %s",
				bw, bh, (fw - w169) * 0.5f, w169, g_hook_status.c_str());
			log_msg("%s", msg);
		}
	}

	void prune(std::unordered_map<void *, uint32_t> &m, uint32_t now)
	{
		for (auto it = m.begin(); it != m.end();)
			it = now - it->second > 600 ? m.erase(it) : std::next(it);
	}

	void end_frame()
	{
		g_ui_phase = false;
		g_vp_ours = false;
		g_sc_ours = false;
		g_bars_done = false;
		g_mapped_last = g_mapped, g_known_last = g_known, g_special_last = g_special;
		g_mapped = g_known = g_special = 0;
		const uint32_t now = ++g_frame;

		dev_end_frame(now);
		if (now % 600 == 0)
		{
			std::lock_guard<std::mutex> lock(g_game_mutex);
			prune(g_touch_left, now), prune(g_touch_right, now), prune(g_group_left, now), prune(g_group_right, now);
			if (g_clone.size() > 20000)
				g_clone.clear();
		}
	}
