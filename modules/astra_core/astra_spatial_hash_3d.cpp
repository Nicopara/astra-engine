#include "astra_spatial_hash_3d.h"

#include "core/object/class_db.h"

#include <cmath>

AstraSpatialHash3D::SectorPos AstraSpatialHash3D::SectorPos::from_abs(double x, double y, double z) {
	SectorPos p;
	p.sx = (int64_t)std::floor(x / SECTOR_SIZE);
	p.sy = (int64_t)std::floor(y / SECTOR_SIZE);
	p.sz = (int64_t)std::floor(z / SECTOR_SIZE);
	p.lx = x - (double)p.sx * SECTOR_SIZE;
	p.ly = y - (double)p.sy * SECTOR_SIZE;
	p.lz = z - (double)p.sz * SECTOR_SIZE;
	return p;
}

AstraSpatialHash3D::AstraSpatialHash3D() {
	_ensure_allocated();
}

void AstraSpatialHash3D::_ensure_allocated() {
	for (int s = 0; s < SCALE_COUNT; s++) {
		bucket_heads[s].resize(BUCKET_COUNT);
		for (int i = 0; i < BUCKET_COUNT; i++) {
			bucket_heads[s][i] = -1;
		}
		max_radius_by_scale[s] = 0.0f;
	}
	triggers.resize(trigger_capacity);
}

void AstraSpatialHash3D::configure(int p_entity_capacity, int p_trigger_capacity) {
	ERR_FAIL_COND(p_entity_capacity <= 0 || p_trigger_capacity <= 0);
	entity_capacity = p_entity_capacity;
	trigger_capacity = p_trigger_capacity;
	entries.clear();
	next_entry.clear();
	triggers.clear();
	_ensure_allocated();
}

void AstraSpatialHash3D::clear() {
	for (int s = 0; s < SCALE_COUNT; s++) {
		for (int i = 0; i < BUCKET_COUNT; i++) {
			bucket_heads[s][i] = -1;
		}
		max_radius_by_scale[s] = 0.0f;
	}
	entries.clear();
	next_entry.clear();
}

float AstraSpatialHash3D::_cell_size(int p_scale) {
	switch (p_scale) {
		case 0: return 4.0f;
		case 1: return 16.0f;
		default: return 64.0f;
	}
}

int AstraSpatialHash3D::_cells_per_sector(int p_scale) {
	switch (p_scale) {
		case 0: return 32;
		case 1: return 8;
		default: return 2;
	}
}

int AstraSpatialHash3D::_get_scale(float p_radius) {
	if (p_radius <= 2.0f) return 0;
	if (p_radius <= 8.0f) return 1;
	return 2;
}

int AstraSpatialHash3D::_hash_cell(int64_t sx, int64_t sy, int64_t sz, int cx, int cy, int cz) {
	uint64_t h = (uint64_t)(sx * 73856093LL) ^ (uint64_t)(sy * 19349663LL) ^ (uint64_t)(sz * 83492791LL);
	h ^= (uint64_t)(cx * 2654435761ULL) ^ (uint64_t)(cy * 2246822519ULL) ^ (uint64_t)(cz * 3266489917ULL);
	return (int)(h & (uint64_t)BUCKET_MASK);
}

double AstraSpatialHash3D::_dist_sq(const SectorPos &a, const SectorPos &b) {
	double dx = (double)(a.sx - b.sx) * SECTOR_SIZE + (a.lx - b.lx);
	double dy = (double)(a.sy - b.sy) * SECTOR_SIZE + (a.ly - b.ly);
	double dz = (double)(a.sz - b.sz) * SECTOR_SIZE + (a.lz - b.lz);
	return dx * dx + dy * dy + dz * dz;
}

bool AstraSpatialHash3D::insert(int p_entity_id, double p_abs_x, double p_abs_y, double p_abs_z, float p_radius, uint32_t p_layer_mask) {
	if ((int)entries.size() >= entity_capacity || !std::isfinite(p_abs_x) || !std::isfinite(p_abs_y) || !std::isfinite(p_abs_z) || !std::isfinite(p_radius) || p_radius < 0.0f) {
		return false;
	}
	for (uint32_t i = 0; i < entries.size(); i++) {
		if (entries[i].entity_id == p_entity_id) {
			return false;
		}
	}

	SectorPos pos = SectorPos::from_abs(p_abs_x, p_abs_y, p_abs_z);
	int scale = _get_scale(p_radius);
	int cps = _cells_per_sector(scale);
	float cs = _cell_size(scale);
	int cx = MIN(cps - 1, MAX(0, (int)std::floor(pos.lx / cs)));
	int cy = MIN(cps - 1, MAX(0, (int)std::floor(pos.ly / cs)));
	int cz = MIN(cps - 1, MAX(0, (int)std::floor(pos.lz / cs)));

	int idx = (int)entries.size();
	Entry e;
	e.entity_id = p_entity_id;
	e.pos = pos;
	e.radius = p_radius;
	e.layer_mask = p_layer_mask;
	e.scale = scale;
	e.cx = cx;
	e.cy = cy;
	e.cz = cz;
	entries.push_back(e);

	max_radius_by_scale[scale] = MAX(max_radius_by_scale[scale], p_radius);
	int bucket = _hash_cell(pos.sx, pos.sy, pos.sz, cx, cy, cz);
	next_entry.push_back(bucket_heads[scale][bucket]);
	bucket_heads[scale][bucket] = idx;
	return true;
}

