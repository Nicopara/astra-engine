#include "astra_gravity_server.h"

#include "core/object/class_db.h"

#include <climits>

AstraGravityServer *AstraGravityServer::singleton = nullptr;

AstraGravityServer::AstraGravityServer() {
	singleton = this;
}

AstraGravityServer::~AstraGravityServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

uint64_t AstraGravityServer::register_planet(
		const Vector3 &p_center,
		float p_surface_radius,
		float p_surface_gravity,
		float p_soi_radius,
		int p_priority,
		int p_falloff_mode) {
	PlanetSource ps;
	ps.id = next_handle++;
	ps.center = p_center;
	ps.surface_radius = MAX(0.1f, p_surface_radius);
	ps.surface_gravity = p_surface_gravity;
	ps.soi_radius = p_soi_radius > 0.0f ? p_soi_radius : (ps.surface_radius * 2.5f);
	ps.priority = p_priority;
	ps.falloff_mode = CLAMP(p_falloff_mode, (int)FALLOFF_INVERSE_SQUARE, (int)FALLOFF_LINEAR);
	planets.push_back(ps);
	return ps.id;
}

void AstraGravityServer::set_planet_falloff_mode(uint64_t p_handle, int p_falloff_mode) {
	int clamped = CLAMP(p_falloff_mode, (int)FALLOFF_INVERSE_SQUARE, (int)FALLOFF_LINEAR);
	for (uint32_t i = 0; i < planets.size(); i++) {
		if (planets[i].id == p_handle) {
			planets[i].falloff_mode = clamped;
			return;
		}
	}
}

int AstraGravityServer::get_planet_falloff_mode(uint64_t p_handle) const {
	for (uint32_t i = 0; i < planets.size(); i++) {
		if (planets[i].id == p_handle) {
			return planets[i].falloff_mode;
		}
	}
	return FALLOFF_INVERSE_SQUARE;
}

void AstraGravityServer::update_planet_center(uint64_t p_handle, const Vector3 &p_center) {
	for (uint32_t i = 0; i < planets.size(); i++) {
		if (planets[i].id == p_handle) {
			planets[i].center = p_center;
			return;
		}
	}
}

uint64_t AstraGravityServer::register_gravity_box(
		const Transform3D &p_transform,
		const Vector3 &p_half_extents,
		const Vector3 &p_local_gravity,
		int p_priority) {
	BoxSource bs;
	bs.id = next_handle++;
	bs.inv_transform = p_transform.affine_inverse();
	bs.world_basis = p_transform.basis.orthonormalized();
	bs.half_extents = Vector3(MAX(0.01f, p_half_extents.x), MAX(0.01f, p_half_extents.y), MAX(0.01f, p_half_extents.z));
	bs.local_gravity = p_local_gravity;
	bs.priority = p_priority;
	boxes.push_back(bs);
	return bs.id;
}

void AstraGravityServer::update_gravity_box_transform(uint64_t p_handle, const Transform3D &p_transform) {
	for (uint32_t i = 0; i < boxes.size(); i++) {
		if (boxes[i].id == p_handle) {
			boxes[i].inv_transform = p_transform.affine_inverse();
			boxes[i].world_basis = p_transform.basis.orthonormalized();
			return;
		}
	}
}

float AstraGravityServer::compute_falloff(float p_dist, float p_surface_r, float p_soi_r, float p_surface_g, int p_falloff_mode) {
	if (p_dist >= p_soi_r) {
		return 0.0f;
	}
	float g_mag = p_surface_g;
	if (p_falloff_mode == FALLOFF_INVERSE_SQUARE) {
		if (p_dist > p_surface_r) {
			float ratio = p_surface_r / p_dist;
			g_mag *= ratio * ratio;
		}
	} else if (p_falloff_mode == FALLOFF_LINEAR) {
		if (p_dist > p_surface_r && p_soi_r > p_surface_r) {
			float t = CLAMP((p_dist - p_surface_r) / (p_soi_r - p_surface_r), 0.0f, 1.0f);
			g_mag *= (1.0f - t);
		}
	}
	// FALLOFF_CONSTANT_INSIDE_SOI keeps full surface_gravity across the well,
	// then fades smoothly over the outer 20% of SOI below.
	float fade = 1.0f;
	float fade_start = p_soi_r * 0.8f;
	if (p_dist > fade_start && p_soi_r > fade_start) {
		float t = (p_soi_r - p_dist) / (p_soi_r - fade_start);
		fade = t * t * (3.0f - 2.0f * t);
	}
	return g_mag * fade;
}

