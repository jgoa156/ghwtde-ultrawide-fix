// ghwtde_ultrawide: ASI plugin for Guitar Hero World Tour: Definitive Edition (32-bit, Direct3D 9).
//
// 1.1: works on the game's own IDirect3DDevice9 (hooked when the game creates it), whichever d3d9.dll provides it:
// Windows' Direct3D 9, ReShade's d3d9.dll or DXVK. Every hook runs on the game's render thread, in step with the
// sprite / text draw hooks below (ReShade's draw events don't under DXVK: it records Vulkan work on its own thread),
// so ReShade is no longer needed. Loaded by an ASI loader (dinput8.dll); settings in ghwtde_ultrawide.ini, log in
// ghwtde_ultrawide.log.
//
// On a screen wider than 16:9 the game stretches its whole 2D layer (HUD, menus, text) sideways. This add-on draws
// that layer as the closest 16:9 picture, centred (1920x1080 inside 2560x1080, for example), while the 3D scene
// keeps the full width.
//
// How: the game renders the scene off-screen and copies it to the back buffer with one full-screen draw (pixel
// shader hash CompositePS). Everything drawn into the back buffer after that draw is 2D UI, and the engine builds
// those vertices on the CPU in screen space, so the viewport decides where they land. Each UI draw gets its
// viewport (and scissor rectangle, which window elements clip with) mapped into the centred 16:9 area:
// x' = ox + x * k, width' = width * k, with k = (16/9 * height) / width and ox = (width - 16/9 * height) / 2.
// At 16:9 or narrower nothing changes. Frames without the composite (some loading screens) are left alone.
//
// Per-element modes (0.2): the engine draws its 2D list one object at a time (NxXenon::sSprite / SText, cloned for
// the renderer each frame), each sprite with one DrawPrimitiveUP from a static vertex buffer. The add-on wraps those
// draw methods, so every UI draw knows its sprite or text and, through the element transform update, the screen
// element that owns it (sprite element +0x218 -> Nx::CSprite +0x24; text element +0x214 / shadow +0x218 ->
// Nx::CXboxText +0x5c). Then:
//   - full-screen sprites (gradients, vignettes, dimmers) stretch to the full width; full-screen images (large
//     textures) cover the screen; per texture, an image can instead be sliced (one band of it absorbs the extra
//     width, the rest keeps its proportions) or tiled (a band repeats across, the rest stays centred);
//   - element groups listed by id (self + descendants) pin to the left / right screen edge (the select-mode and
//     instrument papers, the song intro), or get black side bars (the loading screen);
//   - the gameplay HUD (hud_root) is never re-anchored.
// Developer builds (build.bat dev, UW_DEV) add an element catalog and frame dumps for writing rules: src/dev_dump.inl.
//
// Settings (ghwtde_ultrawide.ini next to the game, section [GHWTDE_ULTRAWIDE]; ReShade.ini's section is read as a
// fallback, as in 1.0): see README.txt.

#include <windows.h>
#include <d3d9.h>

#include "version.h"

#include <atomic>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
#include "parts/01_log.inl"
#include "parts/02_rules.inl"
#include "parts/03_links.inl"
#include "parts/04_game_hooks.inl"
#include "parts/05_fov.inl"
#include "parts/06_ui_map.inl"
#include "parts/07_settings.inl"
#include "parts/08_d3d9.inl"
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH)
	{
		DisableThreadLibraryCalls(module);
		char exe[MAX_PATH] = {};
		GetModuleFileNameA(nullptr, exe, MAX_PATH);
		char *slash = strrchr(exe, '\\');
		if (slash != nullptr)
		{
			slash[1] = 0;
			dev_paths(exe);
			sprintf_s(g_log_path, "%sghwtde_ultrawide.log", exe);
			sprintf_s(g_ini, "%sghwtde_ultrawide.ini", exe);
			sprintf_s(g_ini_reshade, "%sReShade.ini", exe);
			FILE *f = nullptr;
			if (fopen_s(&f, g_log_path, "w") == 0 && f != nullptr)
				fclose(f);                    // a fresh log every start
		}
		load_settings();
		install_fov_hooks();
		// 1.0 was a ReShade add-on: with it still in the folder both would map the 2D layer (and hook the same draw
		// methods), so the 2D part stays off until it is deleted; the 3D field of view is ours alone either way
		char old_addon[MAX_PATH] = {};
		if (slash != nullptr)
			sprintf_s(old_addon, "%sghwtde_ultrawide.addon32", exe);
		if (old_addon[0] != 0 && GetFileAttributesA(old_addon) != INVALID_FILE_ATTRIBUTES)
		{
			log_msg("GHWT:DE Ultrawide Fix " UW_VERSION ": 3D FOV %s; 2D layer OFF: delete the old ghwtde_ultrawide.addon32 (1.0) from the game folder",
				g_fov_status.c_str());
			return TRUE;
		}
		const bool ok = hook_import();
		log_msg("GHWT:DE Ultrawide Fix " UW_VERSION ": %s (d3d9: %s); 3D FOV: %s", ok ? "Direct3DCreate9 hooked" : "Direct3DCreate9 import NOT found",
			d3d9_provider(), g_fov_status.c_str());
	}
	else if (reason == DLL_PROCESS_DETACH)
		dev_exit();
	return TRUE;
}
