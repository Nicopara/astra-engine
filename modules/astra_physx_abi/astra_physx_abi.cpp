#include "astra_physx_abi.h"

#include "godot_physx_conversions.h"
#include "godot_physx_server_3d.h"
#include "joints/godot_physx_joint_3d.h"
#include "objects/godot_physx_area_3d.h"
#include "objects/godot_physx_body_3d.h"
#include "shapes/godot_physx_shape_3d.h"
#include "spaces/godot_physx_space_3d.h"

#include "core/config/engine.h"
#include "core/os/mutex.h"

#include <PxPhysicsAPI.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

using namespace physx;

namespace {

constexpr uint32_t ARCH_RAY_INCLUDE_HEIGHTFIELDS = ASTRA_RAY_INCLUDE_HEIGHTFIELDS;
constexpr uint32_t ARCH_RAY_INCLUDE_SDF_VOLUMES = ASTRA_RAY_INCLUDE_SDF_VOLUMES;
constexpr uint32_t ARCH_RAY_INCLUDE_DYNAMIC_BODIES = ASTRA_RAY_INCLUDE_DYNAMIC_BODIES;
constexpr uint32_t ARCH_RAY_COLLIDE_WITH_AREAS = ASTRA_RAY_COLLIDE_WITH_AREAS;
constexpr uint32_t ARCH_RAY_HIT_FROM_INSIDE = ASTRA_RAY_HIT_FROM_INSIDE;
constexpr uint32_t ARCH_RAY_HIT_BACK_FACES = ASTRA_RAY_HIT_BACK_FACES;

constexpr uint32_t ARCH_HIT_FLAG_HIT = 1u << 0;
constexpr uint32_t ARCH_HIT_FLAG_STATIC_FIELD = 1u << 1;
constexpr uint32_t ARCH_HIT_FLAG_DYNAMIC_BODY = 1u << 2;
constexpr uint32_t ARCH_HIT_FLAG_AREA = 1u << 3;

constexpr uint32_t ARCH_JOINT_FLAG_ENABLE_ANGULAR_LIMITS = 1u << 1;
constexpr uint32_t ARCH_ARTICULATION_MARKER = 0x41524348u; // "ARCH"

constexpr uint32_t ARCH_ABI_MAGIC_VERSION = 2u;

struct ArchArticulationRecord {
	int32_t id = 0;
	PxArticulationReducedCoordinate *articulation = nullptr;
	PxScene *scene = nullptr;
	std::vector<int32_t> link_ids;
	std::vector<PxMaterial *> materials;
	bool in_scene = false;
};

struct ArchLinkRecord {
	int32_t id = 0;
	int32_t articulation_id = 0;
	PxArticulationLink *link = nullptr;
	PxArticulationJointReducedCoordinate *inbound_joint = nullptr;
	uint32_t collision_layer = 1;
	float capsule_radius = 0.05f;
	bool severed = false;
	// The Godot body that adopted this link as its actor (0 when none).
	uint64_t body_rid = 0;
};

Mutex g_arch_abi_mutex;
int32_t g_next_art_id = 1;
int32_t g_next_link_id = 1;
std::unordered_map<int32_t, ArchArticulationRecord> g_articulations;
std::unordered_map<int32_t, ArchLinkRecord> g_links;

_FORCE_INLINE_ PxTransform to_px_tr(const ArchVec3 &p, const ArchQuat &q) {
	PxQuat pq(q.x, q.y, q.z, q.w);
	if (!pq.isFinite() || pq.magnitudeSquared() < 1e-12f) {
		pq = PxQuat(PxIdentity);
	} else {
		pq.normalize();
	}
	PxVec3 pv(std::isfinite(p.x) ? p.x : 0.0f, std::isfinite(p.y) ? p.y : 0.0f, std::isfinite(p.z) ? p.z : 0.0f);
	return PxTransform(pv, pq);
}

_FORCE_INLINE_ ArchVec3 to_arch_vec3(const Vector3 &v) {
	return ArchVec3{ (float)v.x, (float)v.y, (float)v.z };
}

_FORCE_INLINE_ ArchQuat to_arch_quat(const Quaternion &q) {
	return ArchQuat{ (float)q.x, (float)q.y, (float)q.z, (float)q.w };
}

_FORCE_INLINE_ float clamp_TorqueLimit(float limit) {
	if (!std::isfinite(limit) || limit <= 0.0f) {
		return PX_MAX_F32;
	}
	return limit;
}

class ArchBatchRayFilter : public PxQueryFilterCallback {
public:
	uint32_t collision_mask = UINT32_MAX;
	int32_t exclude_body_token = 0;
	uint64_t exclude_rid_u64 = 0;
	const uint64_t *shared_exclude_rids = nullptr;
	int32_t shared_exclude_count = 0;
	bool collide_with_static = true;
	bool collide_with_dynamic = true;
	bool collide_with_areas = false;
	bool hit_from_inside = false;