uint64_t AstraGravityServer::register_gravity_capsule(
		const Transform3D &p_transform,
		float p_half_length,
		float p_radius,
		float p_surface_gravity,
		float p_soi_radius,
		int p_priority,
		int p_falloff_mode) {
	CapsuleSource cs;
	cs.id = next_handle++;
	cs.center = p_transform.origin;
	Vector3 y_col = p_transform.basis.get_column(1);
	cs.axis_y = y_col.length_squared() > 1e-6f ? y_col.normalized() : Vector3(0.0f, 1.0f, 0.0f);
	cs.half_length = MAX(0.0f, p_half_length);
	cs.radius = MAX(0.1f, p_radius);
	cs.surface_gravity = p_surface_gravity;
	cs.soi_radius = p_soi_radius > 0.0f ? p_soi_radius : (cs.radius * 2.5f);
	cs.priority = p_priority;
	cs.falloff_mode = CLAMP(p_falloff_mode, (int)FALLOFF_INVERSE_SQUARE, (int)FALLOFF_LINEAR);
	capsules.push_back(cs);
	return cs.id;
}

uint64_t AstraGravityServer::register_gravity_disk(
		const Transform3D &p_transform,
		float p_disk_radius,
		float p_half_thickness,
		float p_surface_gravity,
		float p_soi_radius,
		int p_priority,
		int p_falloff_mode) {
	DiskSource ds;
	ds.id = next_handle++;
	ds.center = p_transform.origin;
	ds.world_basis = p_transform.basis.orthonormalized();
	ds.disk_radius = MAX(0.1f, p_disk_radius);
	ds.half_thickness = MAX(0.1f, p_half_thickness);
	ds.surface_gravity = p_surface_gravity;
	ds.soi_radius = p_soi_radius > 0.0f ? p_soi_radius : (ds.half_thickness * 2.5f);
	ds.priority = p_priority;
	ds.falloff_mode = CLAMP(p_falloff_mode, (int)FALLOFF_INVERSE_SQUARE, (int)FALLOFF_LINEAR);
	disks.push_back(ds);
	return ds.id;
}

uint64_t AstraGravityServer::register_gravity_torus(
		const Transform3D &p_transform,
		float p_major_radius,
		float p_minor_radius,
		float p_surface_gravity,
		float p_soi_radius,
		int p_priority,
		int p_falloff_mode) {
	TorusSource ts;
	ts.id = next_handle++;
	ts.center = p_transform.origin;
	ts.world_basis = p_transform.basis.orthonormalized();
	ts.major_radius = MAX(0.1f, p_major_radius);
	ts.minor_radius = MAX(0.1f, p_minor_radius);
	ts.surface_gravity = p_surface_gravity;
	ts.soi_radius = p_soi_radius > 0.0f ? p_soi_radius : (ts.minor_radius * 2.5f);
	ts.priority = p_priority;
	ts.falloff_mode = CLAMP(p_falloff_mode, (int)FALLOFF_INVERSE_SQUARE, (int)FALLOFF_LINEAR);
	tori.push_back(ts);
	return ts.id;
}

uint64_t AstraGravityServer::register_gravity_hollow_shell(
		const Vector3 &p_center,
		float p_inner_radius,
		float p_surface_gravity,
		int p_priority,
		int p_falloff_mode) {
	HollowShellSource hs;
	hs.id = next_handle++;
	hs.center = p_center;
	hs.inner_radius = MAX(0.5f, p_inner_radius);
	hs.surface_gravity = p_surface_gravity;
	hs.priority = p_priority;
	hs.falloff_mode = CLAMP(p_falloff_mode, (int)FALLOFF_INVERSE_SQUARE, (int)FALLOFF_LINEAR);
	hollow_shells.push_back(hs);
	return hs.id;
}

void AstraGravityServer::update_gravity_source_transform(uint64_t p_handle, const Transform3D &p_transform) {
	for (uint32_t i = 0; i < boxes.size(); i++) {
		if (boxes[i].id == p_handle) {
			boxes[i].inv_transform = p_transform.affine_inverse();
			boxes[i].world_basis = p_transform.basis.orthonormalized();
			return;
		}
	}
	for (uint32_t i = 0; i < capsules.size(); i++) {
		if (capsules[i].id == p_handle) {
			capsules[i].center = p_transform.origin;
			Vector3 y_col = p_transform.basis.get_column(1);
			capsules[i].axis_y = y_col.length_squared() > 1e-6f ? y_col.normalized() : Vector3(0.0f, 1.0f, 0.0f);
			return;
		}
	}
	for (uint32_t i = 0; i < disks.size(); i++) {
		if (disks[i].id == p_handle) {
			disks[i].center = p_transform.origin;
			disks[i].world_basis = p_transform.basis.orthonormalized();
			return;
		}
	}
	for (uint32_t i = 0; i < tori.size(); i++) {
		if (tori[i].id == p_handle) {
			tori[i].center = p_transform.origin;
			tori[i].world_basis = p_transform.basis.orthonormalized();
			return;
		}
	}
}

