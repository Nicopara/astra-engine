#pragma once

#include "astra_audio_server.h"
#include "scene/3d/node_3d.h"

#include <cstdint>

class AstraAudioGeometry3D : public Node3D {
	GDCLASS(AstraAudioGeometry3D, Node3D);

private:
	AstraAudioServer::Material material = AstraAudioServer::MATERIAL_STONE;
	bool recursive = true;
	bool auto_register = true;
	uint64_t geometry_handle = 0;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	AstraAudioGeometry3D();
	~AstraAudioGeometry3D();

	void set_material(AstraAudioServer::Material p_material) { material = p_material; }
	AstraAudioServer::Material get_material() const { return material; }

	void set_recursive(bool p_recursive) { recursive = p_recursive; }
	bool is_recursive() const { return recursive; }

	void set_auto_register(bool p_auto_register) { auto_register = p_auto_register; }
	bool is_auto_register() const { return auto_register; }

	void rebuild_geometry();
	void clear_geometry();
};
