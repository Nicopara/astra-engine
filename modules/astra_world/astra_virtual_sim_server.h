#pragma once

#include "core/math/vector3i.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"

#include <cstdint>

class AstraVirtualSimServer : public Object {
	GDCLASS(AstraVirtualSimServer, Object);

public:
	enum VirtualNodeKind {
		KIND_PRODUCER = 0,
		KIND_CONSUMER = 1,
		KIND_STORAGE = 2,
	};

private:
	struct VirtualNode {
		uint64_t id = 0;
		int64_t planet_id = 0;
		Vector3i chunk;
		VirtualNodeKind kind = KIND_PRODUCER;
		float rate_per_sec = 0.0f;
		float amount = 0.0f;
		float capacity = 100.0f;
	};

	struct VirtualLink {
		uint64_t from_id = 0;
		uint64_t to_id = 0;
		float transfer_rate = 10.0f;
	};

	struct ChunkAnchor {
		uint64_t id = 0;
		int64_t planet_id = 0;
		Vector3i chunk;
		int radius_chunks = 1;
		uint64_t owner_id = 0;
	};

	static AstraVirtualSimServer *singleton;

	HashMap<uint64_t, VirtualNode> nodes;
	LocalVector<VirtualLink> links;
	LocalVector<ChunkAnchor> anchors;
	uint64_t next_id = 1;

protected:
	static void _bind_methods();

public:
	static AstraVirtualSimServer *get_singleton() { return singleton; }

	AstraVirtualSimServer();
	~AstraVirtualSimServer();

	// Layer 1: O(1) Timestamp Catch-Up Solvers
	Dictionary evaluate_crop_catchup(
			int p_stage,
			int p_max_stage,
			double p_progress_sec,
			double p_seconds_per_stage,
			double p_elapsed_sec,
			double p_water_available = 1e9,
			double p_water_per_sec = 0.0) const;

	Dictionary evaluate_processor_catchup(
			int p_input_count,
			int p_output_count,
			int p_output_cap,
			double p_fuel_sec,
			double p_craft_time_sec,
			double p_elapsed_sec) const;

	double evaluate_power_catchup(
			double p_stored_energy,
			double p_capacity,
			double p_net_watts,
			double p_elapsed_sec) const;

	// Layer 2: Headless Virtual Simulation Graph & Chunk Anchors
	uint64_t register_virtual_node(int64_t p_planet_id, const Vector3i &p_chunk, VirtualNodeKind p_kind, float p_rate_per_sec, float p_capacity, float p_initial_amount = 0.0f);
	bool unregister_virtual_node(uint64_t p_id);
	bool link_virtual_nodes(uint64_t p_from_id, uint64_t p_to_id, float p_transfer_rate_per_sec);
	bool unlink_virtual_nodes(uint64_t p_from_id, uint64_t p_to_id);
	void step_virtual(double p_delta);
	Dictionary get_virtual_node_state(uint64_t p_id) const;

	uint64_t register_chunk_anchor(int64_t p_planet_id, const Vector3i &p_chunk, int p_radius_chunks, uint64_t p_owner_id, int p_max_per_owner = 4);
	bool unregister_chunk_anchor(uint64_t p_anchor_id);
	TypedArray<Vector3i> get_anchored_chunks(int64_t p_planet_id) const;
	void clear_all();
};

VARIANT_ENUM_CAST(AstraVirtualSimServer::VirtualNodeKind);