void AstraGravityServer::update_gravity_source_center(uint64_t p_handle, const Vector3 &p_center) {
	for (uint32_t i = 0; i < planets.size(); i++) {
		if (planets[i].id == p_handle) {
			planets[i].center = p_center;
			return;
		}
	}
	for (uint32_t i = 0; i < hollow_shells.size(); i++) {
		if (hollow_shells[i].id == p_handle) {
			hollow_shells[i].center = p_center;
			return;
		}
	}
}

bool AstraGravityServer::unregister_gravity_source(uint64_t p_handle) {
	for (uint32_t i = 0; i < planets.size(); i++) {
		if (planets[i].id == p_handle) {
			planets.remove_at_unordered(i);
			return true;
		}
	}
	for (uint32_t i = 0; i < boxes.size(); i++) {
		if (boxes[i].id == p_handle) {
			boxes.remove_at_unordered(i);
			return true;
		}
	}
	for (uint32_t i = 0; i < capsules.size(); i++) {
		if (capsules[i].id == p_handle) {
			capsules.remove_at_unordered(i);
			return true;
		}
	}
	for (uint32_t i = 0; i < disks.size(); i++) {
		if (disks[i].id == p_handle) {
			disks.remove_at_unordered(i);
			return true;
		}
	}
	for (uint32_t i = 0; i < tori.size(); i++) {
		if (tori[i].id == p_handle) {
			tori.remove_at_unordered(i);
			return true;
		}
	}
	for (uint32_t i = 0; i < hollow_shells.size(); i++) {
		if (hollow_shells[i].id == p_handle) {
			hollow_shells.remove_at_unordered(i);
			return true;
		}
	}
	return false;
}

void AstraGravityServer::clear_all() {
	planets.clear();
	boxes.clear();
	capsules.clear();
	disks.clear();
	tori.clear();
	hollow_shells.clear();
}

