#pragma once

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

#include <cstdint>

class AstraSpatialHash3D : public RefCounted {
	GDCLASS(AstraSpatialHash3D, RefCounted);

public:
	static constexpr double SECTOR_SIZE = 128.0;
	static constexpr int SCALE_COUNT = 3;
	static constexpr int BUCKET_COUNT = 16384;
	static constexpr int BUCKET_MASK = BUCKET_COUNT - 1;

private:
	struct SectorPos {
		int64_t sx = 0;
		int64_t sy = 0;
		int64_t sz = 0;
		double lx = 0.0;
		double ly = 0.0;
		double lz = 0.0;

		static SectorPos from_abs(double x, double y, double z);
	};

	struct Entry {
		int entity_id = 0;
		SectorPos pos;
		float radius = 0.0f;
		uint32_t layer_mask = 0;
		int scale = 0;
		int cx = 0;
		int cy = 0;
		int cz = 0;
	};

	struct TriggerDef {
		bool active = false;
		int trigger_id = 0;
		SectorPos pos;
		float radius = 0.0f;
		uint32_t layer_mask = 0;
		LocalVector<int> occupants;
	};

	int entity_capacity = 4096;
	int trigger_capacity = 128;

	LocalVector<Entry> entries;
	LocalVector<int> next_entry;
	LocalVector<int> bucket_heads[SCALE_COUNT];
	float max_radius_by_scale[SCALE_COUNT] = {};
	LocalVector<TriggerDef> triggers;

	static float _cell_size(int p_scale);
	static int _cells_per_sector(int p_scale);
	static int _get_scale(float p_radius);
	static int _hash_cell(int64_t sx, int64_t sy, int64_t sz, int cx, int cy, int cz);
	static double _dist_sq(const SectorPos &a, const SectorPos &b);

	void _ensure_allocated();

protected:
	static void _bind_methods();

public:
	AstraSpatialHash3D();

	void configure(int p_entity_capacity = 4096, int p_trigger_capacity = 128);
	void clear();
	int get_count() const { return (int)entries.size(); }

	bool insert(int p_entity_id, double p_abs_x, double p_abs_y, double p_abs_z, float p_radius, uint32_t p_layer_mask);
	int insert_batch(const PackedInt32Array &p_entity_ids, const PackedVector3Array &p_positions, const PackedFloat32Array &p_radii, const PackedInt32Array &p_layer_masks);

	PackedInt32Array query_radius(double p_cx, double p_cy, double p_cz, float p_radius, uint32_t p_layer_mask) const;
	PackedInt32Array query_cone(double p_ox, double p_oy, double p_oz, const Vector3 &p_direction, float p_length, float p_cos_half_angle, uint32_t p_layer_mask) const;

	bool register_trigger(int p_trigger_id, double p_abs_x, double p_abs_y, double p_abs_z, float p_radius, uint32_t p_layer_mask);
	bool remove_trigger(int p_trigger_id);
	TypedArray<Dictionary> step_triggers();
};
