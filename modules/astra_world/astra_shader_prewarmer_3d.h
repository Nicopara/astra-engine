#pragma once

#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"

class AstraShaderPrewarmer3D : public Node3D {
	GDCLASS(AstraShaderPrewarmer3D, Node3D);

private:
	Camera3D *target_camera = nullptr;
	TypedArray<Material> materials_to_prewarm;
	int warmup_frames = 2;
	int frames_remaining = 0;
	Node3D *holder = nullptr;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	AstraShaderPrewarmer3D();

	void set_target_camera(Camera3D *p_cam) { target_camera = p_cam; }
	Camera3D *get_target_camera() const { return target_camera; }

	void set_materials_to_prewarm(const TypedArray<Material> &p_mats) { materials_to_prewarm = p_mats; }
	TypedArray<Material> get_materials_to_prewarm() const { return materials_to_prewarm; }

	void set_warmup_frames(int p_frames) { warmup_frames = MAX(1, p_frames); }
	int get_warmup_frames() const { return warmup_frames; }
};