Vector3 AstraGravityServer::get_gravity(const Vector3 &p_position) const {
	if (planets.is_empty() && boxes.is_empty() && capsules.is_empty() &&
			disks.is_empty() && tori.is_empty() && hollow_shells.is_empty()) {
		return default_gravity;
	}

	bool found = false;
	int best_prio = INT_MIN;
	float best_mag_sq = -1.0f;
	Vector3 best_g = default_gravity;

	for (uint32_t i = 0; i < boxes.size(); i++) {
		const BoxSource &b = boxes[i];
		Vector3 local = b.inv_transform.xform(p_position);
		if (Math::abs(local.x) <= b.half_extents.x &&
				Math::abs(local.y) <= b.half_extents.y &&
				Math::abs(local.z) <= b.half_extents.z) {
			Vector3 world_g = b.world_basis.xform(b.local_gravity);
			float m2 = world_g.length_squared();
			if (!found || b.priority > best_prio || (b.priority == best_prio && m2 > best_mag_sq)) {
				found = true;
				best_prio = b.priority;
				best_mag_sq = m2;
				best_g = world_g;
			}
		}
	}

	if (found) {
		// A ship or station box that contains the point overrides every planet.
		return best_g;
	}

	// Planets and exotic radial satellites: every source that reaches the point adds its pull.
	// Each pull fades to zero across the outer 20% of its sphere of influence, so the sum hands
	// over smoothly as the player moves between satellites.
	Vector3 total;
	bool any_source = false;
	for (uint32_t i = 0; i < planets.size(); i++) {
		const PlanetSource &p = planets[i];
		Vector3 to_pos = p_position - p.center;
		float dist_sq = to_pos.length_squared();
		if (dist_sq >= p.soi_radius * p.soi_radius || dist_sq < 1e-6f) {
			continue;
		}
		float dist = Math::sqrt(dist_sq);
		Vector3 radial_dir = to_pos / dist;
		float g = compute_falloff(dist, p.surface_radius, p.soi_radius, p.surface_gravity, p.falloff_mode);
		total += -radial_dir * g;
		any_source = true;
	}

	for (uint32_t i = 0; i < capsules.size(); i++) {
		const CapsuleSource &c = capsules[i];
		Vector3 to_pos = p_position - c.center;
		float proj = CLAMP(to_pos.dot(c.axis_y), -c.half_length, c.half_length);
		Vector3 nearest = c.center + c.axis_y * proj;
		Vector3 diff = p_position - nearest;
		float dist_sq = diff.length_squared();
		if (dist_sq >= c.soi_radius * c.soi_radius || dist_sq < 1e-6f) {
			continue;
		}
		float dist = Math::sqrt(dist_sq);
		float g = compute_falloff(dist, c.radius, c.soi_radius, c.surface_gravity, c.falloff_mode);
		total += -(diff / dist) * g;
		any_source = true;
	}

	for (uint32_t i = 0; i < disks.size(); i++) {
		const DiskSource &d = disks[i];
		Vector3 local = d.world_basis.xform_inv(p_position - d.center);
		float r_xz = Math::sqrt(local.x * local.x + local.z * local.z);
		Vector3 diff_local;
		if (r_xz <= d.disk_radius) {
			diff_local = Vector3(0.0f, local.y, 0.0f);
		} else {
			float s = d.disk_radius / r_xz;
			diff_local = local - Vector3(local.x * s, 0.0f, local.z * s);
		}
		float dist_sq = diff_local.length_squared();
		if (dist_sq >= d.soi_radius * d.soi_radius || dist_sq < 1e-6f) {
			continue;
		}
		float dist = Math::sqrt(dist_sq);
		float g = compute_falloff(dist, d.half_thickness, d.soi_radius, d.surface_gravity, d.falloff_mode);
		Vector3 world_dir = d.world_basis.xform(diff_local / dist);
		total += -world_dir * g;
		any_source = true;
	}

	for (uint32_t i = 0; i < tori.size(); i++) {
		const TorusSource &t = tori[i];
		Vector3 local = t.world_basis.xform_inv(p_position - t.center);
		float r_xz = Math::sqrt(local.x * local.x + local.z * local.z);
		Vector3 diff_local;
		if (r_xz < 1e-6f) {
			if (Math::abs(local.y) < 1e-6f) {
				continue;
			}
			diff_local = Vector3(0.0f, local.y, 0.0f);
		} else {
			float s = t.major_radius / r_xz;
			diff_local = local - Vector3(local.x * s, 0.0f, local.z * s);
		}
		float dist_sq = diff_local.length_squared();
		if (dist_sq >= t.soi_radius * t.soi_radius || dist_sq < 1e-6f) {
			continue;
		}
		float dist = Math::sqrt(dist_sq);
		float g = compute_falloff(dist, t.minor_radius, t.soi_radius, t.surface_gravity, t.falloff_mode);
		Vector3 world_dir = t.world_basis.xform(diff_local / dist);
		total += -world_dir * g;
		any_source = true;
	}

	for (uint32_t i = 0; i < hollow_shells.size(); i++) {
		const HollowShellSource &h = hollow_shells[i];
		Vector3 to_pos = p_position - h.center;
		float dist_sq = to_pos.length_squared();
		if (dist_sq >= h.inner_radius * h.inner_radius || dist_sq < 1e-6f) {
			continue;
		}
		float dist = Math::sqrt(dist_sq);
		Vector3 radial_dir = to_pos / dist;
		float center_fade = 1.0f;
		float fade_end = h.inner_radius * 0.15f;
		if (dist < fade_end && fade_end > 1e-6f) {
			float t = dist / fade_end;
			center_fade = t * t * (3.0f - 2.0f * t);
		}
		total += radial_dir * (h.surface_gravity * center_fade);
		any_source = true;
	}

	return any_source ? total : default_gravity;
}

Vector3 AstraGravityServer::get_up(const Vector3 &p_position) const {
	Vector3 g = get_gravity(p_position);
	float len_sq = g.length_squared();
	if (len_sq > 1e-6f) {
		return -g / Math::sqrt(len_sq);
	}
	return Vector3(0.0f, 1.0f, 0.0f);
}

Basis AstraGravityServer::get_surface_basis(const Vector3 &p_position, const Vector3 &p_forward_hint) const {
	Vector3 up = get_up(p_position);
	Vector3 fwd = p_forward_hint - up * p_forward_hint.dot(up);
	if (fwd.length_squared() < 1e-6f) {
		Vector3 alt = Math::abs(up.dot(Vector3(0.0f, 0.0f, -1.0f))) > 0.95f ? Vector3(1.0f, 0.0f, 0.0f) : Vector3(0.0f, 0.0f, -1.0f);
		fwd = alt - up * alt.dot(up);
	}
	fwd.normalize();
	Vector3 right = fwd.cross(up).normalized();
	fwd = up.cross(right).normalized();
	return Basis(right, up, -fwd);
}

