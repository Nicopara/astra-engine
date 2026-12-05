#include "astra_virtual_sim_server.h"

#include "core/object/class_db.h"

#include <cmath>

AstraVirtualSimServer *AstraVirtualSimServer::singleton = nullptr;

AstraVirtualSimServer::AstraVirtualSimServer() {
	singleton = this;
}

AstraVirtualSimServer::~AstraVirtualSimServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

Dictionary AstraVirtualSimServer::evaluate_crop_catchup(
		int p_stage,
		int p_max_stage,
		double p_progress_sec,
		double p_seconds_per_stage,
		double p_elapsed_sec,
		double p_water_available,
		double p_water_per_sec) const {
	int stage = CLAMP(p_stage, 0, MAX(0, p_max_stage));
	double progress = MAX(0.0, p_progress_sec);
	double water = MAX(0.0, p_water_available);

	if (stage < p_max_stage && p_seconds_per_stage > 0.0 && p_elapsed_sec > 0.0) {
		double active_elapsed = p_elapsed_sec;
		if (p_water_per_sec > 0.0) {
			double max_water_time = water / p_water_per_sec;
			active_elapsed = MIN(active_elapsed, max_water_time);
			water = MAX(0.0, water - active_elapsed * p_water_per_sec);
		}
		double total = progress + active_elapsed;
		int stages_gained = (int)std::floor(total / p_seconds_per_stage);
		if (stage + stages_gained >= p_max_stage) {
			stage = p_max_stage;
			progress = 0.0;
		} else {
			stage += stages_gained;
			progress = total - (double)stages_gained * p_seconds_per_stage;
		}
	}

	Dictionary out;
	out["stage"] = stage;
	out["progress_sec"] = progress;
	out["water_remaining"] = water;
	return out;
}

Dictionary AstraVirtualSimServer::evaluate_processor_catchup(
		int p_input_count,
		int p_output_count,
		int p_output_cap,
		double p_fuel_sec,
		double p_craft_time_sec,
		double p_elapsed_sec) const {
	int input = MAX(0, p_input_count);
	int output = MAX(0, p_output_count);
	int cap = MAX(0, p_output_cap);
	double fuel = MAX(0.0, p_fuel_sec);
	int crafted = 0;

	if (p_craft_time_sec > 0.0 && p_elapsed_sec > 0.0 && input > 0 && output < cap && fuel > 0.0) {
		double active_time = MIN(p_elapsed_sec, fuel);
		int by_time = (int)std::floor(active_time / p_craft_time_sec);
		int room = cap - output;
		crafted = MIN(input, MIN(by_time, room));
		input -= crafted;
		output += crafted;
		fuel = MAX(0.0, fuel - (double)crafted * p_craft_time_sec);
	}

	Dictionary out;
	out["crafted"] = crafted;
	out["input_count"] = input;
	out["output_count"] = output;
	out["fuel_sec"] = fuel;
	return out;
}

double AstraVirtualSimServer::evaluate_power_catchup(
		double p_stored_energy,
		double p_capacity,
		double p_net_watts,
		double p_elapsed_sec) const {
	double cap = MAX(0.0, p_capacity);
	double elapsed = MAX(0.0, p_elapsed_sec);
	return CLAMP(p_stored_energy + p_net_watts * elapsed, 0.0, cap);
}

uint64_t AstraVirtualSimServer::register_virtual_node(
		int64_t p_planet_id,
		const Vector3i &p_chunk,
		VirtualNodeKind p_kind,
		float p_rate_per_sec,
		float p_capacity,
		float p_initial_amount) {
	VirtualNode n;
	n.id = next_id++;
	n.planet_id = p_planet_id;
	n.chunk = p_chunk;
	n.kind = p_kind;
	n.rate_per_sec = p_rate_per_sec;
	n.capacity = MAX(0.0f, p_capacity);
	n.amount = CLAMP(p_initial_amount, 0.0f, n.capacity);
	nodes.insert(n.id, n);
	return n.id;
}

