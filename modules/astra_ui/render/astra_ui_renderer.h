#pragma once

#include "../core/astra_ui_panel.h"

class AstraUIRenderer {
public:
	static void render(AstraUIRootState *p_root);
	static void render_cursor(AstraUIRootState *p_root);
};