PackedVector3Array AstraGravityServer::get_gravity_batch(const PackedVector3Array &p_positions) const {
	PackedVector3Array out;
	int n = p_positions.size();
	out.resize(n);
	const Vector3 *src = p_positions.ptr();
	Vector3 *dst = out.ptrw();
	for (int i = 0; i < n; i++) {
		dst[i] = get_gravity(src[i]);
	}
	return out;
}

void AstraGravityServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_default_gravity", "gravity"), &AstraGravityServer::set_default_gravity);
	ClassDB::bind_method(D_METHOD("get_default_gravity"), &AstraGravityServer::get_default_gravity);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "default_gravity"), "set_default_gravity", "get_default_gravity");

	ClassDB::bind_method(D_METHOD("register_planet", "center", "surface_radius", "surface_gravity", "soi_radius", "priority", "falloff_mode"),
			&AstraGravityServer::register_planet, DEFVAL(9.81f), DEFVAL(0.0f), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("update_planet_center", "handle", "center"), &AstraGravityServer::update_planet_center);
	ClassDB::bind_method(D_METHOD("set_planet_falloff_mode", "handle", "falloff_mode"), &AstraGravityServer::set_planet_falloff_mode);
	ClassDB::bind_method(D_METHOD("get_planet_falloff_mode", "handle"), &AstraGravityServer::get_planet_falloff_mode);

	BIND_ENUM_CONSTANT(FALLOFF_INVERSE_SQUARE);
	BIND_ENUM_CONSTANT(FALLOFF_CONSTANT_INSIDE_SOI);
	BIND_ENUM_CONSTANT(FALLOFF_LINEAR);

	ClassDB::bind_method(D_METHOD("register_gravity_box", "transform", "half_extents", "local_gravity", "priority"),
			&AstraGravityServer::register_gravity_box, DEFVAL(Vector3(0.0f, -9.81f, 0.0f)), DEFVAL(10));
	ClassDB::bind_method(D_METHOD("update_gravity_box_transform", "handle", "transform"), &AstraGravityServer::update_gravity_box_transform);

	ClassDB::bind_method(D_METHOD("register_gravity_capsule", "transform", "half_length", "radius", "surface_gravity", "soi_radius", "priority", "falloff_mode"),
			&AstraGravityServer::register_gravity_capsule, DEFVAL(9.81f), DEFVAL(0.0f), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("register_gravity_disk", "transform", "disk_radius", "half_thickness", "surface_gravity", "soi_radius", "priority", "falloff_mode"),
			&AstraGravityServer::register_gravity_disk, DEFVAL(9.81f), DEFVAL(0.0f), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("register_gravity_torus", "transform", "major_radius", "minor_radius", "surface_gravity", "soi_radius", "priority", "falloff_mode"),
			&AstraGravityServer::register_gravity_torus, DEFVAL(9.81f), DEFVAL(0.0f), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("register_gravity_hollow_shell", "center", "inner_radius", "surface_gravity", "priority", "falloff_mode"),
			&AstraGravityServer::register_gravity_hollow_shell, DEFVAL(9.81f), DEFVAL(0), DEFVAL(0));

	ClassDB::bind_method(D_METHOD("update_gravity_source_transform", "handle", "transform"), &AstraGravityServer::update_gravity_source_transform);
	ClassDB::bind_method(D_METHOD("update_gravity_source_center", "handle", "center"), &AstraGravityServer::update_gravity_source_center);

	ClassDB::bind_method(D_METHOD("unregister_gravity_source", "handle"), &AstraGravityServer::unregister_gravity_source);
	ClassDB::bind_method(D_METHOD("clear_all"), &AstraGravityServer::clear_all);
	ClassDB::bind_method(D_METHOD("get_source_count"), &AstraGravityServer::get_source_count);

	ClassDB::bind_method(D_METHOD("get_gravity", "position"), &AstraGravityServer::get_gravity);
	ClassDB::bind_method(D_METHOD("get_up", "position"), &AstraGravityServer::get_up);
	ClassDB::bind_method(D_METHOD("get_surface_basis", "position", "forward_hint"),
			&AstraGravityServer::get_surface_basis, DEFVAL(Vector3(0.0f, 0.0f, -1.0f)));
	ClassDB::bind_method(D_METHOD("get_gravity_batch", "positions"), &AstraGravityServer::get_gravity_batch);
}