	_FORCE_INLINE_ bool is_rid_excluded(uint64_t rid_u64) const {
		if (rid_u64 == 0) {
			return false;
		}
		if (exclude_rid_u64 != 0 && rid_u64 == exclude_rid_u64) {
			return true;
		}
		for (int32_t i = 0; i < shared_exclude_count; i++) {
			if (shared_exclude_rids[i] == rid_u64) {
				return true;
			}
		}
		return false;
	}

	virtual PxQueryHitType::Enum preFilter(const PxFilterData &p_filter_data, const PxShape *p_shape, const PxRigidActor *p_actor, PxHitFlags &) override {
		if (!p_shape || !p_actor) {
			return PxQueryHitType::eNONE;
		}

		// Skip articulation self-links if specifically excluded by link handle token.
		if (p_shape->getSimulationFilterData().word3 == ARCH_ARTICULATION_MARKER) {
			if (!collide_with_dynamic) {
				return PxQueryHitType::eNONE;
			}
			const int32_t link_token = (int32_t)(intptr_t)p_shape->userData;
			if (exclude_body_token > 0 && link_token == exclude_body_token) {
				return PxQueryHitType::eNONE;
			}
			// The link's Godot body can be excluded by RID, like any other body.
			const GodotPhysXBody3D *link_body = static_cast<const GodotPhysXBody3D *>(p_actor->userData);
			if (link_body && is_rid_excluded(link_body->get_self().get_id())) {
				return PxQueryHitType::eNONE;
			}
			const uint32_t layer = p_shape->getSimulationFilterData().word0;
			return (layer & collision_mask) != 0 ? PxQueryHitType::eBLOCK : PxQueryHitType::eNONE;
		}

		if (GodotPhysXArea3D::is_area_actor(p_actor)) {
			if (!collide_with_areas) {
				return PxQueryHitType::eNONE;
			}
			const GodotPhysXArea3D *area = static_cast<const GodotPhysXArea3D *>(p_actor->userData);
			if (!area) {
				return PxQueryHitType::eNONE;
			}
			if (is_rid_excluded(area->get_self().get_id())) {
				return PxQueryHitType::eNONE;
			}
			return (area->get_collision_layer() & collision_mask) != 0 ? PxQueryHitType::eBLOCK : PxQueryHitType::eNONE;
		}

		const GodotPhysXBody3D *body = static_cast<const GodotPhysXBody3D *>(p_actor->userData);
		if (!body) {
			return PxQueryHitType::eNONE;
		}
		const bool is_static = (body->get_mode() == PS3DE::BODY_MODE_STATIC);
		if (is_static && !collide_with_static) {
			return PxQueryHitType::eNONE;
		}
		if (!is_static && !collide_with_dynamic) {
			return PxQueryHitType::eNONE;
		}
		const uint64_t body_id = body->get_self().get_id();
		if (is_rid_excluded(body_id)) {
			return PxQueryHitType::eNONE;
		}
		if (exclude_body_token > 0 && (int32_t)body->get_self().get_local_index() == exclude_body_token) {
			return PxQueryHitType::eNONE;
		}
		return (body->get_collision_layer() & collision_mask) != 0 ? PxQueryHitType::eBLOCK : PxQueryHitType::eNONE;
	}

	virtual PxQueryHitType::Enum postFilter(const PxFilterData &, const PxQueryHit &p_hit, const PxShape *p_shape, const PxRigidActor *) override {
		if (!hit_from_inside && p_shape && static_cast<const PxLocationHit &>(p_hit).distance <= 0.0f) {
			const PxGeometryType::Enum gt = p_shape->getGeometry().getType();
			if (gt == PxGeometryType::eSPHERE || gt == PxGeometryType::eCAPSULE || gt == PxGeometryType::eBOX ||
					gt == PxGeometryType::eCONVEXMESH) {
				return PxQueryHitType::eNONE;
			}
		}
		return PxQueryHitType::eBLOCK;
	}
};

static int32_t run_raycast_batch_impl(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		const uint64_t *exclude_rids,
		const uint64_t *shared_exclude_rids,
		int32_t shared_exclude_count,
		AstraRayHitResult *legacy_results,
		uint64_t *out_hit_rids,
		AstraGodotRayHit *godot_results,
		int32_t count) {
	if (!queries || (!legacy_results && !godot_results) || count <= 0) {
		return 0;
	}
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing()) {
		return -1;
	}

	int32_t hit_count = 0;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		const GodotPhysXSpace3D *space = server->get_space(RID::from_uint64(space_rid_u64));
		PxScene *scene = space ? space->get_px_scene() : nullptr;
		if (!scene) {
			for (int32_t i = 0; i < count; i++) {
				if (legacy_results) {
					legacy_results[i] = AstraRayHitResult{};
				}
				if (out_hit_rids) {
					out_hit_rids[i] = 0;
				}
				if (godot_results) {
					godot_results[i] = AstraGodotRayHit{};
				}
			}
			hit_count = -2;
			return;
		}

