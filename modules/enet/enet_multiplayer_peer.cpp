/**************************************************************************/
/*  enet_multiplayer_peer.cpp                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "enet_multiplayer_peer.h"

#include "core/object/class_db.h"

void ENetMultiplayerPeer::set_target_peer(int p_peer) {
	target_peer = p_peer;
}

int ENetMultiplayerPeer::get_packet_peer() const {
	ERR_FAIL_COND_V_MSG(!_is_active(), 1, "The multiplayer instance isn't currently active.");
	ERR_FAIL_COND_V(incoming_packets.is_empty(), 1);

	return incoming_packets.front()->get().from;
}

MultiplayerPeer::TransferMode ENetMultiplayerPeer::get_packet_mode() const {
	ERR_FAIL_COND_V_MSG(!_is_active(), TRANSFER_MODE_RELIABLE, "The multiplayer instance isn't currently active.");
	ERR_FAIL_COND_V(incoming_packets.is_empty(), TRANSFER_MODE_RELIABLE);
	return incoming_packets.front()->get().transfer_mode;
}

int ENetMultiplayerPeer::get_packet_channel() const {
	ERR_FAIL_COND_V_MSG(!_is_active(), 1, "The multiplayer instance isn't currently active.");
	ERR_FAIL_COND_V(incoming_packets.is_empty(), 1);
	int ch = incoming_packets.front()->get().channel;
	if (ch >= SYSCH_MAX) { // First 2 channels are reserved.
		return ch - SYSCH_MAX + 1;
	}
	return 0;
}

Error ENetMultiplayerPeer::create_server(int p_port, int p_max_clients, int p_max_channels, int p_in_bandwidth, int p_out_bandwidth) {
	ERR_FAIL_COND_V_MSG(_is_active(), ERR_ALREADY_IN_USE, "The multiplayer instance is already active.");
	set_refuse_new_connections(false);
	Ref<ENetConnection> host;
	host.instantiate();
	RETURN_IF_ERROR(host->create_host_bound(bind_ip, p_port, p_max_clients, p_max_channels > 0 ? p_max_channels + SYSCH_MAX : 0, p_in_bandwidth, p_out_bandwidth));

	active_mode = MODE_SERVER;
	unique_id = 1;
	connection_status = CONNECTION_CONNECTED;
	hosts[0] = host;
	if (io_pump_enabled) {
		_start_io_pump();
	}
	return OK;
}

Error ENetMultiplayerPeer::create_client(const String &p_address, int p_port, int p_channel_count, int p_in_bandwidth, int p_out_bandwidth, int p_local_port) {
	ERR_FAIL_COND_V_MSG(_is_active(), ERR_ALREADY_IN_USE, "The multiplayer instance is already active.");
	set_refuse_new_connections(false);
	Ref<ENetConnection> host;
	host.instantiate();
	Error err;
	if (p_local_port) {
		err = host->create_host_bound(bind_ip, p_local_port, 1, 0, p_in_bandwidth, p_out_bandwidth);
	} else {
		err = host->create_host(1, 0, p_in_bandwidth, p_out_bandwidth);
	}
	if (err != OK) {
		return err;
	}

	unique_id = generate_unique_id();

	Ref<ENetPacketPeer> peer = host->connect_to_host(p_address, p_port, p_channel_count > 0 ? p_channel_count + SYSCH_MAX : 0, unique_id);
	if (peer.is_null()) {
		host->destroy();
		ERR_FAIL_V_MSG(ERR_CANT_CREATE, "Couldn't connect to the ENet multiplayer server.");
	}

	// Need to wait for CONNECT event.
	connection_status = CONNECTION_CONNECTING;
	active_mode = MODE_CLIENT;
	peers[1] = peer;
	hosts[0] = host;
	if (io_pump_enabled) {
		_start_io_pump();
	}

	return OK;
}

Error ENetMultiplayerPeer::create_mesh(int p_id) {
	ERR_FAIL_COND_V_MSG(p_id <= 0, ERR_INVALID_PARAMETER, "The unique ID must be greater then 0");
	ERR_FAIL_COND_V_MSG(_is_active(), ERR_ALREADY_IN_USE, "The multiplayer instance is already active.");
	active_mode = MODE_MESH;
	unique_id = p_id;
	connection_status = CONNECTION_CONNECTED;
	return OK;
}

Error ENetMultiplayerPeer::add_mesh_peer(int p_id, Ref<ENetConnection> p_host) {
	ERR_FAIL_COND_V(p_host.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(active_mode != MODE_MESH, ERR_UNCONFIGURED, "The multiplayer instance is not configured as a mesh. Call 'create_mesh' first.");
	List<Ref<ENetPacketPeer>> host_peers;
	p_host->get_peers(host_peers);
	ERR_FAIL_COND_V_MSG(host_peers.size() != 1 || host_peers.front()->get()->get_state() != ENetPacketPeer::STATE_CONNECTED, ERR_INVALID_PARAMETER, "The provided host must have exactly one peer in the connected state.");
	hosts[p_id] = p_host;
	peers[p_id] = host_peers.front()->get();
	emit_signal(SNAME("peer_connected"), p_id);
	return OK;
}

void ENetMultiplayerPeer::_store_packet(int32_t p_source, ENetConnection::Event &p_event) {
	Packet packet;
	packet.packet = p_event.packet;
	packet.channel = p_event.channel_id;
	packet.from = p_source;
	if (p_event.packet->flags & ENET_PACKET_FLAG_RELIABLE) {
		packet.transfer_mode = TRANSFER_MODE_RELIABLE;
	} else if (p_event.packet->flags & ENET_PACKET_FLAG_UNSEQUENCED) {
		packet.transfer_mode = TRANSFER_MODE_UNRELIABLE;
	} else {
		packet.transfer_mode = TRANSFER_MODE_UNRELIABLE_ORDERED;
	}
	packet.packet->referenceCount++;
	incoming_packets.push_back(packet);
}

void ENetMultiplayerPeer::_disconnect_inactive_peers() {
	HashSet<int> to_drop;
	for (const KeyValue<int, Ref<ENetPacketPeer>> &E : peers) {
		if (E.value->is_active()) {
			continue;
		}
		to_drop.insert(E.key);
	}
	for (const int &P : to_drop) {
		peers.erase(P);
		if (hosts.has(P)) {
			hosts.erase(P);
		}
		ERR_CONTINUE(active_mode == MODE_CLIENT && P != TARGET_PEER_SERVER);
		emit_signal(SNAME("peer_disconnected"), P);
	}
}

void ENetMultiplayerPeer::poll() {
	ERR_FAIL_COND_MSG(!_is_active(), "The multiplayer instance isn't currently active.");

	_pop_current_packet();

	if (io_pump_running) {
		_drain_inbound_queue();
		return;
	}
	if (!io_inbound_queue.empty()) {
		_drain_inbound_queue();
		if (!_is_active()) {
			return;
		}
	}

	_disconnect_inactive_peers();

	switch (active_mode) {
		case MODE_CLIENT: {
			if (!peers.has(1)) {
				close();
				return;
			}
			ENetConnection::Event event;
			ENetConnection::EventType ret = hosts[0]->service(0, event);
			do {
				if (ret == ENetConnection::EVENT_CONNECT) {
					connection_status = CONNECTION_CONNECTED;
					emit_signal(SNAME("peer_connected"), 1);
				} else if (ret == ENetConnection::EVENT_DISCONNECT) {
					if (connection_status == CONNECTION_CONNECTED) {
						// Client just disconnected from server.
						emit_signal(SNAME("peer_disconnected"), 1);
					}
					close();
				} else if (ret == ENetConnection::EVENT_RECEIVE) {
					_store_packet(1, event);
				} else if (ret != ENetConnection::EVENT_NONE) {
					close(); // Error.
				}
			} while (hosts.has(0) && hosts[0]->check_events(ret, event) > 0);
		} break;
		case MODE_SERVER: {
			ENetConnection::Event event;
			ENetConnection::EventType ret = hosts[0]->service(0, event);
			do {
				if (ret == ENetConnection::EVENT_CONNECT) {
					if (is_refusing_new_connections()) {
						event.peer->reset();
						continue;
					}
					// Client joined with invalid ID, probably trying to exploit us.
					if (event.data < 2 || peers.has((int)event.data)) {
						event.peer->reset();
						continue;
					}
					int id = event.data;
					event.peer->set_meta(SNAME("_net_id"), id);
					peers[id] = event.peer;
					emit_signal(SNAME("peer_connected"), id);
				} else if (ret == ENetConnection::EVENT_DISCONNECT) {
					if (!event.peer->has_meta(SNAME("_net_id"))) {
						// Never fully connected.
						continue;
					}
					int id = event.peer->get_meta(SNAME("_net_id"));
					if (!peers.has(id)) {
						// Never fully connected.
						continue;
					}
					emit_signal(SNAME("peer_disconnected"), id);
					peers.erase(id);
				} else if (ret == ENetConnection::EVENT_RECEIVE) {
					if (!event.peer->has_meta(SNAME("_net_id"))) {
						_destroy_unused(event.packet);
						continue;
					}
					int32_t source = event.peer->get_meta(SNAME("_net_id"));
					_store_packet(source, event);
				} else if (ret != ENetConnection::EVENT_NONE) {
					close(); // Error
				}
			} while (hosts.has(0) && hosts[0]->check_events(ret, event) > 0);
		} break;
		case MODE_MESH: {
			HashSet<int> to_drop;
			for (KeyValue<int, Ref<ENetConnection>> &E : hosts) {
				ENetConnection::Event event;
				ENetConnection::EventType ret = E.value->service(0, event);
				do {
					if (ret == ENetConnection::EVENT_CONNECT) {
						event.peer->reset();
					} else if (ret == ENetConnection::EVENT_RECEIVE) {
						_store_packet(E.key, event);
					} else if (ret == ENetConnection::EVENT_NONE) {
						break; // Keep polling the others.
					} else {
						to_drop.insert(E.key); // Error or disconnect.
						break; // Keep polling the others.
					}
				} while (E.value->check_events(ret, event) > 0);
			}
			for (const int &P : to_drop) {
				if (peers.has(P)) {
					emit_signal(SNAME("peer_disconnected"), P);
					peers.erase(P);
				}
				hosts.erase(P);
			}
		} break;
		default:
			return;
	}
}

bool ENetMultiplayerPeer::is_server() const {
	return active_mode == MODE_SERVER;
}

bool ENetMultiplayerPeer::is_server_relay_supported() const {
	return active_mode == MODE_SERVER || active_mode == MODE_CLIENT;
}

void ENetMultiplayerPeer::disconnect_peer(int p_peer, bool p_force) {
	if (io_pump_running) {
		ERR_FAIL_COND(!_is_active() || !pump_connected_peers.has(p_peer));
		{
			MutexLock lock(io_pump_mutex);
			if (io_outbound_queue.size() < IO_PUMP_MAX_OUTBOUND) {
				PumpSendCmd cmd;
				cmd.type = p_force ? PumpSendCmd::CMD_DISCONNECT_FORCE : PumpSendCmd::CMD_DISCONNECT;
				cmd.target_peer = p_peer;
				io_outbound_queue.push_back(std::move(cmd));
				io_outbound_pending.store(true, std::memory_order_seq_cst);
			} else {
				io_outbound_dropped++;
			}
		}
		if (io_pump_sleeping.load(std::memory_order_seq_cst) && hosts.has(0)) {
			hosts[0]->wake();
		}
		if (p_force) {
			pump_connected_peers.erase(p_peer);
			if (active_mode == MODE_CLIENT) {
				close();
			}
		}
		return;
	}

	ERR_FAIL_COND(!_is_active() || !peers.has(p_peer));
	peers[p_peer]->peer_disconnect(0); // Will be removed during next poll.
	if (active_mode == MODE_CLIENT || active_mode == MODE_SERVER) {
		hosts[0]->flush();
	} else {
		ERR_FAIL_COND(!hosts.has(p_peer));
		hosts[p_peer]->flush();
	}
	if (p_force) {
		peers.erase(p_peer);
		if (hosts.has(p_peer)) {
			hosts.erase(p_peer);
		}
		if (active_mode == MODE_CLIENT) {
			hosts.clear(); // Avoid flushing again.
			close();
		}
	}
}

void ENetMultiplayerPeer::close() {
	if (!_is_active()) {
		return;
	}

	_stop_io_pump();
	{
		MutexLock lock(io_pump_mutex);
		io_outbound_queue.clear();
		io_inbound_queue.clear();
	}

	_pop_current_packet();

	for (KeyValue<int, Ref<ENetPacketPeer>> &E : peers) {
		if (E.value.is_valid() && E.value->get_state() == ENetPacketPeer::STATE_CONNECTED) {
			E.value->peer_disconnect_now(0);
		}
	}
	for (KeyValue<int, Ref<ENetConnection>> &E : hosts) {
		E.value->flush();
		E.value->destroy();
	}

	active_mode = MODE_NONE;
	incoming_packets.clear();
	peers.clear();
	hosts.clear();
	unique_id = 0;
	connection_status = CONNECTION_DISCONNECTED;
	set_refuse_new_connections(false);
}

int ENetMultiplayerPeer::get_available_packet_count() const {
	return incoming_packets.size();
}

Error ENetMultiplayerPeer::get_packet(const uint8_t **r_buffer, int &r_buffer_size) {
	ERR_FAIL_COND_V_MSG(incoming_packets.is_empty(), ERR_UNAVAILABLE, "No incoming packets available.");

	_pop_current_packet();

	current_packet = incoming_packets.front()->get();
	incoming_packets.pop_front();

	if (current_packet.packet) {
		*r_buffer = (const uint8_t *)(current_packet.packet->data);
		r_buffer_size = current_packet.packet->dataLength;
	} else {
		*r_buffer = current_packet.data.ptr();
		r_buffer_size = current_packet.data.size();
	}

	return OK;
}

Error ENetMultiplayerPeer::put_packet(const uint8_t *p_buffer, int p_buffer_size) {
	ERR_FAIL_COND_V_MSG(!_is_active(), ERR_UNCONFIGURED, "The multiplayer instance isn't currently active.");
	ERR_FAIL_COND_V_MSG(connection_status != CONNECTION_CONNECTED, ERR_UNCONFIGURED, "The multiplayer instance isn't currently connected to any server or client.");
	if (io_pump_running) {
		ERR_FAIL_COND_V_MSG(target_peer != 0 && !pump_connected_peers.has(Math::abs(target_peer)), ERR_INVALID_PARAMETER, vformat("Invalid target peer: %d", target_peer));
		ERR_FAIL_COND_V(active_mode == MODE_CLIENT && !pump_connected_peers.has(1), ERR_BUG);
	} else {
		ERR_FAIL_COND_V_MSG(target_peer != 0 && !peers.has(Math::abs(target_peer)), ERR_INVALID_PARAMETER, vformat("Invalid target peer: %d", target_peer));
		ERR_FAIL_COND_V(active_mode == MODE_CLIENT && !peers.has(1), ERR_BUG);
	}

	int packet_flags = 0;
	int channel = SYSCH_RELIABLE;
	int tr_channel = get_transfer_channel();
	switch (get_transfer_mode()) {
		case TRANSFER_MODE_UNRELIABLE: {
			packet_flags = ENET_PACKET_FLAG_UNSEQUENCED | ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT;
			channel = SYSCH_UNRELIABLE;
		} break;
		case TRANSFER_MODE_UNRELIABLE_ORDERED: {
			packet_flags = ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT;
			channel = SYSCH_UNRELIABLE;
		} break;
		case TRANSFER_MODE_RELIABLE: {
			packet_flags = ENET_PACKET_FLAG_RELIABLE;
			channel = SYSCH_RELIABLE;
		} break;
	}
	if (tr_channel > 0) {
		channel = SYSCH_MAX + tr_channel - 1;
	}

#ifdef DEBUG_ENABLED
	if ((packet_flags & ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT) && p_buffer_size > ENET_HOST_DEFAULT_MTU) {
		WARN_PRINT_ONCE(vformat("Sending %d bytes unreliably which is above the MTU (%d), this will result in higher packet loss", p_buffer_size, ENET_HOST_DEFAULT_MTU));
	}
#endif

	if (io_pump_running) {
		PumpSendCmd cmd;
		cmd.type = PumpSendCmd::CMD_SEND;
		cmd.target_peer = target_peer;
		cmd.channel = channel;
		cmd.flags = packet_flags;
		if (p_buffer_size > 0) {
			cmd.data.resize(p_buffer_size);
			memcpy(cmd.data.ptr(), p_buffer, p_buffer_size);
		}
		{
			MutexLock lock(io_pump_mutex);
			if (io_outbound_queue.size() >= IO_PUMP_MAX_OUTBOUND) {
				io_outbound_dropped++;
				return ERR_BUSY;
			}
			io_outbound_queue.push_back(std::move(cmd));
			io_outbound_pending.store(true, std::memory_order_seq_cst);
		}
		if (io_pump_sleeping.load(std::memory_order_seq_cst) && hosts.has(0)) {
			hosts[0]->wake();
		}
		return OK;
	}

	ENetPacket *packet = enet_packet_create(nullptr, p_buffer_size, packet_flags);
	memcpy(&packet->data[0], p_buffer, p_buffer_size);

	if (is_server()) {
		if (target_peer == 0) {
			hosts[0]->broadcast(channel, packet);

		} else if (target_peer < 0) {
			// Send to all but one and make copies for sending.
			int exclude = -target_peer;
			for (KeyValue<int, Ref<ENetPacketPeer>> &E : peers) {
				if (E.key == exclude) {
					continue;
				}
				E.value->send(channel, packet);
			}
			_destroy_unused(packet);
		} else {
			peers[target_peer]->send(channel, packet);
		}
		ERR_FAIL_COND_V(!hosts.has(0), ERR_BUG);
		hosts[0]->flush();

	} else if (active_mode == MODE_CLIENT) {
		peers[1]->send(channel, packet); // Send to server for broadcast.
		ERR_FAIL_COND_V(!hosts.has(0), ERR_BUG);
		hosts[0]->flush();

	} else {
		if (target_peer <= 0) {
			int exclude = Math::abs(target_peer);
			for (KeyValue<int, Ref<ENetPacketPeer>> &E : peers) {
				if (E.key == exclude) {
					continue;
				}
				E.value->send(channel, packet);
				ERR_CONTINUE(!hosts.has(E.key));
				hosts[E.key]->flush();
			}
			_destroy_unused(packet);
		} else {
			peers[target_peer]->send(channel, packet);
			ERR_FAIL_COND_V(!hosts.has(target_peer), ERR_BUG);
			hosts[target_peer]->flush();
		}
	}

	return OK;
}

int ENetMultiplayerPeer::get_max_packet_size() const {
	return 1 << 24; // Anything is good
}

void ENetMultiplayerPeer::_pop_current_packet() {
	if (current_packet.packet) {
		current_packet.packet->referenceCount--;
		_destroy_unused(current_packet.packet);
		current_packet.packet = nullptr;
	}
	current_packet.data.clear();
	current_packet.from = 0;
	current_packet.channel = -1;
}

MultiplayerPeer::ConnectionStatus ENetMultiplayerPeer::get_connection_status() const {
	return connection_status;
}

int ENetMultiplayerPeer::get_unique_id() const {
	ERR_FAIL_COND_V_MSG(!_is_active(), 0, "The multiplayer instance isn't currently active.");
	return unique_id;
}

void ENetMultiplayerPeer::set_refuse_new_connections(bool p_enabled) {
	io_refuse_new_connections.store(p_enabled);
#ifdef GODOT_ENET
	if (_is_active() && !io_pump_running) {
		for (KeyValue<int, Ref<ENetConnection>> &E : hosts) {
			E.value->refuse_new_connections(p_enabled);
		}
	}
#endif
	MultiplayerPeer::set_refuse_new_connections(p_enabled);
}

Ref<ENetConnection> ENetMultiplayerPeer::get_host() const {
	ERR_FAIL_COND_V(!_is_active(), nullptr);
	ERR_FAIL_COND_V(active_mode == MODE_MESH, nullptr);
	ERR_FAIL_COND_V_MSG(io_pump_running, nullptr, "Cannot access ENetConnection directly while I/O pump is running.");
	return hosts[0];
}

Ref<ENetPacketPeer> ENetMultiplayerPeer::get_peer(int p_id) const {
	ERR_FAIL_COND_V(!_is_active(), nullptr);
	ERR_FAIL_COND_V_MSG(io_pump_running, nullptr, "Cannot access ENetPacketPeer directly while I/O pump is running.");
	ERR_FAIL_COND_V(!peers.has(p_id), nullptr);
	ERR_FAIL_COND_V(active_mode == MODE_CLIENT && p_id != 1, nullptr);
	return peers[p_id];
}

void ENetMultiplayerPeer::_destroy_unused(ENetPacket *p_packet) {
	if (p_packet->referenceCount == 0) {
		enet_packet_destroy(p_packet);
	}
}

void ENetMultiplayerPeer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("create_server", "port", "max_clients", "max_channels", "in_bandwidth", "out_bandwidth"), &ENetMultiplayerPeer::create_server, DEFVAL(32), DEFVAL(0), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("create_client", "address", "port", "channel_count", "in_bandwidth", "out_bandwidth", "local_port"), &ENetMultiplayerPeer::create_client, DEFVAL(0), DEFVAL(0), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("create_mesh", "unique_id"), &ENetMultiplayerPeer::create_mesh);
	ClassDB::bind_method(D_METHOD("add_mesh_peer", "peer_id", "host"), &ENetMultiplayerPeer::add_mesh_peer);
	ClassDB::bind_method(D_METHOD("set_bind_ip", "ip"), &ENetMultiplayerPeer::set_bind_ip);
	ClassDB::bind_method(D_METHOD("set_io_pump_enabled", "enabled", "hz"), &ENetMultiplayerPeer::set_io_pump_enabled, DEFVAL(240));
	ClassDB::bind_method(D_METHOD("is_io_pump_enabled"), &ENetMultiplayerPeer::is_io_pump_enabled);
	ClassDB::bind_method(D_METHOD("get_io_pump_stats"), &ENetMultiplayerPeer::get_io_pump_stats);

	ClassDB::bind_method(D_METHOD("get_host"), &ENetMultiplayerPeer::get_host);
	ClassDB::bind_method(D_METHOD("get_peer", "id"), &ENetMultiplayerPeer::get_peer);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "host", PROPERTY_HINT_RESOURCE_TYPE, ENetConnection::get_class_static(), PROPERTY_USAGE_NONE), "", "get_host");
}

ENetMultiplayerPeer::ENetMultiplayerPeer() {
	bind_ip = IPAddress("*");
}

ENetMultiplayerPeer::~ENetMultiplayerPeer() {
	if (_is_active()) {
		close();
	} else {
		_stop_io_pump();
	}
}

// Sets IP for ENet to bind when using create_server or create_client
// if no IP is set, then ENet bind to ENET_HOST_ANY
void ENetMultiplayerPeer::set_bind_ip(const IPAddress &p_ip) {
	ERR_FAIL_COND_MSG(!p_ip.is_valid() && !p_ip.is_wildcard(), vformat("Invalid bind IP address: %s", String(p_ip)));

	bind_ip = p_ip;
}

void ENetMultiplayerPeer::set_io_pump_enabled(bool p_enabled, int p_hz) {
	io_pump_hz = CLAMP(p_hz, 60, 500);
	io_pump_enabled = p_enabled;
	if (!_is_active() || active_mode == MODE_MESH) {
		return;
	}
	if (p_enabled && !io_pump_running) {
		_start_io_pump();
	} else if (!p_enabled && io_pump_running) {
		_stop_io_pump();
	}
}

bool ENetMultiplayerPeer::is_io_pump_enabled() const {
	return io_pump_enabled;
}

Dictionary ENetMultiplayerPeer::get_io_pump_stats() const {
	Dictionary stats;
	MutexLock lock(io_pump_mutex);
	stats["enabled"] = io_pump_enabled;
	stats["running"] = io_pump_running;
	stats["hz"] = io_pump_hz;
	stats["outbound_queued"] = (uint64_t)io_outbound_queue.size();
	stats["inbound_queued"] = (uint64_t)io_inbound_queue.size();
	stats["outbound_dropped"] = io_outbound_dropped;
	stats["inbound_dropped"] = io_inbound_dropped;
	return stats;
}

void ENetMultiplayerPeer::_start_io_pump() {
	if (!_is_active() || active_mode == MODE_MESH || io_pump_running || !hosts.has(0)) {
		return;
	}
	pump_peers.clear();
	pump_connected_peers.clear();
	for (const KeyValue<int, Ref<ENetPacketPeer>> &E : peers) {
		pump_peers[E.key] = E.value;
		pump_connected_peers.insert(E.key);
	}
	peers.clear();

	hosts[0]->enable_wakeup();
	io_pump_stop.store(false, std::memory_order_seq_cst);
	io_pump_sleeping.store(false, std::memory_order_seq_cst);
	io_outbound_pending.store(!io_outbound_queue.empty(), std::memory_order_seq_cst);
	io_pump_running = true;
	io_pump_thread.start(_io_pump_thread_func, this);
}

void ENetMultiplayerPeer::_stop_io_pump() {
	if (!io_pump_running) {
		return;
	}
	io_pump_stop.store(true, std::memory_order_seq_cst);
	if (hosts.has(0)) {
		hosts[0]->wake();
	}
	io_pump_thread.wait_to_finish();
	io_pump_running = false;
	io_pump_sleeping.store(false, std::memory_order_seq_cst);
	io_outbound_pending.store(false, std::memory_order_seq_cst);

	for (const KeyValue<int, Ref<ENetPacketPeer>> &E : pump_peers) {
		peers[E.key] = E.value;
	}
	pump_peers.clear();
	pump_connected_peers.clear();
}

void ENetMultiplayerPeer::_io_pump_thread_func(void *p_userdata) {
	ENetMultiplayerPeer *self = static_cast<ENetMultiplayerPeer *>(p_userdata);
	self->_io_pump_loop();
}

bool ENetMultiplayerPeer::_io_pump_push_inbound(PumpRecvEvent &&p_event) {
	MutexLock lock(io_pump_mutex);
	// Lifecycle events (CONNECT, DISCONNECT, ERROR) are never dropped so main-thread
	// peer state never desyncs from the pump thread.
	if (p_event.type == PumpRecvEvent::EVENT_RECEIVE && io_inbound_queue.size() >= IO_PUMP_MAX_INBOUND) {
		io_inbound_dropped++;
		return false;
	}
	io_inbound_queue.push_back(std::move(p_event));
	return true;
}

void ENetMultiplayerPeer::_io_pump_drain_outbound(const Ref<ENetConnection> &p_host) {
	std::deque<PumpSendCmd> local_cmds;
	{
		MutexLock lock(io_pump_mutex);
		io_outbound_pending.store(false, std::memory_order_seq_cst);
		if (io_outbound_queue.empty()) {
			return;
		}
		local_cmds.swap(io_outbound_queue);
	}

	bool any_sent = false;
	for (const PumpSendCmd &cmd : local_cmds) {
		if (cmd.type == PumpSendCmd::CMD_DISCONNECT || cmd.type == PumpSendCmd::CMD_DISCONNECT_FORCE) {
			if (pump_peers.has(cmd.target_peer)) {
				Ref<ENetPacketPeer> peer = pump_peers[cmd.target_peer];
				if (cmd.type == PumpSendCmd::CMD_DISCONNECT_FORCE) {
					peer->peer_disconnect_now(0);
					pump_peers.erase(cmd.target_peer);
				} else {
					peer->peer_disconnect(0);
				}
				any_sent = true;
			}
			continue;
		}

		ENetPacket *packet = enet_packet_create(cmd.data.ptr(), cmd.data.size(), cmd.flags);
		if (!packet) {
			continue;
		}

		if (active_mode == MODE_SERVER) {
			if (cmd.target_peer == 0) {
				p_host->broadcast(cmd.channel, packet);
			} else if (cmd.target_peer < 0) {
				int exclude = -cmd.target_peer;
				for (KeyValue<int, Ref<ENetPacketPeer>> &E : pump_peers) {
					if (E.key == exclude) {
						continue;
					}
					E.value->send(cmd.channel, packet);
				}
				_destroy_unused(packet);
			} else if (pump_peers.has(cmd.target_peer)) {
				pump_peers[cmd.target_peer]->send(cmd.channel, packet);
			} else {
				_destroy_unused(packet);
			}
		} else if (active_mode == MODE_CLIENT) {
			if (pump_peers.has(1)) {
				pump_peers[1]->send(cmd.channel, packet);
			} else {
				_destroy_unused(packet);
			}
		} else {
			_destroy_unused(packet);
		}
		any_sent = true;
	}

	if (any_sent) {
		p_host->flush();
	}
}

void ENetMultiplayerPeer::_io_pump_loop() {
	Ref<ENetConnection> host = hosts[0];
	const int tick_ms = CLAMP(1000 / io_pump_hz, 1, 4);
	bool last_refuse = io_refuse_new_connections.load();
	bool done = false;

	while (!done && !io_pump_stop.load()) {
#ifdef GODOT_ENET
		bool cur_refuse = io_refuse_new_connections.load();
		if (cur_refuse != last_refuse) {
			last_refuse = cur_refuse;
			host->refuse_new_connections(cur_refuse);
		}
#endif

		_io_pump_drain_outbound(host);

		// Check for peers disconnected without an EVENT_DISCONNECT (matching _disconnect_inactive_peers).
		{
			LocalVector<int> to_drop;
			for (const KeyValue<int, Ref<ENetPacketPeer>> &E : pump_peers) {
				if (!E.value->is_active()) {
					to_drop.push_back(E.key);
				}
			}
			for (int peer_id : to_drop) {
				pump_peers.erase(peer_id);
				if (!(active_mode == MODE_CLIENT && peer_id != TARGET_PEER_SERVER)) {
					PumpRecvEvent ev;
					ev.type = PumpRecvEvent::EVENT_DISCONNECT;
					ev.peer_id = peer_id;
					_io_pump_push_inbound(std::move(ev));
				}
			}
		}

		io_pump_sleeping.store(true, std::memory_order_seq_cst);
		int wait_ms = tick_ms;
		if (io_pump_stop.load(std::memory_order_seq_cst) || io_outbound_pending.load(std::memory_order_seq_cst)) {
			wait_ms = 0;
			io_pump_sleeping.store(false, std::memory_order_seq_cst);
		}
		ENetConnection::Event event;
		ENetConnection::EventType ret = host->service(wait_ms, event);
		io_pump_sleeping.store(false, std::memory_order_seq_cst);
		do {
			if (ret == ENetConnection::EVENT_CONNECT) {
				if (active_mode == MODE_CLIENT) {
					PumpRecvEvent ev;
					ev.type = PumpRecvEvent::EVENT_CONNECT;
					ev.peer_id = 1;
					_io_pump_push_inbound(std::move(ev));
				} else if (active_mode == MODE_SERVER) {
					if (io_refuse_new_connections.load()) {
						event.peer->reset();
					} else if (event.data < 2 || pump_peers.has((int)event.data)) {
						event.peer->reset();
					} else {
						int id = event.data;
						event.peer->set_meta(SNAME("_net_id"), id);
						pump_peers[id] = event.peer;
						PumpRecvEvent ev;
						ev.type = PumpRecvEvent::EVENT_CONNECT;
						ev.peer_id = id;
						_io_pump_push_inbound(std::move(ev));
					}
				}
			} else if (ret == ENetConnection::EVENT_DISCONNECT) {
				if (active_mode == MODE_CLIENT) {
					PumpRecvEvent ev;
					ev.type = PumpRecvEvent::EVENT_DISCONNECT;
					ev.peer_id = 1;
					_io_pump_push_inbound(std::move(ev));
					done = true;
					break;
				} else if (active_mode == MODE_SERVER) {
					if (event.peer->has_meta(SNAME("_net_id"))) {
						int id = event.peer->get_meta(SNAME("_net_id"));
						if (pump_peers.has(id)) {
							pump_peers.erase(id);
							PumpRecvEvent ev;
							ev.type = PumpRecvEvent::EVENT_DISCONNECT;
							ev.peer_id = id;
							_io_pump_push_inbound(std::move(ev));
						}
					}
				}
			} else if (ret == ENetConnection::EVENT_RECEIVE) {
				if (active_mode == MODE_SERVER && !event.peer->has_meta(SNAME("_net_id"))) {
					_destroy_unused(event.packet);
				} else {
					int32_t source = (active_mode == MODE_CLIENT) ? 1 : (int32_t)event.peer->get_meta(SNAME("_net_id"));
					if (active_mode == MODE_SERVER && !pump_peers.has(source)) {
						_destroy_unused(event.packet);
					} else {
						PumpRecvEvent ev;
						ev.type = PumpRecvEvent::EVENT_RECEIVE;
						ev.peer_id = source;
						ev.channel = event.channel_id;
						if (event.packet->flags & ENET_PACKET_FLAG_RELIABLE) {
							ev.transfer_mode = TRANSFER_MODE_RELIABLE;
						} else if (event.packet->flags & ENET_PACKET_FLAG_UNSEQUENCED) {
							ev.transfer_mode = TRANSFER_MODE_UNRELIABLE;
						} else {
							ev.transfer_mode = TRANSFER_MODE_UNRELIABLE_ORDERED;
						}
						const bool is_reliable = (ev.transfer_mode == TRANSFER_MODE_RELIABLE);
						if (event.packet->dataLength > 0) {
							ev.data.resize(event.packet->dataLength);
							memcpy(ev.data.ptr(), event.packet->data, event.packet->dataLength);
						}
						_destroy_unused(event.packet);
						if (!_io_pump_push_inbound(std::move(ev)) && is_reliable) {
							// Never silently drop reliable data: disconnect the overflowing peer immediately.
							if (active_mode == MODE_CLIENT) {
								if (pump_peers.has(1)) {
									pump_peers[1]->peer_disconnect_now(0);
									pump_peers.erase(1);
								}
								host->flush();
								PumpRecvEvent disc;
								disc.type = PumpRecvEvent::EVENT_DISCONNECT;
								disc.peer_id = 1;
								_io_pump_push_inbound(std::move(disc));
								done = true;
								break;
							} else if (active_mode == MODE_SERVER) {
								event.peer->peer_disconnect_now(0);
								pump_peers.erase(source);
								host->flush();
								PumpRecvEvent disc;
								disc.type = PumpRecvEvent::EVENT_DISCONNECT;
								disc.peer_id = source;
								_io_pump_push_inbound(std::move(disc));
							}
						}
					}
				}
			} else if (ret != ENetConnection::EVENT_NONE) {
				PumpRecvEvent ev;
				ev.type = PumpRecvEvent::EVENT_ERROR;
				_io_pump_push_inbound(std::move(ev));
				done = true;
				break;
			}
			event = ENetConnection::Event();
		} while (!done && !io_pump_stop.load() && host->check_events(ret, event) > 0);

		if (done) {
			break;
		}
		_io_pump_drain_outbound(host);
	}
}

void ENetMultiplayerPeer::_drain_inbound_queue() {
	std::deque<PumpRecvEvent> local_events;
	{
		MutexLock lock(io_pump_mutex);
		if (io_inbound_queue.empty()) {
			return;
		}
		local_events.swap(io_inbound_queue);
	}

	for (PumpRecvEvent &ev : local_events) {
		if (!_is_active()) {
			break;
		}
		switch (ev.type) {
			case PumpRecvEvent::EVENT_CONNECT: {
				if (active_mode == MODE_CLIENT) {
					connection_status = CONNECTION_CONNECTED;
					emit_signal(SNAME("peer_connected"), 1);
				} else if (active_mode == MODE_SERVER) {
					pump_connected_peers.insert(ev.peer_id);
					emit_signal(SNAME("peer_connected"), ev.peer_id);
				}
			} break;
			case PumpRecvEvent::EVENT_DISCONNECT: {
				if (active_mode == MODE_CLIENT) {
					if (connection_status == CONNECTION_CONNECTED) {
						emit_signal(SNAME("peer_disconnected"), 1);
					}
					close();
					return;
				} else if (active_mode == MODE_SERVER) {
					if (pump_connected_peers.has(ev.peer_id)) {
						pump_connected_peers.erase(ev.peer_id);
						emit_signal(SNAME("peer_disconnected"), ev.peer_id);
					}
				}
			} break;
			case PumpRecvEvent::EVENT_RECEIVE: {
				Packet packet;
				packet.packet = nullptr;
				packet.data = std::move(ev.data);
				packet.channel = ev.channel;
				packet.from = ev.peer_id;
				packet.transfer_mode = ev.transfer_mode;
				incoming_packets.push_back(std::move(packet));
			} break;
			case PumpRecvEvent::EVENT_ERROR: {
				close();
				return;
			} break;
		}
	}
}
