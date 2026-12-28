/**************************************************************************/
/*  enet_multiplayer_peer.h                                               */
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

#pragma once

#include "enet_connection.h"

#include "core/os/mutex.h"
#include "core/os/thread.h"
#include "core/templates/local_vector.h"
#include "scene/main/multiplayer_peer.h"

#include <enet/enet.h>

#include <atomic>
#include <deque>

class ENetMultiplayerPeer : public MultiplayerPeer {
	GDCLASS(ENetMultiplayerPeer, MultiplayerPeer);

private:
	enum {
		SYSMSG_ADD_PEER,
		SYSMSG_REMOVE_PEER
	};

	enum {
		SYSCH_RELIABLE = 0,
		SYSCH_UNRELIABLE = 1,
		SYSCH_MAX = 2
	};

	enum Mode {
		MODE_NONE,
		MODE_SERVER,
		MODE_CLIENT,
		MODE_MESH,
	};

	Mode active_mode = MODE_NONE;

	uint32_t unique_id = 0;

	int target_peer = 0;

	ConnectionStatus connection_status = CONNECTION_DISCONNECTED;

	HashMap<int, Ref<ENetConnection>> hosts;
	HashMap<int, Ref<ENetPacketPeer>> peers;

	struct Packet {
		ENetPacket *packet = nullptr;
		LocalVector<uint8_t> data;
		int from = 0;
		int channel = 0;
		TransferMode transfer_mode = TRANSFER_MODE_RELIABLE;
	};

	List<Packet> incoming_packets;

	Packet current_packet;

	// Opt-in off-thread I/O pump state (off by default).
	static constexpr uint32_t IO_PUMP_MAX_OUTBOUND = 16384;
	static constexpr uint32_t IO_PUMP_MAX_INBOUND = 16384;

	struct PumpSendCmd {
		enum Type {
			CMD_SEND,
			CMD_DISCONNECT,
			CMD_DISCONNECT_FORCE,
		};
		Type type = CMD_SEND;
		int target_peer = 0;
		int channel = 0;
		int flags = 0;
		LocalVector<uint8_t> data;
	};

	struct PumpRecvEvent {
		enum Type {
			EVENT_CONNECT,
			EVENT_DISCONNECT,
			EVENT_RECEIVE,
			EVENT_ERROR,
		};
		Type type = EVENT_RECEIVE;
		int peer_id = 0;
		int channel = 0;
		TransferMode transfer_mode = TRANSFER_MODE_RELIABLE;
		LocalVector<uint8_t> data;
	};

	bool io_pump_enabled = false;
	int io_pump_hz = 240;
	bool io_pump_running = false;
	std::atomic<bool> io_pump_stop{ false };
	std::atomic<bool> io_pump_sleeping{ false };
	std::atomic<bool> io_outbound_pending{ false };
	std::atomic<bool> io_refuse_new_connections{ false };
	Thread io_pump_thread;
	mutable Mutex io_pump_mutex;
	std::deque<PumpSendCmd> io_outbound_queue;
	std::deque<PumpRecvEvent> io_inbound_queue;
	uint64_t io_outbound_dropped = 0;
	uint64_t io_inbound_dropped = 0;
	// Main-thread mirror of connected peer IDs while io_pump_running is true.
	HashSet<int> pump_connected_peers;
	// Pump-thread-owned peer map while io_pump_running is true.
	HashMap<int, Ref<ENetPacketPeer>> pump_peers;

	static void _io_pump_thread_func(void *p_userdata);
	void _io_pump_loop();
	void _io_pump_drain_outbound(const Ref<ENetConnection> &p_host);
	bool _io_pump_push_inbound(PumpRecvEvent &&p_event);
	void _start_io_pump();
	void _stop_io_pump();
	void _drain_inbound_queue();

	void _store_packet(int32_t p_source, ENetConnection::Event &p_event);
	void _pop_current_packet();
	void _disconnect_inactive_peers();
	void _destroy_unused(ENetPacket *p_packet);
	_FORCE_INLINE_ bool _is_active() const { return active_mode != MODE_NONE; }

	IPAddress bind_ip;

protected:
	static void _bind_methods();

public:
	virtual void set_target_peer(int p_peer) override;

	virtual int get_packet_peer() const override;
	virtual TransferMode get_packet_mode() const override;
	virtual int get_packet_channel() const override;

	virtual void poll() override;
	virtual void close() override;
	virtual void disconnect_peer(int p_peer, bool p_force = false) override;

	virtual bool is_server() const override;
	virtual bool is_server_relay_supported() const override;

	// Overridden so we can instrument the DTLSServer when needed.
	virtual void set_refuse_new_connections(bool p_enabled) override;

	virtual ConnectionStatus get_connection_status() const override;

	virtual int get_unique_id() const override;

	virtual int get_max_packet_size() const override;
	virtual int get_available_packet_count() const override;
	virtual Error get_packet(const uint8_t **r_buffer, int &r_buffer_size) override;
	virtual Error put_packet(const uint8_t *p_buffer, int p_buffer_size) override;

	Error create_server(int p_port, int p_max_clients = 32, int p_max_channels = 0, int p_in_bandwidth = 0, int p_out_bandwidth = 0);
	Error create_client(const String &p_address, int p_port, int p_channel_count = 0, int p_in_bandwidth = 0, int p_out_bandwidth = 0, int p_local_port = 0);
	Error create_mesh(int p_id);
	Error add_mesh_peer(int p_id, Ref<ENetConnection> p_host);

	void set_bind_ip(const IPAddress &p_ip);

	void set_io_pump_enabled(bool p_enabled, int p_hz = 240);
	bool is_io_pump_enabled() const;
	Dictionary get_io_pump_stats() const;

	Ref<ENetConnection> get_host() const;
	Ref<ENetPacketPeer> get_peer(int p_id) const;

	ENetMultiplayerPeer();
	~ENetMultiplayerPeer();
};