		for (int32_t i = 0; i < count; i++) {
			const AstraRayQuery &q = queries[i];
			if (legacy_results) {
				legacy_results[i] = AstraRayHitResult{};
			}
			if (out_hit_rids) {
				out_hit_rids[i] = 0;
			}
			if (godot_results) {
				godot_results[i] = AstraGodotRayHit{};
			}

			if (!std::isfinite(q.max_distance) || q.max_distance <= 0.0f) {
				continue;
			}
			PxVec3 dir(q.direction.x, q.direction.y, q.direction.z);
			const float len_sq = dir.magnitudeSquared();
			if (!std::isfinite(len_sq) || len_sq <= 1e-12f) {
				continue;
			}
			dir *= (1.0f / std::sqrt(len_sq));
			const PxVec3 orig(q.origin.x, q.origin.y, q.origin.z);
			if (!orig.isFinite()) {
				continue;
			}

			ArchBatchRayFilter filter;
			filter.collision_mask = q.collision_mask;
			filter.exclude_body_token = q.exclude_body;
			filter.exclude_rid_u64 = exclude_rids ? exclude_rids[i] : 0;
			filter.shared_exclude_rids = shared_exclude_rids;
			filter.shared_exclude_count = shared_exclude_count;
			filter.collide_with_static = (q.flags & (ARCH_RAY_INCLUDE_HEIGHTFIELDS | ARCH_RAY_INCLUDE_SDF_VOLUMES)) != 0;
			filter.collide_with_dynamic = (q.flags & ARCH_RAY_INCLUDE_DYNAMIC_BODIES) != 0;
			filter.collide_with_areas = (q.flags & ARCH_RAY_COLLIDE_WITH_AREAS) != 0;
			filter.hit_from_inside = (q.flags & ARCH_RAY_HIT_FROM_INSIDE) != 0;

			PxQueryFlags qf = PxQueryFlag::ePREFILTER | PxQueryFlag::ePOSTFILTER;
			if (filter.collide_with_static || filter.collide_with_areas) {
				qf |= PxQueryFlag::eSTATIC;
			}
			if (filter.collide_with_dynamic || filter.collide_with_areas) {
				qf |= PxQueryFlag::eDYNAMIC;
			}
			PxQueryFilterData fd(qf);

			PxHitFlags hit_flags = PxHitFlag::ePOSITION | PxHitFlag::eNORMAL;
			if (godot_results) {
				hit_flags |= PxHitFlag::eFACE_INDEX;
			}
			if ((q.flags & ARCH_RAY_HIT_BACK_FACES) != 0) {
				hit_flags |= PxHitFlag::eMESH_BOTH_SIDES;
			}

			PxRaycastBuffer buf;
			if (!scene->raycast(orig, dir, (PxReal)q.max_distance, buf, hit_flags, fd, &filter) || !buf.hasBlock) {
				continue;
			}

			const PxRaycastHit &b = buf.block;
			uint32_t flags = ARCH_HIT_FLAG_HIT;
			int32_t body_token = 0;
			uint64_t hit_rid = 0;
			uint64_t collider_id = 0;
			int32_t shape_idx = 0;
			int32_t face_index = -1;
			const ArchVec3 pos{ b.position.x, b.position.y, b.position.z };
			const ArchVec3 norm = b.distance <= 0.0f ? ArchVec3{ 0.0f, 0.0f, 0.0f } : ArchVec3{ b.normal.x, b.normal.y, b.normal.z };

			if (b.shape && b.shape->getSimulationFilterData().word3 == ARCH_ARTICULATION_MARKER) {
				body_token = (int32_t)(intptr_t)b.shape->userData;
				flags |= ARCH_HIT_FLAG_DYNAMIC_BODY;
				// The token stays the link handle; the RID is the link's Godot body, so hit code can match it.
				if (b.actor && b.actor->userData) {
					const GodotPhysXBody3D *body = static_cast<const GodotPhysXBody3D *>(b.actor->userData);
					hit_rid = body->get_self().get_id();
					collider_id = (uint64_t)body->get_instance_id();
				}
			} else if (b.actor && !GodotPhysXArea3D::is_area_actor(b.actor) && b.actor->userData) {
				const GodotPhysXBody3D *body = static_cast<const GodotPhysXBody3D *>(b.actor->userData);
				body_token = (int32_t)body->get_self().get_local_index();
				hit_rid = body->get_self().get_id();
				collider_id = (uint64_t)body->get_instance_id();
				flags |= (body->get_mode() == PS3DE::BODY_MODE_STATIC) ? ARCH_HIT_FLAG_STATIC_FIELD : ARCH_HIT_FLAG_DYNAMIC_BODY;
				shape_idx = b.shape ? (int32_t)(intptr_t)b.shape->userData : 0;
			} else if (b.actor && GodotPhysXArea3D::is_area_actor(b.actor) && b.actor->userData) {
				const GodotPhysXArea3D *area = static_cast<const GodotPhysXArea3D *>(b.actor->userData);
				body_token = (int32_t)area->get_self().get_local_index();
				hit_rid = area->get_self().get_id();
				collider_id = (uint64_t)area->get_instance_id();
				flags |= ARCH_HIT_FLAG_AREA;
				shape_idx = b.shape ? (int32_t)(intptr_t)b.shape->userData : 0;
			}
			if (b.faceIndex != 0xFFFFFFFFu) {
				face_index = (int32_t)b.faceIndex;
			}

			if (legacy_results) {
				legacy_results[i] = AstraRayHitResult{ flags, body_token, b.distance, pos, norm };
			}
			if (out_hit_rids) {
				out_hit_rids[i] = hit_rid;
			}
			if (godot_results) {
				godot_results[i] = AstraGodotRayHit{ flags, body_token, b.distance, pos, norm, hit_rid, collider_id, shape_idx, face_index };
			}
			hit_count++;
		}
	},
			true);

	return hit_count;
}

