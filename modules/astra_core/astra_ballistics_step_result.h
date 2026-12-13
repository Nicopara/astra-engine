#pragma once

#include "core/object/ref_counted.h"
#include "core/variant/variant.h"

// Typed packed-SoA result of AstraBallisticsServer::step_with_raycasts.
// One entry per impact, in resolution order. The server fills the arrays in
// place; there is no per-impact Dictionary or object allocation.
class AstraBallisticsStepResult : public RefCounted {
	GDCLASS(AstraBallisticsStepResult, RefCounted);

private:
	PackedInt32Array projectile_indices;
	PackedVector3Array positions;
	PackedVector3Array normals;
	PackedFloat32Array impact_speeds;
	PackedInt64Array user_data;

protected:
	static void _bind_methods();

public:
	int get_impact_count() const { return (int)positions.size(); }
	PackedInt32Array get_projectile_indices() const { return projectile_indices; }
	PackedVector3Array get_positions() const { return positions; }
	PackedVector3Array get_normals() const { return normals; }
	PackedFloat32Array get_impact_speeds() const { return impact_speeds; }
	PackedInt64Array get_user_data() const { return user_data; }

	// Bulk write access for AstraBallisticsServer (same module). The trailing
	// `_buf` keeps these distinct from the same-named data members above
	// (C++ forbids a member function sharing a data member's name).
	PackedInt32Array &projectile_indices_buf() { return projectile_indices; }
	PackedVector3Array &positions_buf() { return positions; }
	PackedVector3Array &normals_buf() { return normals; }
	PackedFloat32Array &impact_speeds_buf() { return impact_speeds; }
	PackedInt64Array &user_data_buf() { return user_data; }
};
