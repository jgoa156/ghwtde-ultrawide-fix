// engine addresses, element kinds and modes, the texture / id rule tables, qbkey, settings values.
// Part of ghwtde_ultrawide.cpp (unity build): included inside its anonymous namespace, in this order; not a
// separate translation unit, so it sees everything the parts before it define.
	// ---- GHWT_Definitive.exe (image base 0x400000) ----
	constexpr uintptr_t kVtSSprite = 0xa2ecd0;       // NxXenon::sSprite vtable: dtor, clone, -, begin, draw, end
	constexpr uintptr_t kVtSText = 0xa30274;         // NxXenon::SText vtable, same layout
	constexpr uintptr_t kSSpriteFns[] = { 0x66e720, 0x66e610, 0x66e1c0 };   // expected dtor, clone, draw
	constexpr uintptr_t kSTextFns[] = { 0x6b7dd0, 0x6b7850, 0x6b6780 };
	constexpr uintptr_t kSpriteVerts = 0xef1f98;     // static vertex buffer sSprite::Draw fills (4 vertices, fan)
	constexpr size_t kSpriteFlags = 0xc;             // SDraw2D flags: bit 3 = 9-float vertices (stride 0x24, else 0x1c)
	constexpr size_t kSpriteTex = 0x30;              // sSprite: texture (u16 +0xe/+0x10 image size)
	constexpr size_t kVertU = 0x14;                  // vertex: x, y, z, w, colour, u, v
	constexpr size_t kTextPos = 0x3c;                // SText: float x, y
	constexpr uintptr_t kTransformUpdate = 0x5a05e0; // void __thiscall (element): world transform from the parent
	constexpr uint8_t kTransformPrologue[] = { 0x83, 0xEC, 0x08, 0x56, 0x8B, 0xF1 };   // sub esp,8; push esi; mov esi,ecx
	constexpr uintptr_t kVtSpriteElement = 0xa28474; // Front::CSpriteElement
	constexpr uintptr_t kVtTextElement = 0xa2bde4;   // Front::CTextElement (TextBlock lines are text elements too)
	constexpr uintptr_t kVtNxSprite = 0xa2a1a4;      // Nx::CSprite
	constexpr uintptr_t kVtXboxText = 0xa345cc;      // Nx::CXboxText
	constexpr size_t kSpriteElementNx = 0x218, kTextElementNx = 0x214, kTextElementShadow = 0x218;
	constexpr size_t kNxSpriteDraw = 0x24, kXboxTextDraw = 0x5c;
	constexpr size_t kElementId = 0x2c;              // element id checksum
	constexpr size_t kElementParent = 0x64;
	constexpr size_t kElementTexture = 0x214;        // sprite element: texture checksum
	constexpr uint32_t kHudRoot = 0x39155705;        // hud_root

	enum Kind : uint8_t { K_OTHER, K_SPRITE, K_TEXT };
	// wide (1.3): placed like centre, but drawn through the full viewport with the vertices remapped (x' = ox + x * k), so
	// whatever the element draws outside the 16:9 canvas (x < 0 or > 1280 canvas units) shows on the sides instead of
	// being cut at the 16:9 edges; its clip window (scissor) is mapped the same way. Sprites and texts drawn with
	// DrawPrimitiveUP / DrawIndexedPrimitiveUP (pre-transformed screen positions); a draw from a vertex buffer falls
	// back to centre.
	enum Mode : uint8_t { M_CENTRE, M_LEFT, M_RIGHT, M_STRETCH, M_COVER, M_SLICE, M_TILE, M_KEEP, M_BARS, M_SPAN, M_FILL_LEFT,
		M_FILL_RIGHT, M_WIDE, M_COUNT };
	const char *const kModeNames[] = { "centre", "left", "right", "stretch", "cover", "slice", "tile", "keep", "bars", "span",
		"fillleft", "fillright", "wide" };

	struct TexRule
	{
		Mode mode = M_STRETCH;
		float a = 0, b = 1;                          // slice / tile band, as fractions of the image width
		float feather = 0;                           // tile: fade-in width of the kept part's left edge (fraction)
		float ay = 0.5f;                             // cover: the screen height fraction that stays put (0.5 = centred)
		float aspect = 0;                            // cover: the picture's own width/height (0 = the 16:9 canvas); with it
		                                             // the height becomes width/aspect, and every sprite with the rule
		                                             // (not only full-screen ones) follows the same mapping
	};

	// a texture rule that only applies under one element (any ancestor) and, optionally, to sprites at one canvas x
	// range (1280-wide canvas units, +-4)
	struct ScopedRule { uint32_t under, tex; float cx0, cx1; TexRule rule; };
	const ScopedRule kScoped[] = {
		{ 0, 0, 0, 0, { M_CENTRE } },   // none built in (span example: { 0x0cbda828, 0xbd30325b, 256, 1024, { M_SPAN } })
	};

	// built-in element groups (QB checksums of the element ids; README lists them)
	struct IdRule { uint32_t id; Mode mode; };
	const IdRule kDefaultIds[] = {
		{ 0x97dc36b4, M_LEFT },   // career / quickplay "select mode" paper (ui_game_mode), with its menu
		{ 0x29aa72ea, M_LEFT },   // its header ("Career", "Quickplay")
		{ 0x98fe6fdc, M_LEFT },   // "select instrument" paper (ui_select_instrument), with its menu
		{ 0x43823aca, M_LEFT },   // intro_container: song title / artist at the start of a song
		{ 0xaed7cd2e, M_BARS },   // loading_screen_container (bars unless its movie got covered, see movie_up_hook)
		// title screen flashes (ui_boot_iis: glow 5c54178d anchored at the bottom-right / bottom-left corner, scaled
		// 0.5..1 at random): pinned to their own screen edge, so they burst from the screen's corners, not the 16:9 ones
		{ 0x3415d542, M_RIGHT },
		{ 0xce1ae821, M_LEFT },
		// YOU ROCK screens (all four YouRockTheme options are 16:9 sprite layouts): the whole layout scales evenly
		// until it fills the width (sprites; texts stay centred)
		{ 0xa39d36f7, M_COVER },  // You_Rock: Metallica (you_rock_ghm) and Van Halen (you_rock_ghvh)
		{ 0xc5fe03f7, M_COVER },  // YouRock: Smash Hits (you_rock_ghshits)
		{ 0x427ea435, M_COVER },  // HandsOfGod: World Tour (you_rock)
		{ 0x6139b417, M_COVER },  // you_rock_physics: the exploding YOU ROCK text's container (WoR theme's glow, explosion)
		{ 0x32cc87b4, M_COVER },  // exploding_particle_container: the sparks around the exploding text
		{ 0x881079ee, M_COVER },  // WoR_HUD_yourock_fx: GH5 / WoR HUD mod's WoR YOU ROCK lightning bolts
		// the vocal highways (vocals_highway_p1..p4): wide, so a HUD that runs the note strip to the screen edges on wide
		// screens (GH5 / WoR HUD mod 2.13) isn't cut at the 16:9 edges; the stock strip stays inside them as before
		{ 0xc1b5818a, M_WIDE },
		{ 0x58bcd030, M_WIDE },
		{ 0x2fbbe0a6, M_WIDE },
		{ 0xb1df7505, M_WIDE },
	};
	const std::pair<uint32_t, TexRule> kDefaultTex[] = {
		{ 0x5049d8f2, { M_TILE, 0.58f, 1.0f, 0.04f } },   // title screen wall (logo baked in on the left half)
		{ 0xf8d1f74f, { M_STRETCH } },   // its dark overlay: stretched so its dim reaches the left edge and still covers the logo
		// song list (WTDE setlist): the two character strips grow (same scale both ways) from the screen edge to where
		// the centred picture puts their inner edge, so they fill the sides; the menu itself stays as designed
		{ 0x4b93dd1e, { M_FILL_LEFT } },
		{ 0xb19ce07d, { M_FILL_RIGHT } },
		// GH5 / WoR HUD mod's Warriors of Rock loading screen: the picture (WoR_HUD_loading) covers the screen at WoR's
		// 16:9 shape even inside the loading container's bars group, anchored so its ring stays whole at the top; the
		// LOADING plate is its own sprite, anchored to sit whole at the bottom (both can't fit at that shape on 21:9);
		// the load wheel follows the picture (kNamedFrames)
		{ 0x468df16a, { M_COVER, 0, 1, 0, 0.298f, 16.0f / 9.0f } },
	};
	// textures named <prefix><n>, n = 0..count-1 (animation frames), sharing one rule
	struct NamedFrames { const char *prefix; int count; TexRule rule; };
	const NamedFrames kNamedFrames[] = {
		{ "WoR_HUD_load_wheel_", 64, { M_COVER, 0, 1, 0, 0.298f, 16.0f / 9.0f } },   // WoR loading screen: load wheel (with the picture)
		{ "WoR_HUD_load_plate_", 64, { M_COVER, 0, 1, 0, 0.650f, 16.0f / 9.0f } },   // its LOADING plate: anchored to sit whole at the bottom
	};

	// QB checksum of a name (the game's texture ids): ~CRC-32 of the lower-cased text
	uint32_t qbkey(const char *s)
	{
		uint32_t c = 0xffffffffu;
		for (; *s; ++s)
		{
			c ^= static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
			for (int k = 0; k < 8; ++k)
				c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
		}
		return c;   // ~(~crc) : the game's key is the CRC register without the final inversion
	}

	// ---- settings ----
	bool g_enabled = true;
	bool g_element_modes = true;
	bool g_loading_fill = false;                     // loading screens: false = 16:9 with black side bars, true = fill the width
	bool g_auto_anchor = false;
	bool g_anchor_in_hud = false;
	Mode g_full_image = M_COVER;                     // full-screen sprite with a large texture
	Mode g_full_other = M_STRETCH;                   // other full-width sprites (gradients, dimmers, bands)
	int g_min_image = 512;                           // texture size (both sides) that makes a full-screen sprite an image
	uint32_t g_composite_ps = 0xDE796938;
	std::unordered_map<uint32_t, TexRule> g_tex_rules;   // texture checksum -> mode
	std::unordered_map<uint32_t, Mode> g_id_modes;       // element id (self or ancestor) -> group mode
