// Developer tools, compiled only with UW_DEV (build.bat dev); included by ghwtde_ultrawide.cpp inside its namespace.
//   - Catalog=1: every new element (id, texture, parent chain, rect) once to ghwtde_ultrawide_catalog.txt, plus one
//     frame dump per movie screen (loading, YOU ROCK). A line + flush per new element: stutters with moving text.
//   - Ctrl+Shift+U, or DumpFrames=<frame>,<frame>,...: one frame's 2D draws to ghwtde_ultrawide_dump.txt (untagged
//     draws with their vertex layout, shader hash and first constants: how the loading movie was found).

bool g_catalog_on = false;
bool g_dump_request = false, g_key_down = false;
std::unordered_set<uint32_t> g_dump_frames;   // DumpFrames: frames dumped without the key
FILE *g_dump = nullptr;
uint32_t g_dump_index = 0;
char g_dump_path[MAX_PATH] = {}, g_catalog_path[MAX_PATH] = {};
FILE *g_catalog = nullptr;
uint32_t g_auto_dumps = 0, g_last_auto_dump = 0x80000000u;
std::unordered_set<uint64_t> g_catalog_seen;
uint32_t g_catalog_lines = 0;

void write_entry(FILE *f, const char *kind, Mode m, const SpriteGeom *g, float tx, float ty)
{
	fprintf(f, "%-6s %-7s", kind, kModeNames[m]);
	if (g != nullptr)
		fprintf(f, " x %7.1f..%7.1f y %7.1f..%7.1f tex %4dx%-4d", g->minx, g->maxx, g->miny, g->maxy, g->tw, g->th);
	else if (g_cur_kind == K_TEXT)
		fprintf(f, " at %7.1f,%7.1f %30s", tx, ty, "");
	else
		fprintf(f, " %53s", "");
	if (g_cur_has_info)
		fprintf(f, " id %08x tex %08x group %-6s up %08x %08x %08x %08x", g_cur_info.info.id, g_cur_info.info.tex,
			kModeNames[g_cur_info.group], g_cur_info.chain[0], g_cur_info.chain[1], g_cur_info.chain[2], g_cur_info.chain[3]);
	fputc('\n', f);
}

// every element (id, texture, parent) once, as it first shows up
void catalog(Mode m, const SpriteGeom *g, float tx, float ty)
{
	if (!g_catalog_on || g_catalog_lines >= 20000 || g_catalog_path[0] == 0 || (!g_cur_has_info && g == nullptr))
		return;
	const uint64_t key = g_cur_has_info
		? (static_cast<uint64_t>(g_cur_info.info.id) << 32 | g_cur_info.info.tex) ^
			(static_cast<uint64_t>(g_cur_info.chain[0]) * 0x9E3779B97F4A7C15ull) ^ g_cur_kind
		: (1ull << 63) ^ (static_cast<uint64_t>(g->tw) << 48) ^ (static_cast<uint64_t>(g->th) << 32) ^
			(static_cast<uint64_t>(static_cast<int>(g->minx) & 0xffff) << 16) ^ static_cast<uint64_t>(static_cast<int>(g->miny) & 0xffff);
	if (!g_catalog_seen.insert(key).second)
		return;
	if (g_catalog == nullptr && fopen_s(&g_catalog, g_catalog_path, "a") != 0)
	{
		g_catalog = nullptr;
		g_catalog_on = false;
		return;
	}
	fprintf(g_catalog, "f%-7u ", g_frame.load());
	write_entry(g_catalog, g_cur_kind == K_SPRITE ? "sprite" : "text", m, g, tx, ty);
	fflush(g_catalog);
	++g_catalog_lines;
}

