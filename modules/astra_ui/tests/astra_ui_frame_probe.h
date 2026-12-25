#pragma once

#include <cstdint>

// What advancing the styles by one frame would redraw. Only in builds with tests=yes, and not exported.
struct AstraUIFrameProbe {
	bool layout_dirty = false;
	bool paint_dirty = false;
	bool panel_dirty = false;
	bool panel_animates = false;
	bool copies_screen = false; // For its glass, because of a text group drawn before it.
	bool cursor_copies_screen = false;
	uint64_t texture = 0; // The texture it draws, 0 for none.
	float painted_width = 0.0f; // 0 if the panel is not drawn.
	float painted_opacity = 0.0f; // With the opacity of its parents, as last painted.
};

AstraUIFrameProbe astra_ui_test_step(int64_t p_root_id, int64_t p_panel_id, float p_dt);
