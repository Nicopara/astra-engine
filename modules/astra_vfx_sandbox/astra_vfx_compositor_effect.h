#pragma once

#include "scene/resources/compositor.h"

class AstraVfxRdRunner;

class AstraVfxCompositorEffect : public CompositorEffect {
	GDCLASS(AstraVfxCompositorEffect, CompositorEffect);

private:
	AstraVfxRdRunner *runner = nullptr;
	static void _free_runner_ptr(uint64_t p_ptr);

	void _on_render_callback(int p_effect_callback_type, const RenderData *p_render_data);
	void _rebind_render_callback();

protected:
	static void _bind_methods();

public:
	AstraVfxCompositorEffect();
	~AstraVfxCompositorEffect() override;

	void set_vfx_callback_type(EffectCallbackType p_callback_type);
};