static void apply_articulation_drive_cmd(PxArticulationJointReducedCoordinate *joint, const AstraJointDriveCmd &cmd, bool autowake) {
	if (!joint) {
		return;
	}
	if (cmd.enabled == 0) {
		const PxArticulationDrive off_drive(0.0f, 0.0f, 0.0f, PxArticulationDriveType::eNONE);
		joint->setDriveParams(PxArticulationAxis::eTWIST, off_drive);
		joint->setDriveParams(PxArticulationAxis::eSWING1, off_drive);
		joint->setDriveParams(PxArticulationAxis::eSWING2, off_drive);
		return;
	}

	const float stiffness = std::max(0.0f, cmd.stiffness);
	const float damping = std::max(0.0f, cmd.damping);
	const float max_force = clamp_TorqueLimit(cmd.torque_limit);
	const PxArticulationDrive drive(stiffness, damping, max_force, PxArticulationDriveType::eFORCE);
	joint->setDriveParams(PxArticulationAxis::eTWIST, drive);
	joint->setDriveParams(PxArticulationAxis::eSWING1, drive);
	joint->setDriveParams(PxArticulationAxis::eSWING2, drive);

	PxQuat q(cmd.target_relative_rotation.x, cmd.target_relative_rotation.y, cmd.target_relative_rotation.z, cmd.target_relative_rotation.w);
	if (!q.isFinite() || q.magnitudeSquared() < 1e-12f) {
		q = PxQuat(PxIdentity);
	} else {
		q.normalize();
	}
	if (q.w < 0.0f) {
		q = -q;
	}

	const float v_len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
	float twist = 0.0f;
	float swing1 = 0.0f;
	float swing2 = 0.0f;
	if (v_len > 1e-6f) {
		const float angle = 2.0f * std::atan2(v_len, q.w);
		const float scale = angle / v_len;
		twist = std::clamp(q.x * scale, -PxPi + 1e-4f, PxPi - 1e-4f);
		swing1 = std::clamp(q.y * scale, -PxPi + 1e-4f, PxPi - 1e-4f);
		swing2 = std::clamp(q.z * scale, -PxPi + 1e-4f, PxPi - 1e-4f);
	}

	if (joint->getMotion(PxArticulationAxis::eTWIST) != PxArticulationMotion::eLOCKED) {
		joint->setDriveTarget(PxArticulationAxis::eTWIST, twist, autowake);
	}
	if (joint->getMotion(PxArticulationAxis::eSWING1) != PxArticulationMotion::eLOCKED) {
		joint->setDriveTarget(PxArticulationAxis::eSWING1, swing1, false);
	}
	if (joint->getMotion(PxArticulationAxis::eSWING2) != PxArticulationMotion::eLOCKED) {
		joint->setDriveTarget(PxArticulationAxis::eSWING2, swing2, false);
	}
}

} //namespace

ARCH_ABI_EXPORT uint32_t astra_physx_abi_version() {
	const GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing() || !server->get_px_physics()) {
		return 0u;
	}
	return ARCH_ABI_MAGIC_VERSION;
}

ARCH_ABI_EXPORT int32_t astra_physx_cook_triangle_mesh(const float *faces_xyz, int32_t vertex_count, int32_t backface_collision, uint8_t *out, int32_t out_capacity) {
	if (!faces_xyz || vertex_count < 3 || vertex_count % 3 != 0) {
		return -1;
	}
	Vector<Vector3> faces;
	faces.resize(vertex_count);
	Vector3 *w = faces.ptrw();
	for (int32_t i = 0; i < vertex_count; i++) {
		w[i] = Vector3(faces_xyz[i * 3 + 0], faces_xyz[i * 3 + 1], faces_xyz[i * 3 + 2]);
	}
	const PackedByteArray cooked = GodotPhysXShape3D::cook_concave(faces, backface_collision != 0);
	if (cooked.is_empty()) {
		return -1;
	}
	if (out && cooked.size() <= out_capacity) {
		memcpy(out, cooked.ptr(), cooked.size());
	}
	return (int32_t)cooked.size();
}

ARCH_ABI_EXPORT int32_t astra_physx_raycast_batch(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		AstraRayHitResult *results,
		int32_t count) {
	return run_raycast_batch_impl(space_rid_u64, queries, nullptr, nullptr, 0, results, nullptr, nullptr, count);
}

ARCH_ABI_EXPORT int32_t astra_physx_raycast_batch_ex(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		const uint64_t *exclude_rids,
		AstraRayHitResult *results,
		uint64_t *out_hit_rids,
		int32_t count) {
	return run_raycast_batch_impl(space_rid_u64, queries, exclude_rids, nullptr, 0, results, out_hit_rids, nullptr, count);
}