int AstraSpatialHash3D::insert_batch(const PackedInt32Array &p_entity_ids, const PackedVector3Array &p_positions, const PackedFloat32Array &p_radii, const PackedInt32Array &p_layer_masks) {
	int n = MIN(p_entity_ids.size(), MIN(p_positions.size(), MIN(p_radii.size(), p_layer_masks.size())));
	int added = 0;
	for (int i = 0; i < n; i++) {
		const Vector3 &v = p_positions[i];
		if (insert(p_entity_ids[i], v.x, v.y, v.z, p_radii[i], (uint32_t)p_layer_masks[i])) {
			added++;
		}
	}
	return added;
}

PackedInt32Array AstraSpatialHash3D::query_radius(double p_cx, double p_cy, double p_cz, float p_radius, uint32_t p_layer_mask) const {
	PackedInt32Array out;
	if (!std::isfinite(p_cx) || !std::isfinite(p_cy) || !std::isfinite(p_cz) || !std::isfinite(p_radius) || p_radius < 0.0f) {
		return out;
	}

	SectorPos center = SectorPos::from_abs(p_cx, p_cy, p_cz);
	for (int s = 0; s < SCALE_COUNT; s++) {
		float max_r = p_radius + max_radius_by_scale[s];
		float cs = _cell_size(s);
		int cps = _cells_per_sector(s);

		int64_t gcx = center.sx * cps + (int64_t)std::floor(center.lx / cs);
		int64_t gcy = center.sy * cps + (int64_t)std::floor(center.ly / cs);
		int64_t gcz = center.sz * cps + (int64_t)std::floor(center.lz / cs);
		int64_t span = (int64_t)std::ceil(max_r / cs) + 1;

		for (int64_t gx = gcx - span; gx <= gcx + span; gx++) {
			int64_t sx = (gx >= 0) ? (gx / cps) : ((gx - cps + 1) / cps);
			int cx = (int)(gx - sx * cps);
			for (int64_t gy = gcy - span; gy <= gcy + span; gy++) {
				int64_t sy = (gy >= 0) ? (gy / cps) : ((gy - cps + 1) / cps);
				int cy = (int)(gy - sy * cps);
				for (int64_t gz = gcz - span; gz <= gcz + span; gz++) {
					int64_t sz = (gz >= 0) ? (gz / cps) : ((gz - cps + 1) / cps);
					int cz = (int)(gz - sz * cps);

					int bucket = _hash_cell(sx, sy, sz, cx, cy, cz);
					int idx = bucket_heads[s][bucket];
					while (idx >= 0) {
						const Entry &e = entries[idx];
						if (e.cx == cx && e.cy == cy && e.cz == cz &&
								e.pos.sx == sx && e.pos.sy == sy && e.pos.sz == sz &&
								(e.layer_mask & p_layer_mask) != 0) {
							double r_sum = (double)p_radius + (double)e.radius;
							if (_dist_sq(center, e.pos) <= r_sum * r_sum) {
								out.push_back(e.entity_id);
							}
						}
						idx = next_entry[idx];
					}
				}
			}
		}
	}
	return out;
}

PackedInt32Array AstraSpatialHash3D::query_cone(double p_ox, double p_oy, double p_oz, const Vector3 &p_direction, float p_length, float p_cos_half_angle, uint32_t p_layer_mask) const {
	PackedInt32Array out;
	if (!std::isfinite(p_ox) || !std::isfinite(p_oy) || !std::isfinite(p_oz) || p_length <= 0.0f) {
		return out;
	}
	float dir_len = p_direction.length();
	if (dir_len <= 1e-6f) {
		return out;
	}
	Vector3 dir = p_direction / dir_len;

	SectorPos origin = SectorPos::from_abs(p_ox, p_oy, p_oz);
	PackedInt32Array candidates = query_radius(p_ox, p_oy, p_oz, p_length, p_layer_mask);
	for (int i = 0; i < candidates.size(); i++) {
		int eid = candidates[i];
		for (uint32_t j = 0; j < entries.size(); j++) {
			if (entries[j].entity_id == eid) {
				const Entry &e = entries[j];
				double dx = (double)(e.pos.sx - origin.sx) * SECTOR_SIZE + (e.pos.lx - origin.lx);
				double dy = (double)(e.pos.sy - origin.sy) * SECTOR_SIZE + (e.pos.ly - origin.ly);
				double dz = (double)(e.pos.sz - origin.sz) * SECTOR_SIZE + (e.pos.lz - origin.lz);
				double d2 = dx * dx + dy * dy + dz * dz;
				if (d2 <= 1e-9) {
					out.push_back(eid);
					break;
				}
				double d = std::sqrt(d2);
				double dot = (dx * dir.x + dy * dir.y + dz * dir.z) / d;
				if (dot >= (double)p_cos_half_angle) {
					out.push_back(eid);
				}
				break;
			}
		}
	}
	return out;
}

