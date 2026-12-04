/**************************************************************************/
/*  editor_ps3_overlay.h                                                  */
/**************************************************************************/

#pragma once

#include "scene/gui/color_rect.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

class EditorPs3Overlay : public ColorRect {
	GDCLASS(EditorPs3Overlay, ColorRect);

	Ref<Shader> ps3_shader;
	Ref<ShaderMaterial> ps3_material;
	double sync_accum = 0.0;
	bool scan_viewports = false;

	void _sync_settings();
	void _sync_layout_and_exclusions();
	void _collect_excluded_viewports(Node *p_node, const Rect2 &p_host_rect, Array &r_rects);

protected:
	void _notification(int p_what);

public:
	static void attach_to(Control *p_host, bool p_scan_viewports);

	EditorPs3Overlay(bool p_scan_viewports = false);
};