bool AstraVirtualSimServer::unregister_virtual_node(uint64_t p_id) {
	if (!nodes.erase(p_id)) {
		return false;
	}
	for (int i = (int)links.size() - 1; i >= 0; i--) {
		if (links[i].from_id == p_id || links[i].to_id == p_id) {
			links.remove_at_unordered(i);
		}
	}
	return true;
}

bool AstraVirtualSimServer::link_virtual_nodes(uint64_t p_from_id, uint64_t p_to_id, float p_transfer_rate_per_sec) {
	if (!nodes.has(p_from_id) || !nodes.has(p_to_id) || p_from_id == p_to_id) {
		return false;
	}
	for (uint32_t i = 0; i < links.size(); i++) {
		if (links[i].from_id == p_from_id && links[i].to_id == p_to_id) {
			links[i].transfer_rate = MAX(0.0f, p_transfer_rate_per_sec);
			return true;
		}
	}
	links.push_back({ p_from_id, p_to_id, MAX(0.0f, p_transfer_rate_per_sec) });
	return true;
}

bool AstraVirtualSimServer::unlink_virtual_nodes(uint64_t p_from_id, uint64_t p_to_id) {
	for (uint32_t i = 0; i < links.size(); i++) {
		if (links[i].from_id == p_from_id && links[i].to_id == p_to_id) {
			links.remove_at_unordered(i);
			return true;
		}
	}
	return false;
}

void AstraVirtualSimServer::step_virtual(double p_delta) {
	if (p_delta <= 0.0) {
		return;
	}
	float dt = (float)p_delta;

	for (KeyValue<uint64_t, VirtualNode> &kv : nodes) {
		VirtualNode &n = kv.value;
		if (n.kind == KIND_PRODUCER) {
			n.amount = MIN(n.capacity, n.amount + MAX(0.0f, n.rate_per_sec) * dt);
		} else if (n.kind == KIND_CONSUMER) {
			n.amount = MAX(0.0f, n.amount - MAX(0.0f, n.rate_per_sec) * dt);
		}
	}

	for (uint32_t i = 0; i < links.size(); i++) {
		const VirtualLink &l = links[i];
		VirtualNode *src = nodes.getptr(l.from_id);
		VirtualNode *dst = nodes.getptr(l.to_id);
		if (!src || !dst) {
			continue;
		}
		float avail = src->amount;
		float room = MAX(0.0f, dst->capacity - dst->amount);
		float move = MIN(l.transfer_rate * dt, MIN(avail, room));
		if (move > 0.0f) {
			src->amount -= move;
			dst->amount += move;
		}
	}
}

Dictionary AstraVirtualSimServer::get_virtual_node_state(uint64_t p_id) const {
	Dictionary out;
	const VirtualNode *n = nodes.getptr(p_id);
	if (!n) {
		out["found"] = false;
		return out;
	}
	out["found"] = true;
	out["planet_id"] = n->planet_id;
	out["chunk"] = n->chunk;
	out["kind"] = (int)n->kind;
	out["amount"] = n->amount;
	out["capacity"] = n->capacity;
	out["rate"] = n->rate_per_sec;
	return out;
}

uint64_t AstraVirtualSimServer::register_chunk_anchor(int64_t p_planet_id, const Vector3i &p_chunk, int p_radius_chunks, uint64_t p_owner_id, int p_max_per_owner) {
	int owned = 0;
	for (uint32_t i = 0; i < anchors.size(); i++) {
		if (anchors[i].owner_id == p_owner_id) {
			owned++;
		}
	}
	if (p_max_per_owner > 0 && owned >= p_max_per_owner) {
		return 0;
	}
	ChunkAnchor a;
	a.id = next_id++;
	a.planet_id = p_planet_id;
	a.chunk = p_chunk;
	a.radius_chunks = CLAMP(p_radius_chunks, 0, 4);
	a.owner_id = p_owner_id;
	anchors.push_back(a);
	return a.id;
}