bool AstraSpatialHash3D::register_trigger(int p_trigger_id, double p_abs_x, double p_abs_y, double p_abs_z, float p_radius, uint32_t p_layer_mask) {
	int free_slot = -1;
	for (uint32_t i = 0; i < triggers.size(); i++) {
		if (triggers[i].active && triggers[i].trigger_id == p_trigger_id) {
			triggers[i].pos = SectorPos::from_abs(p_abs_x, p_abs_y, p_abs_z);
			triggers[i].radius = MAX(0.0f, p_radius);
			triggers[i].layer_mask = p_layer_mask;
			return true;
		}
		if (!triggers[i].active && free_slot < 0) {
			free_slot = (int)i;
		}
	}
	if (free_slot < 0) {
		return false;
	}
	TriggerDef &t = triggers[free_slot];
	t.active = true;
	t.trigger_id = p_trigger_id;
	t.pos = SectorPos::from_abs(p_abs_x, p_abs_y, p_abs_z);
	t.radius = MAX(0.0f, p_radius);
	t.layer_mask = p_layer_mask;
	t.occupants.clear();
	return true;
}

bool AstraSpatialHash3D::remove_trigger(int p_trigger_id) {
	for (uint32_t i = 0; i < triggers.size(); i++) {
		if (triggers[i].active && triggers[i].trigger_id == p_trigger_id) {
			triggers[i].active = false;
			triggers[i].occupants.clear();
			return true;
		}
	}
	return false;
}

TypedArray<Dictionary> AstraSpatialHash3D::step_triggers() {
	TypedArray<Dictionary> events;
	for (uint32_t i = 0; i < triggers.size(); i++) {
		TriggerDef &t = triggers[i];
		if (!t.active) {
			continue;
		}
		double abs_x = (double)t.pos.sx * SECTOR_SIZE + t.pos.lx;
		double abs_y = (double)t.pos.sy * SECTOR_SIZE + t.pos.ly;
		double abs_z = (double)t.pos.sz * SECTOR_SIZE + t.pos.lz;
		PackedInt32Array current = query_radius(abs_x, abs_y, abs_z, t.radius, t.layer_mask);

		// Check Enter / Stay
		for (int c = 0; c < current.size(); c++) {
			int eid = current[c];
			bool was_inside = false;
			for (uint32_t o = 0; o < t.occupants.size(); o++) {
				if (t.occupants[o] == eid) {
					was_inside = true;
					break;
				}
			}
			Dictionary ev;
			ev["trigger_id"] = t.trigger_id;
			ev["entity_id"] = eid;
			ev["type"] = was_inside ? 1 : 0; // 0=Enter, 1=Stay, 2=Exit
			events.push_back(ev);
		}
		// Check Exit
		for (uint32_t o = 0; o < t.occupants.size(); o++) {
			int eid = t.occupants[o];
			bool still_inside = false;
			for (int c = 0; c < current.size(); c++) {
				if (current[c] == eid) {
					still_inside = true;
					break;
				}
			}
			if (!still_inside) {
				Dictionary ev;
				ev["trigger_id"] = t.trigger_id;
				ev["entity_id"] = eid;
				ev["type"] = 2;
				events.push_back(ev);
			}
		}

		t.occupants.clear();
		for (int c = 0; c < current.size(); c++) {
			t.occupants.push_back(current[c]);
		}
	}
	return events;
}

void AstraSpatialHash3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("configure", "entity_capacity", "trigger_capacity"), &AstraSpatialHash3D::configure, DEFVAL(4096), DEFVAL(128));
	ClassDB::bind_method(D_METHOD("clear"), &AstraSpatialHash3D::clear);
	ClassDB::bind_method(D_METHOD("get_count"), &AstraSpatialHash3D::get_count);
	ClassDB::bind_method(D_METHOD("insert", "entity_id", "abs_x", "abs_y", "abs_z", "radius", "layer_mask"), &AstraSpatialHash3D::insert);
	ClassDB::bind_method(D_METHOD("insert_batch", "entity_ids", "positions", "radii", "layer_masks"), &AstraSpatialHash3D::insert_batch);
	ClassDB::bind_method(D_METHOD("query_radius", "center_x", "center_y", "center_z", "radius", "layer_mask"), &AstraSpatialHash3D::query_radius);
	ClassDB::bind_method(D_METHOD("query_cone", "origin_x", "origin_y", "origin_z", "direction", "length", "cos_half_angle", "layer_mask"), &AstraSpatialHash3D::query_cone);
	ClassDB::bind_method(D_METHOD("register_trigger", "trigger_id", "abs_x", "abs_y", "abs_z", "radius", "layer_mask"), &AstraSpatialHash3D::register_trigger);
	ClassDB::bind_method(D_METHOD("remove_trigger", "trigger_id"), &AstraSpatialHash3D::remove_trigger);
	ClassDB::bind_method(D_METHOD("step_triggers"), &AstraSpatialHash3D::step_triggers);
}