ARCH_ABI_EXPORT int32_t astra_physx_raycast_batch_godot(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		const uint64_t *per_ray_exclude_rids,
		const uint64_t *shared_exclude_rids,
		int32_t shared_exclude_count,
		AstraGodotRayHit *results,
		int32_t count) {
	return run_raycast_batch_impl(
			space_rid_u64,
			queries,
			per_ray_exclude_rids,
			shared_exclude_rids,
			shared_exclude_count,
			nullptr,
			nullptr,
			results,
			count);
}

ARCH_ABI_EXPORT int32_t astra_physx_sync_and_drive_bodies(
		const uint64_t *body_rids,
		const int32_t *body_handles,
		AstraBodyStateSnapshot *out_states,
		int32_t body_count,
		const uint64_t *joint_rids,
		const AstraJointDriveCmd *cmds,
		int32_t joint_count,
		float delta_seconds) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing()) {
		return -1;
	}

	const real_t dt = (std::isfinite(delta_seconds) && delta_seconds > 0.0f) ? (real_t)delta_seconds : (real_t)(1.0f / 60.0f);
	int32_t synced = 0;

	GodotPhysXServer3D::run_on_physics_thread([&]() {
		if (body_rids && out_states && body_count > 0) {
			for (int32_t i = 0; i < body_count; i++) {
				AstraBodyStateSnapshot snap{};
				snap.body = body_handles ? body_handles[i] : 0;
				const GodotPhysXBody3D *body = server->get_body(RID::from_uint64(body_rids[i]));
				if (body) {
					const Transform3D xf = body->get_transform();
					snap.flags = 1u | (body->is_sleeping() ? 0u : 2u);
					snap.position = to_arch_vec3(xf.origin);
					snap.rotation = to_arch_quat(xf.basis.get_rotation_quaternion().normalized());
					snap.linear_velocity = to_arch_vec3(body->get_linear_velocity());
					snap.angular_velocity = to_arch_vec3(body->get_angular_velocity());
					synced++;
				}
				out_states[i] = snap;
			}
		}

		if (joint_rids && cmds && joint_count > 0) {
			for (int32_t i = 0; i < joint_count; i++) {
				GodotPhysXJoint3D *joint = server->get_joint(RID::from_uint64(joint_rids[i]));
				if (!joint || joint->get_type() == PS3DE::JOINT_TYPE_SLIDER) {
					continue;
				}
				const AstraJointDriveCmd &cmd = cmds[i];
				joint->set_drive_acceleration(false);
				joint->set_slerp_drive(cmd.enabled != 0, std::max(0.0f, cmd.stiffness), std::max(0.0f, cmd.damping), clamp_TorqueLimit(cmd.torque_limit));
				if (cmd.enabled != 0) {
					Quaternion q(cmd.target_relative_rotation.x, cmd.target_relative_rotation.y, cmd.target_relative_rotation.z, cmd.target_relative_rotation.w);
					if (q.length_squared() > 1e-12f) {
						q.normalize();
					} else {
						q = Quaternion();
					}
					joint->set_drive_target(Transform3D(Basis(q), Vector3()), dt);
				}
			}
		}
	},
			true);

	return synced;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_create(
		uint64_t space_rid_u64,
		int32_t max_links,
		uint32_t disable_self_collision) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing() || !server->get_px_physics()) {
		return 0;
	}
	(void)max_links;
	(void)space_rid_u64;

	int32_t out_handle = 0;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxPhysics *px = server->get_px_physics();
		PxArticulationReducedCoordinate *art = px->createArticulationReducedCoordinate();
		if (!art) {
			return;
		}
		if (disable_self_collision != 0) {
			art->setArticulationFlag(PxArticulationFlag::eDISABLE_SELF_COLLISION, true);
		}
		art->setSolverIterationCounts(8, 2);

		MutexLock lock(g_arch_abi_mutex);
		const int32_t handle = g_next_art_id++;
		ArchArticulationRecord rec;
		rec.id = handle;
		rec.articulation = art;
		g_articulations[handle] = std::move(rec);
		out_handle = handle;
	},
			true);

	return out_handle;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_add_capsule_link(
		int32_t art_handle,
		int32_t parent_link_handle,
		const AstraArticulationLinkDesc *desc) {
	if (!desc || art_handle <= 0) {
		return 0;
	}
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing() || !server->get_px_physics()) {
		return 0;
	}

	int32_t out_link_handle = 0;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxPhysics *px = server->get_px_physics();
		PxArticulationReducedCoordinate *art = nullptr;
		PxArticulationLink *parent_link = nullptr;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto it = g_articulations.find(art_handle);
			if (it == g_articulations.end() || !it->second.articulation || it->second.in_scene) {
				return;
			}
			art = it->second.articulation;
			if (parent_link_handle > 0) {
				auto lit = g_links.find(parent_link_handle);
				if (lit == g_links.end() || lit->second.articulation_id != art_handle) {
					return;
				}
				parent_link = lit->second.link;
			}
		}

		const PxTransform link_pose = to_px_tr(desc->position, desc->rotation);
		PxArticulationLink *link = art->createLink(parent_link, link_pose);
		if (!link) {
			return;
		}
		link->userData = nullptr;
		link->setLinearDamping(std::max(0.0f, desc->linear_damping));
		link->setAngularDamping(std::max(0.0f, desc->angular_damping));

		const float radius = std::max(0.01f, desc->capsule_radius);
		const float half_cyl = std::max(0.005f, (std::max(desc->capsule_height, radius * 2.0f) - 2.0f * radius) * 0.5f);
		PxMaterial *mat = px->createMaterial(std::max(0.0f, desc->friction), std::max(0.0f, desc->friction), std::clamp(desc->restitution, 0.0f, 1.0f));
		PxShape *shape = PxRigidActorExt::createExclusiveShape(*link, PxCapsuleGeometry(radius, half_cyl), *mat);

		const int32_t link_handle = [&]() {
			MutexLock lock(g_arch_abi_mutex);
			return g_next_link_id++;
		}();

		if (shape) {
			const PxTransform shape_offset = to_px_tr(desc->shape_offset, desc->shape_rotation);
			const PxTransform capsule_rot(PxQuat(PxHalfPi, PxVec3(0.0f, 0.0f, 1.0f)));
			shape->setLocalPose(shape_offset * capsule_rot);
			shape->userData = (void *)(intptr_t)link_handle;
			PxFilterData fd(desc->collision_layer, desc->collision_mask, 0u, ARCH_ARTICULATION_MARKER);
			shape->setSimulationFilterData(fd);
			shape->setQueryFilterData(fd);
		}
		PxRigidBodyExt::setMassAndUpdateInertia(*link, std::max(0.05f, desc->mass));

		PxArticulationJointReducedCoordinate *inbound = static_cast<PxArticulationJointReducedCoordinate *>(link->getInboundJoint());
		if (inbound && parent_link != nullptr) {
			inbound->setParentPose(to_px_tr(desc->parent_anchor, desc->parent_frame_rotation));
			inbound->setChildPose(to_px_tr(desc->child_anchor, desc->child_frame_rotation));

			const bool use_limits = (desc->flags & ARCH_JOINT_FLAG_ENABLE_ANGULAR_LIMITS) != 0;
			const PxArticulationAxis::Enum axes[3] = {
				PxArticulationAxis::eTWIST,
				PxArticulationAxis::eSWING1,
				PxArticulationAxis::eSWING2
			};
			const float lows[3] = {
				desc->angular_lower_limit_radians.x,
				desc->angular_lower_limit_radians.y,
				desc->angular_lower_limit_radians.z
			};
			const float highs[3] = {
				desc->angular_upper_limit_radians.x,
				desc->angular_upper_limit_radians.y,
				desc->angular_upper_limit_radians.z
			};

			bool any_free = false;
			for (int a = 0; a < 3; a++) {
				if (use_limits) {
					const float lo = std::clamp(std::min(lows[a], highs[a]), -PxPi + 1e-4f, PxPi - 1e-4f);
					const float hi = std::clamp(std::max(lows[a], highs[a]), -PxPi + 1e-4f, PxPi - 1e-4f);
					if (hi - lo <= 0.008f) {
						inbound->setMotion(axes[a], PxArticulationMotion::eLOCKED);
					} else {
						any_free = true;
						inbound->setMotion(axes[a], PxArticulationMotion::eLIMITED);
						inbound->setLimitParams(axes[a], PxArticulationLimit(lo, hi));
					}
				} else {
					any_free = true;
					inbound->setMotion(axes[a], PxArticulationMotion::eFREE);
				}
			}

			inbound->setJointType(any_free ? PxArticulationJointType::eSPHERICAL : PxArticulationJointType::eFIX);
			if (any_free && (desc->stiffness > 0.0f || desc->damping > 0.0f)) {
				const PxArticulationDrive init_drive(std::max(0.0f, desc->stiffness), std::max(0.0f, desc->damping), clamp_TorqueLimit(desc->torque_limit), PxArticulationDriveType::eFORCE);
				for (int a = 0; a < 3; a++) {
					if (inbound->getMotion(axes[a]) != PxArticulationMotion::eLOCKED) {
						inbound->setDriveParams(axes[a], init_drive);
					}
				}
			}
		}

		MutexLock lock(g_arch_abi_mutex);
		auto it = g_articulations.find(art_handle);
		if (it != g_articulations.end()) {
			it->second.link_ids.push_back(link_handle);
			if (mat) {
				it->second.materials.push_back(mat);
			}
		}
		ArchLinkRecord lrec;
		lrec.id = link_handle;
		lrec.articulation_id = art_handle;
		lrec.link = link;
		lrec.inbound_joint = inbound;
		lrec.collision_layer = desc->collision_layer;
		lrec.capsule_radius = radius;
		// The link is also a Godot body, so raycasts and body queries resolve to it. The body adopts the link as its
		// actor; the articulation keeps owning the link.
		if (GodotPhysXBody3D *body = server->get_body(server->body_create())) {
			// Set before adopting: a body with no actor only stores them, so the link shape keeps its own filter data.
			body->set_collision_layer(desc->collision_layer);
			body->set_collision_mask(desc->collision_mask);
			body->adopt_articulation_link(link);
			lrec.body_rid = body->get_self().get_id();
		}
		g_links[link_handle] = lrec;
		out_link_handle = link_handle;
	},
			true);

	return out_link_handle;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_add_to_scene(int32_t art_handle, uint64_t space_rid_u64) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing()) {
		return -1;
	}

	int32_t rc = -1;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		const GodotPhysXSpace3D *space = server->get_space(RID::from_uint64(space_rid_u64));
		PxScene *scene = space ? space->get_px_scene() : nullptr;
		if (!scene) {
			return;
		}
		MutexLock lock(g_arch_abi_mutex);
		auto it = g_articulations.find(art_handle);
		if (it == g_articulations.end() || !it->second.articulation || it->second.in_scene) {
			return;
		}
		scene->addArticulation(*it->second.articulation);
		it->second.scene = scene;
		it->second.in_scene = true;
		rc = 0;
	},
			true);

	return rc;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_destroy(int32_t art_handle) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing()) {
		return -1;
	}

	int32_t rc = -1;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		ArchArticulationRecord rec;
		// Free the link bodies first: each lets go of its link before the articulation releases it.
		std::vector<uint64_t> body_rids;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto ait = g_articulations.find(art_handle);
			if (ait != g_articulations.end()) {
				for (int32_t lid : ait->second.link_ids) {
					auto lit = g_links.find(lid);
					if (lit != g_links.end() && lit->second.body_rid != 0) {
						body_rids.push_back(lit->second.body_rid);
					}
				}
			}
		}
		for (uint64_t body_rid : body_rids) {
			server->free_rid(RID::from_uint64(body_rid));
		}
		{
			MutexLock lock(g_arch_abi_mutex);
			auto it = g_articulations.find(art_handle);
			if (it == g_articulations.end()) {
				return;
			}
			rec = std::move(it->second);
			for (int32_t lid : rec.link_ids) {
				g_links.erase(lid);
			}
			g_articulations.erase(it);
		}
		if (rec.articulation) {
			if (rec.in_scene && rec.scene) {
				rec.scene->removeArticulation(*rec.articulation);
			}
			rec.articulation->release();
		}
		for (PxMaterial *m : rec.materials) {
			if (m) {
				m->release();
			}
		}
		rc = 0;
	},
			true);

	return rc;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_sync_and_drive(
		int32_t art_handle,
		const int32_t *link_handles,
		AstraBodyStateSnapshot *out_states,
		int32_t link_count,
		const AstraJointDriveCmd *cmds,
		int32_t joint_count) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing()) {
		return -1;
	}

	int32_t synced = 0;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxArticulationReducedCoordinate *art = nullptr;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto ait = g_articulations.find(art_handle);
			if (ait != g_articulations.end()) {
				art = ait->second.articulation;
			}
		}
		if (!art) {
			synced = -2;
			return;
		}

		if (link_handles && out_states && link_count > 0) {
			const bool awake = !art->isSleeping();
			MutexLock lock(g_arch_abi_mutex);
			for (int32_t i = 0; i < link_count; i++) {
				AstraBodyStateSnapshot snap{};
				snap.body = link_handles[i];
				auto it = g_links.find(link_handles[i]);
				if (it != g_links.end() && it->second.link) {
					const PxArticulationLink *link = it->second.link;
					const PxTransform pose = link->getGlobalPose();
					const PxVec3 lv = link->getLinearVelocity();
					const PxVec3 av = link->getAngularVelocity();
					snap.flags = 1u | (awake ? 2u : 0u);
					snap.position = ArchVec3{ pose.p.x, pose.p.y, pose.p.z };
					snap.rotation = ArchQuat{ pose.q.x, pose.q.y, pose.q.z, pose.q.w };
					snap.linear_velocity = ArchVec3{ lv.x, lv.y, lv.z };
					snap.angular_velocity = ArchVec3{ av.x, av.y, av.z };
					synced++;
				}
				out_states[i] = snap;
			}
		}

		if (cmds && joint_count > 0) {
			MutexLock lock(g_arch_abi_mutex);
			for (int32_t i = 0; i < joint_count; i++) {
				const AstraJointDriveCmd &cmd = cmds[i];
				auto it = g_links.find(cmd.joint);
				if (it == g_links.end() || !it->second.inbound_joint) {
					continue;
				}
				if (it->second.severed) {
					AstraJointDriveCmd off_cmd = cmd;
					off_cmd.enabled = 0;
					apply_articulation_drive_cmd(it->second.inbound_joint, off_cmd, false);
					continue;
				}
				apply_articulation_drive_cmd(it->second.inbound_joint, cmd, i == 0);
			}
		}
	},
			true);

	return synced;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_apply_force_or_impulse(
		int32_t link_handle,
		int32_t op_kind,
		float x,
		float y,
		float z) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing()) {
		return -1;
	}
	if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
		return -2;
	}

	int32_t rc = -1;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxArticulationLink *link = nullptr;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto it = g_links.find(link_handle);
			if (it != g_links.end()) {
				link = it->second.link;
			}
		}
		if (!link) {
			return;
		}
		const PxVec3 v(x, y, z);
		if (op_kind == 0) {
			link->addForce(v, PxForceMode::eFORCE, true);
		} else if (op_kind == 1) {
			link->addTorque(v, PxForceMode::eFORCE, true);
		} else {
			// PxRigidBody.h rules out impulses on articulation links, so it goes in as a force over the next step.
			// PhysX 5.10 applies eIMPULSE to a link the same way; this keeps to the documented call.
			const Engine *engine = Engine::get_singleton();
			const double step = engine->get_time_scale() / engine->get_physics_ticks_per_second();
			if (step > 0.0) {
				link->addForce(v * (PxReal)(1.0 / step), PxForceMode::eFORCE, true);
			}
		}
		rc = 0;
	},
			true);

	return rc;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_teleport_root(
		int32_t art_handle,
		ArchVec3 pos,
		ArchQuat rot,
		int32_t reset_velocities) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing() || art_handle <= 0) {
		return -1;
	}

	int32_t rc = -1;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxArticulationReducedCoordinate *art = nullptr;
		bool in_scene = false;
		std::vector<int32_t> link_ids;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto it = g_articulations.find(art_handle);
			if (it == g_articulations.end() || !it->second.articulation) {
				return;
			}
			art = it->second.articulation;
			in_scene = it->second.in_scene;
			link_ids = it->second.link_ids;
		}

		art->setRootGlobalPose(to_px_tr(pos, rot), true);
		if (reset_velocities != 0) {
			art->setRootLinearVelocity(PxVec3(PxZero));
			art->setRootAngularVelocity(PxVec3(PxZero));
			MutexLock lock(g_arch_abi_mutex);
			for (int32_t lid : link_ids) {
				auto lit = g_links.find(lid);
				if (lit == g_links.end() || !lit->second.inbound_joint) {
					continue;
				}
				PxArticulationJointReducedCoordinate *j = lit->second.inbound_joint;
				const PxArticulationAxis::Enum axes[3] = {
					PxArticulationAxis::eTWIST,
					PxArticulationAxis::eSWING1,
					PxArticulationAxis::eSWING2
				};
				for (int a = 0; a < 3; a++) {
					if (j->getMotion(axes[a]) != PxArticulationMotion::eLOCKED) {
						j->setJointVelocity(axes[a], 0.0f);
					}
				}
			}
		}
		if (in_scene) {
			PxArticulationKinematicFlags flags = PxArticulationKinematicFlag::ePOSITION;
			if (reset_velocities != 0) {
				flags |= PxArticulationKinematicFlag::eVELOCITY;
			}
			art->updateKinematic(flags);
		}
		rc = 0;
	},
			true);

	return rc;
}

