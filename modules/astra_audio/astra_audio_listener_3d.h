#pragma once

#include "scene/3d/node_3d.h"

class AstraAudioListener3D : public Node3D {
	GDCLASS(AstraAudioListener3D, Node3D);

private:
	bool auto_initialize_world = true;
	Vector3 world_size = Vector3(512, 256, 512);
	bool enable_hrtf = true;
	bool step_each_frame = true;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	AstraAudioListener3D();

	void set_auto_initialize_world(bool p_enabled) { auto_initialize_world = p_enabled; }
	bool is_auto_initialize_world() const { return auto_initialize_world; }

	void set_world_size(const Vector3 &p_size) { world_size = p_size; }
	Vector3 get_world_size() const { return world_size; }

	void set_enable_hrtf(bool p_enabled) { enable_hrtf = p_enabled; }
	bool is_enable_hrtf() const { return enable_hrtf; }

	void set_step_each_frame(bool p_enabled) { step_each_frame = p_enabled; }
	bool is_step_each_frame() const { return step_each_frame; }
};