bool AstraVirtualSimServer::unregister_chunk_anchor(uint64_t p_anchor_id) {
	for (uint32_t i = 0; i < anchors.size(); i++) {
		if (anchors[i].id == p_anchor_id) {
			anchors.remove_at_unordered(i);
			return true;
		}
	}
	return false;
}

TypedArray<Vector3i> AstraVirtualSimServer::get_anchored_chunks(int64_t p_planet_id) const {
	TypedArray<Vector3i> out;
	for (uint32_t i = 0; i < anchors.size(); i++) {
		const ChunkAnchor &a = anchors[i];
		if (a.planet_id != p_planet_id) {
			continue;
		}
		int r = a.radius_chunks;
		for (int dx = -r; dx <= r; dx++) {
			for (int dy = -r; dy <= r; dy++) {
				for (int dz = -r; dz <= r; dz++) {
					Vector3i c(a.chunk.x + dx, a.chunk.y + dy, a.chunk.z + dz);
					bool dup = false;
					for (int j = 0; j < out.size(); j++) {
						if ((Vector3i)out[j] == c) {
							dup = true;
							break;
						}
					}
					if (!dup) {
						out.push_back(c);
					}
				}
			}
		}
	}
	return out;
}

void AstraVirtualSimServer::clear_all() {
	nodes.clear();
	links.clear();
	anchors.clear();
}

void AstraVirtualSimServer::_bind_methods() {
	BIND_ENUM_CONSTANT(KIND_PRODUCER);
	BIND_ENUM_CONSTANT(KIND_CONSUMER);
	BIND_ENUM_CONSTANT(KIND_STORAGE);

	ClassDB::bind_method(D_METHOD("evaluate_crop_catchup", "stage", "max_stage", "progress_sec", "seconds_per_stage", "elapsed_sec", "water_available", "water_per_sec"),
			&AstraVirtualSimServer::evaluate_crop_catchup, DEFVAL(1e9), DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("evaluate_processor_catchup", "input_count", "output_count", "output_cap", "fuel_sec", "craft_time_sec", "elapsed_sec"),
			&AstraVirtualSimServer::evaluate_processor_catchup);
	ClassDB::bind_method(D_METHOD("evaluate_power_catchup", "stored_energy", "capacity", "net_watts", "elapsed_sec"),
			&AstraVirtualSimServer::evaluate_power_catchup);

	ClassDB::bind_method(D_METHOD("register_virtual_node", "planet_id", "chunk", "kind", "rate_per_sec", "capacity", "initial_amount"),
			&AstraVirtualSimServer::register_virtual_node, DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("unregister_virtual_node", "id"), &AstraVirtualSimServer::unregister_virtual_node);
	ClassDB::bind_method(D_METHOD("link_virtual_nodes", "from_id", "to_id", "transfer_rate_per_sec"), &AstraVirtualSimServer::link_virtual_nodes);
	ClassDB::bind_method(D_METHOD("unlink_virtual_nodes", "from_id", "to_id"), &AstraVirtualSimServer::unlink_virtual_nodes);
	ClassDB::bind_method(D_METHOD("step_virtual", "delta"), &AstraVirtualSimServer::step_virtual);
	ClassDB::bind_method(D_METHOD("get_virtual_node_state", "id"), &AstraVirtualSimServer::get_virtual_node_state);

	ClassDB::bind_method(D_METHOD("register_chunk_anchor", "planet_id", "chunk", "radius_chunks", "owner_id", "max_per_owner"),
			&AstraVirtualSimServer::register_chunk_anchor, DEFVAL(4));
	ClassDB::bind_method(D_METHOD("unregister_chunk_anchor", "anchor_id"), &AstraVirtualSimServer::unregister_chunk_anchor);
	ClassDB::bind_method(D_METHOD("get_anchored_chunks", "planet_id"), &AstraVirtualSimServer::get_anchored_chunks);
	ClassDB::bind_method(D_METHOD("clear_all"), &AstraVirtualSimServer::clear_all);
}