ARCH_ABI_EXPORT uint64_t astra_physx_articulation_link_body_rid(int32_t link_handle) {
	MutexLock lock(g_arch_abi_mutex);
	auto it = g_links.find(link_handle);
	return it != g_links.end() ? it->second.body_rid : 0u;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_set_link_severed(
		int32_t link_handle,
		int32_t severed) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing() || link_handle <= 0) {
		return -1;
	}

	int32_t rc = -1;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxArticulationJointReducedCoordinate *joint = nullptr;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto it = g_links.find(link_handle);
			if (it == g_links.end()) {
				return;
			}
			it->second.severed = (severed != 0);
			joint = it->second.inbound_joint;
		}
		if (joint && severed != 0) {
			AstraJointDriveCmd off{};
			off.enabled = 0;
			apply_articulation_drive_cmd(joint, off, false);
		}
		rc = 0;
	},
			true);

	return rc;
}

ARCH_ABI_EXPORT int32_t astra_physx_articulation_set_link_armature(
		int32_t link_handle,
		float armature) {
	GodotPhysXServer3D *server = GodotPhysXServer3D::get_singleton();
	if (!server || server->is_finishing() || link_handle <= 0 || !std::isfinite(armature) || armature < 0.0f) {
		return -1;
	}

	int32_t rc = -1;
	GodotPhysXServer3D::run_on_physics_thread([&]() {
		PxArticulationJointReducedCoordinate *joint = nullptr;
		{
			MutexLock lock(g_arch_abi_mutex);
			auto it = g_links.find(link_handle);
			if (it == g_links.end()) {
				return;
			}
			joint = it->second.inbound_joint;
		}
		// The root link has no inbound joint.
		if (!joint) {
			return;
		}
		joint->setArmature(PxArticulationAxis::eTWIST, armature);
		joint->setArmature(PxArticulationAxis::eSWING1, armature);
		joint->setArmature(PxArticulationAxis::eSWING2, armature);
		rc = 0;
	},
			true);

	return rc;
}

void astra_physx_abi_shutdown() {
	MutexLock lock(g_arch_abi_mutex);
	g_links.clear();
	g_articulations.clear();
}