// map_ui, per mapped draw: the catalog line and, while a dump is open, the draw's entry
void dev_draw(IDirect3DDevice9 *dev, Mode m, const SpriteGeom *g, float tx, float ty)
{
	if (g_catalog_on && g_cur_has_info && g_cur_info.dump_trigger)
	{
		// one dump per movie screen (loading, YOU ROCK; up to 4 a session), to see what draws the movie
		const uint32_t now = g_frame.load();
		if (g_auto_dumps < 4 && g_dump == nullptr && now - g_last_auto_dump > 600)
			g_dump_request = true, g_last_auto_dump = now, ++g_auto_dumps;
	}
	catalog(m, g, tx, ty);
	if (g_dump != nullptr && g_cur_kind == K_OTHER)
	{
		// how an untagged draw is set up (to find a way to reposition it, e.g. the loading screen's movie)
		DWORD fvf = 0;
		dev->GetFVF(&fvf);
		IDirect3DVertexBuffer9 *vb = nullptr;
		UINT off = 0, stride = 0;
		dev->GetStreamSource(0, &vb, &off, &stride);
		char decl_txt[160] = "-";
		IDirect3DVertexDeclaration9 *decl = nullptr;
		if (SUCCEEDED(dev->GetVertexDeclaration(&decl)) && decl != nullptr)
		{
			D3DVERTEXELEMENT9 el[MAXD3DDECLLENGTH + 1];
			UINT n = 0;
			if (SUCCEEDED(decl->GetDeclaration(el, &n)))
			{
				int at = 0;
				for (UINT i = 0; i < n && el[i].Stream != 0xff && at < 150; ++i)
					at += sprintf_s(decl_txt + at, sizeof decl_txt - at, "%u:%u/t%u/u%u ", el[i].Stream, el[i].Offset, el[i].Type, el[i].Usage);
			}
			decl->Release();
		}
		uint32_t vs_hash = 0;
		IDirect3DVertexShader9 *vs = nullptr;
		if (SUCCEEDED(dev->GetVertexShader(&vs)) && vs != nullptr)
		{
			UINT size = 0;
			if (SUCCEEDED(vs->GetFunction(nullptr, &size)) && size > 0 && size < 65536)
			{
				uint8_t code[65536];
				if (SUCCEEDED(vs->GetFunction(code, &size)))
					vs_hash = fnv1a(code, size);
			}
			vs->Release();
		}
		float c[16] = {};
		dev->GetVertexShaderConstantF(0, c, 4);
		fprintf(g_dump, "     [%s%s %u] fvf %lx vb %p off %u stride %u decl %s vs %08x c0 %.4f %.4f %.4f %.4f c1 %.4f %.4f %.4f %.4f"
			" c2 %.4f %.4f %.4f %.4f c3 %.4f %.4f %.4f %.4f\n",
			g_draw_indexed ? "indexed" : "draw", g_draw_up ? " up" : "", g_draw_vertices, fvf, static_cast<void *>(vb), off, stride,
			decl_txt, vs_hash, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12], c[13], c[14], c[15]);
		if (vb != nullptr)
			vb->Release();
	}
	if (g_dump != nullptr)
	{
		fprintf(g_dump, "%4u ", g_dump_index++);
		write_entry(g_dump, g_cur_kind == K_SPRITE ? "sprite" : g_cur_kind == K_TEXT ? "text" : "other", m, g, tx, ty);
	}
}

// end_frame: close the frame's dump; open the next one on Ctrl+Shift+U, a DumpFrames frame or a movie screen
void dev_end_frame(uint32_t now)
{
	if (g_dump != nullptr)
	{
		fclose(g_dump);
		g_dump = nullptr;
		log_msg("dumped one frame's 2D draws");
	}
	const bool key = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState('U') & 0x8000);
	if (key && !g_key_down)
		g_dump_request = true;
	if (!g_dump_frames.empty() && g_dump_frames.count(now) != 0)
		g_dump_request = true;
	g_key_down = key;
	if (g_dump_request && g_dump_path[0] != 0)
	{
		g_dump_request = false;
		if (fopen_s(&g_dump, g_dump_path, "a") == 0 && g_dump != nullptr)
		{
			SYSTEMTIME st;
			GetLocalTime(&st);
			fprintf(g_dump, "\n==== frame %u, %02d:%02d:%02d, %ux%u, hooks %s ====\n", now, st.wHour, st.wMinute, st.wSecond, g_bw, g_bh,
				g_hook_status.c_str());
			g_dump_index = 0;
		}
		else
			g_dump = nullptr;
	}
}

// DllMain: the output files next to the game exe (`dir` ends with a backslash); closed at exit
void dev_paths(const char *dir)
{
	sprintf_s(g_dump_path, "%sghwtde_ultrawide_dump.txt", dir);
	sprintf_s(g_catalog_path, "%sghwtde_ultrawide_catalog.txt", dir);
}

void dev_exit()
{
	if (g_catalog != nullptr)
		fclose(g_catalog);
}
