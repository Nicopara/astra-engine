/**************************************************************************/
/*  enet_godot.cpp                                                        */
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

/**
 @file  enet_godot.cpp
 @brief ENet Godot specific functions
*/

#include "core/io/dtls_server.h"
#include "core/io/ip.h"
#include "core/io/net_socket.h"
#include "core/io/packet_peer_dtls.h"
#include "core/io/udp_server.h"
#include "core/os/os.h"

#include <atomic>
#include <climits>

#if defined(UNIX_ENABLED) && !defined(UNIX_SOCKET_UNAVAILABLE)
#define ENET_GODOT_POSIX_WAIT 1
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#if defined(__linux__)
#define ENET_GODOT_EVENTFD 1
#include <sys/eventfd.h>
#endif
#endif

#if defined(__linux__) && (!defined(__ANDROID__) || (defined(__ANDROID_API__) && __ANDROID_API__ >= 21))
#define ENET_GODOT_LINUX_MMSG 1
#include <cerrno>
#include <cstdlib>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#endif

// This must be last for windows to compile (tested with MinGW)
#include "enet/enet.h"

/// Abstract ENet interface for UDP/DTLS.
class ENetGodotSocket {
public:
	virtual Error bind(IPAddress p_ip, uint16_t p_port) = 0;
	virtual Error get_socket_address(IPAddress *r_ip, uint16_t *r_port) = 0;
	virtual Error sendto(const uint8_t *p_buffer, int p_len, int &r_sent, IPAddress p_ip, uint16_t p_port) = 0;
	virtual Error recvfrom(uint8_t *p_buffer, int p_len, int &r_read, IPAddress &r_ip, uint16_t &r_port) = 0;
	virtual int send_packet(const uint8_t *p_data, int p_len, const IPAddress &p_ip, uint16_t p_port) {
		int sent = 0;
		Error err = sendto(p_data, p_len, sent, p_ip, p_port);
		if (err != OK) {
			if (err == ERR_BUSY) { // Blocking call
				return 0;
			}
			WARN_PRINT("Sending failed!");
			return -1;
		}
		return sent;
	}
	virtual void begin_tx_batch() {}
	virtual int flush_tx_batch() { return 0; }
	virtual void enable_wakeup() {}
	virtual void wake() {}
	virtual int wait(enet_uint32 *p_condition, enet_uint32 p_timeout) {
		if (p_condition) {
			*p_condition = ENET_SOCKET_WAIT_NONE;
		}
		return 0;
	}
	virtual int set_option(ENetSocketOption p_option, int p_value) = 0;
	virtual void close() = 0;
	virtual void set_refuse_new_connections(bool p_enable) {} /* Only used by dtls server */
	virtual bool can_upgrade() { return false; } /* Only true in ENetUDP */
	virtual void disconnect_peer(ENetPeer *p_peer) {}
	virtual void bind_peer(ENetPeer *p_peer) {}
	virtual ~ENetGodotSocket() {}
};

class ENetDTLSClient;
class ENetDTLSServer;

/// NetSocket interface
class ENetUDP : public ENetGodotSocket {
	friend class ENetDTLSClient;
	friend class ENetDTLSServer;

private:
	Ref<NetSocket> sock;
	IPAddress local_address;
	IP::Type ip_type = IP::TYPE_ANY;
	bool bound = false;

#ifdef ENET_GODOT_POSIX_WAIT
	int wakeup_read_fd = -1;
	std::atomic<int> wakeup_write_fd{ -1 };

	void _close_wakeup() {
		int wfd = wakeup_write_fd.exchange(-1);
#ifdef ENET_GODOT_EVENTFD
		if (wakeup_read_fd >= 0) {
			::close(wakeup_read_fd);
			wakeup_read_fd = -1;
		}
		(void)wfd;
#else
		if (wfd >= 0) {
			::close(wfd);
		}
		if (wakeup_read_fd >= 0) {
			::close(wakeup_read_fd);
			wakeup_read_fd = -1;
		}
#endif
	}

	void _drain_wakeup() {
		if (wakeup_read_fd < 0) {
			return;
		}
#ifdef ENET_GODOT_EVENTFD
		uint64_t val = 0;
		while (::read(wakeup_read_fd, &val, sizeof(val)) > 0) {
		}
#else
		uint8_t buf[64];
		while (::read(wakeup_read_fd, buf, sizeof(buf)) > 0) {
		}
#endif
	}
#endif

#ifdef ENET_GODOT_LINUX_MMSG
	static constexpr int RX_BATCH_SIZE = 32;
	static constexpr int TX_BATCH_SIZE = 32;

	struct RxBatch {
		struct mmsghdr msgs[RX_BATCH_SIZE];
		struct iovec iovs[RX_BATCH_SIZE];
		struct sockaddr_storage addrs[RX_BATCH_SIZE];
		uint8_t buffers[RX_BATCH_SIZE][ENET_PROTOCOL_MAXIMUM_MTU];
		int head = 0;
		int count = 0;
		uint64_t syscalls = 0;
		uint64_t packets = 0;
	};

	struct TxBatch {
		struct mmsghdr msgs[TX_BATCH_SIZE];
		struct iovec iovs[TX_BATCH_SIZE];
		struct sockaddr_storage addrs[TX_BATCH_SIZE];
		uint8_t buffers[TX_BATCH_SIZE][ENET_PROTOCOL_MAXIMUM_MTU];
		int count = 0;
		bool active = false;
		uint64_t syscalls = 0;
		uint64_t packets = 0;
	};

	RxBatch *rx_batch = nullptr;
	TxBatch *tx_batch = nullptr;
	bool mmsg_rx_unsupported = false;
	bool mmsg_tx_unsupported = false;

	static bool _is_mmsg_enabled() {
		static const bool enabled = []() {
			const char *env = ::getenv("ASTRA_ENET_MMSG");
			return !(env && env[0] == '0' && env[1] == '\0');
		}();
		return enabled;
	}

	static bool _sockaddr_to_ip_port(const struct sockaddr_storage &p_addr, IPAddress &r_ip, uint16_t &r_port) {
		if (p_addr.ss_family == AF_INET) {
			const struct sockaddr_in *sin_from = (const struct sockaddr_in *)&p_addr;
			r_ip.set_ipv4((const uint8_t *)&sin_from->sin_addr);
			r_port = ntohs(sin_from->sin_port);
			return true;
		} else if (p_addr.ss_family == AF_INET6) {
			const struct sockaddr_in6 *s6_from = (const struct sockaddr_in6 *)&p_addr;
			r_ip.set_ipv6((const uint8_t *)&s6_from->sin6_addr);
			r_port = ntohs(s6_from->sin6_port);
			return true;
		}
		return false;
	}

	static socklen_t _ip_port_to_sockaddr(struct sockaddr_storage &r_addr, const IPAddress &p_ip, uint16_t p_port, IP::Type p_ip_type) {
		memset(&r_addr, 0, sizeof(struct sockaddr_storage));
		if (p_ip_type == IP::TYPE_IPV6 || p_ip_type == IP::TYPE_ANY) {
			if (!p_ip.is_wildcard() && p_ip_type == IP::TYPE_IPV6 && p_ip.is_ipv4()) {
				return 0;
			}
			struct sockaddr_in6 *addr6 = (struct sockaddr_in6 *)&r_addr;
			addr6->sin6_family = AF_INET6;
			addr6->sin6_port = htons(p_port);
			if (p_ip.is_valid()) {
				memcpy(&addr6->sin6_addr.s6_addr, p_ip.get_ipv6(), 16);
			} else {
				addr6->sin6_addr = in6addr_any;
			}
			return sizeof(struct sockaddr_in6);
		} else {
			if (!p_ip.is_wildcard() && !p_ip.is_ipv4()) {
				return 0;
			}
			struct sockaddr_in *addr4 = (struct sockaddr_in *)&r_addr;
			addr4->sin_family = AF_INET;
			addr4->sin_port = htons(p_port);
			if (p_ip.is_valid()) {
				memcpy(&addr4->sin_addr.s_addr, p_ip.get_ipv4(), 4);
			} else {
				addr4->sin_addr.s_addr = INADDR_ANY;
			}
			return sizeof(struct sockaddr_in);
		}
	}

	int _flush_tx_batch_internal() {
		if (!tx_batch || tx_batch->count == 0) {
			return 0;
		}
		int total = tx_batch->count;
		tx_batch->count = 0;

		int fd = sock->get_raw_fd();
		if (fd < 0) {
			return -1;
		}

		int sent_msgs = 0;
		while (sent_msgs < total) {
			int n;
			do {
				n = ::sendmmsg(fd, &tx_batch->msgs[sent_msgs], (unsigned int)(total - sent_msgs), 0);
			} while (n < 0 && errno == EINTR);

			if (n > 0) {
				tx_batch->syscalls++;
				tx_batch->packets += (uint64_t)n;
				sent_msgs += n;
				continue;
			}

			if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
				// Socket send buffer temporarily full; treat as non-fatal ERR_BUSY like sendto.
				return 0;
			}

			if (n < 0 && (errno == ENOSYS || errno == EOPNOTSUPP)) {
				mmsg_tx_unsupported = true;
				for (int i = sent_msgs; i < total; ++i) {
					IPAddress ip;
					uint16_t port = 0;
					if (!_sockaddr_to_ip_port(tx_batch->addrs[i], ip, port)) {
						continue;
					}
					int sent = 0;
					Error err = sock->sendto((const uint8_t *)tx_batch->iovs[i].iov_base, (int)tx_batch->iovs[i].iov_len, sent, ip, port);
					if (err != OK && err != ERR_BUSY) {
						WARN_PRINT("Sending failed!");
						return -1;
					}
				}
				return 0;
			}

			WARN_PRINT("Sending failed!");
			return -1;
		}

		return 0;
	}
#endif

public:
	ENetUDP() {
		sock = Ref<NetSocket>(NetSocket::create());
		ip_type = IP::TYPE_ANY;
		sock->open(NetSocket::Family::INET, NetSocket::TYPE_UDP, ip_type);
#ifdef ENET_GODOT_LINUX_MMSG
		if (!_is_mmsg_enabled()) {
			mmsg_rx_unsupported = true;
			mmsg_tx_unsupported = true;
		}
#endif
	}

	~ENetUDP() {
#ifdef ENET_GODOT_POSIX_WAIT
		_close_wakeup();
#endif
#ifdef ENET_GODOT_LINUX_MMSG
		if (rx_batch) {
			memdelete(rx_batch);
			rx_batch = nullptr;
		}
		if (tx_batch) {
			memdelete(tx_batch);
			tx_batch = nullptr;
		}
#endif
		sock->close();
	}

	bool can_upgrade() {
		return true;
	}

	Error bind(IPAddress p_ip, uint16_t p_port) {
		local_address = p_ip;
		bound = true;
		NetSocket::Address addr(p_ip, p_port);
		return sock->bind(addr);
	}

	Error get_socket_address(IPAddress *r_ip, uint16_t *r_port) {
		NetSocket::Address addr;
		Error err = sock->get_socket_address(&addr);
		*r_ip = addr.ip();
		*r_port = addr.port();
		if (bound) {
			*r_ip = local_address;
		}
		return err;
	}

	Error sendto(const uint8_t *p_buffer, int p_len, int &r_sent, IPAddress p_ip, uint16_t p_port) {
		return sock->sendto(p_buffer, p_len, r_sent, p_ip, p_port);
	}

	Error recvfrom(uint8_t *p_buffer, int p_len, int &r_read, IPAddress &r_ip, uint16_t &r_port) {
#ifdef ENET_GODOT_LINUX_MMSG
		int fd = sock->get_raw_fd();
		if (!mmsg_rx_unsupported && fd >= 0) {
			if (!rx_batch) {
				rx_batch = memnew(RxBatch);
			}

			while (true) {
				if (rx_batch->head >= rx_batch->count) {
					rx_batch->head = 0;
					rx_batch->count = 0;
					for (int i = 0; i < RX_BATCH_SIZE; ++i) {
						rx_batch->iovs[i].iov_base = rx_batch->buffers[i];
						rx_batch->iovs[i].iov_len = ENET_PROTOCOL_MAXIMUM_MTU;
						memset(&rx_batch->msgs[i].msg_hdr, 0, sizeof(struct msghdr));
						rx_batch->msgs[i].msg_hdr.msg_name = &rx_batch->addrs[i];
						rx_batch->msgs[i].msg_hdr.msg_namelen = sizeof(struct sockaddr_storage);
						rx_batch->msgs[i].msg_hdr.msg_iov = &rx_batch->iovs[i];
						rx_batch->msgs[i].msg_hdr.msg_iovlen = 1;
						rx_batch->msgs[i].msg_len = 0;
					}

					int n;
					do {
						n = ::recvmmsg(fd, rx_batch->msgs, RX_BATCH_SIZE, MSG_DONTWAIT, nullptr);
					} while (n < 0 && errno == EINTR);

					if (n < 0) {
						if (errno == EAGAIN || errno == EWOULDBLOCK) {
							return ERR_BUSY;
						}
						if (errno == ENOSYS || errno == EOPNOTSUPP) {
							mmsg_rx_unsupported = true;
							memdelete(rx_batch);
							rx_batch = nullptr;
							break;
						}
						return FAILED;
					}
					if (n == 0) {
						return ERR_BUSY;
					}
					rx_batch->count = n;
					rx_batch->syscalls++;
					rx_batch->packets += (uint64_t)n;
				}

				while (rx_batch->head < rx_batch->count) {
					int idx = rx_batch->head++;
					const struct msghdr &hdr = rx_batch->msgs[idx].msg_hdr;
					int len = (int)rx_batch->msgs[idx].msg_len;

					if ((hdr.msg_flags & MSG_TRUNC) || len > p_len) {
						return ERR_OUT_OF_MEMORY;
					}
					if (!_sockaddr_to_ip_port(rx_batch->addrs[idx], r_ip, r_port)) {
						continue;
					}
					memcpy(p_buffer, rx_batch->buffers[idx], len);
					r_read = len;
					return OK;
				}
			}
		}
#endif
		Error err = sock->poll(NetSocket::POLL_TYPE_IN, 0);
		if (err != OK) {
			return err;
		}
		return sock->recvfrom(p_buffer, p_len, r_read, r_ip, r_port);
	}

#ifdef ENET_GODOT_LINUX_MMSG
	void begin_tx_batch() override {
		if (mmsg_tx_unsupported || sock->get_raw_fd() < 0) {
			return;
		}
		if (!tx_batch) {
			tx_batch = memnew(TxBatch);
		}
		tx_batch->active = true;
	}

	int flush_tx_batch() override {
		if (!tx_batch) {
			return 0;
		}
		tx_batch->active = false;
		if (tx_batch->count == 0) {
			if (mmsg_tx_unsupported) {
				memdelete(tx_batch);
				tx_batch = nullptr;
			}
			return 0;
		}
		int ret = _flush_tx_batch_internal();
		if (mmsg_tx_unsupported && tx_batch) {
			memdelete(tx_batch);
			tx_batch = nullptr;
		}
		return ret;
	}

	int send_packet(const uint8_t *p_data, int p_len, const IPAddress &p_ip, uint16_t p_port) override {
		if (tx_batch && tx_batch->active && !mmsg_tx_unsupported && p_len >= 0 && p_len <= ENET_PROTOCOL_MAXIMUM_MTU && sock->get_raw_fd() >= 0) {
			if (tx_batch->count >= TX_BATCH_SIZE) {
				if (_flush_tx_batch_internal() < 0) {
					return -1;
				}
				if (mmsg_tx_unsupported) {
					return ENetGodotSocket::send_packet(p_data, p_len, p_ip, p_port);
				}
			}
			int idx = tx_batch->count;
			socklen_t addr_len = _ip_port_to_sockaddr(tx_batch->addrs[idx], p_ip, p_port, ip_type);
			if (addr_len == 0) {
				if (tx_batch->count > 0) {
					_flush_tx_batch_internal();
				}
				return -1;
			}
			if (p_len > 0) {
				memcpy(tx_batch->buffers[idx], p_data, p_len);
			}
			tx_batch->iovs[idx].iov_base = tx_batch->buffers[idx];
			tx_batch->iovs[idx].iov_len = (size_t)p_len;
			memset(&tx_batch->msgs[idx].msg_hdr, 0, sizeof(struct msghdr));
			tx_batch->msgs[idx].msg_hdr.msg_name = &tx_batch->addrs[idx];
			tx_batch->msgs[idx].msg_hdr.msg_namelen = addr_len;
			tx_batch->msgs[idx].msg_hdr.msg_iov = &tx_batch->iovs[idx];
			tx_batch->msgs[idx].msg_hdr.msg_iovlen = 1;
			tx_batch->msgs[idx].msg_len = 0;
			tx_batch->count++;
			return p_len;
		}
		if (tx_batch && tx_batch->count > 0) {
			if (_flush_tx_batch_internal() < 0) {
				return -1;
			}
		}
		return ENetGodotSocket::send_packet(p_data, p_len, p_ip, p_port);
	}
#endif

	int set_option(ENetSocketOption p_option, int p_value) {
		switch (p_option) {
			case ENET_SOCKOPT_NONBLOCK: {
				sock->set_blocking_enabled(p_value ? false : true);
				return 0;
			} break;

			case ENET_SOCKOPT_BROADCAST: {
				sock->set_broadcasting_enabled(p_value ? true : false);
				return 0;
			} break;

			case ENET_SOCKOPT_REUSEADDR: {
				sock->set_reuse_address_enabled(p_value ? true : false);
				return 0;
			} break;

			case ENET_SOCKOPT_RCVBUF: {
				return sock->set_receive_buffer_size(p_value) == OK ? 0 : -1;
			} break;

			case ENET_SOCKOPT_SNDBUF: {
				return sock->set_send_buffer_size(p_value) == OK ? 0 : -1;
			} break;

			case ENET_SOCKOPT_RCVTIMEO: {
				return -1;
			} break;

			case ENET_SOCKOPT_SNDTIMEO: {
				return -1;
			} break;

			case ENET_SOCKOPT_NODELAY: {
				sock->set_tcp_no_delay_enabled(p_value ? true : false);
				return 0;
			} break;
		}

		return -1;
	}

	void enable_wakeup() override {
#ifdef ENET_GODOT_POSIX_WAIT
		if (wakeup_read_fd >= 0) {
			return;
		}
#ifdef ENET_GODOT_EVENTFD
		int efd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
		if (efd >= 0) {
			wakeup_read_fd = efd;
			wakeup_write_fd.store(efd);
		}
#else
		int fds[2] = { -1, -1 };
		if (::pipe(fds) == 0) {
			for (int i = 0; i < 2; ++i) {
				int fl = ::fcntl(fds[i], F_GETFL);
				if (fl >= 0) {
					::fcntl(fds[i], F_SETFL, fl | O_NONBLOCK);
				}
				int fdfl = ::fcntl(fds[i], F_GETFD);
				if (fdfl >= 0) {
					::fcntl(fds[i], F_SETFD, fdfl | FD_CLOEXEC);
				}
			}
			wakeup_read_fd = fds[0];
			wakeup_write_fd.store(fds[1]);
		}
#endif
#endif
	}

	void wake() override {
#ifdef ENET_GODOT_POSIX_WAIT
		int wfd = wakeup_write_fd.load();
		if (wfd < 0) {
			return;
		}
#ifdef ENET_GODOT_EVENTFD
		uint64_t one = 1;
		ssize_t r;
		do {
			r = ::write(wfd, &one, sizeof(one));
		} while (r < 0 && errno == EINTR);
#else
		uint8_t b = 1;
		ssize_t r;
		do {
			r = ::write(wfd, &b, sizeof(b));
		} while (r < 0 && errno == EINTR);
#endif
#endif
	}

	int wait(enet_uint32 *p_condition, enet_uint32 p_timeout) override {
		if (!p_condition) {
			return -1;
		}
		const enet_uint32 req = *p_condition;
		*p_condition = ENET_SOCKET_WAIT_NONE;

#ifdef ENET_GODOT_LINUX_MMSG
		// Never sleep while buffered RX datagrams remain in the recvmmsg cache.
		if ((req & ENET_SOCKET_WAIT_RECEIVE) && rx_batch && rx_batch->head < rx_batch->count) {
			*p_condition = ENET_SOCKET_WAIT_RECEIVE;
			return 0;
		}
#endif

		const int timeout_ms = p_timeout > (enet_uint32)INT_MAX ? INT_MAX : (int)p_timeout;

#ifdef ENET_GODOT_POSIX_WAIT
		const int fd = sock->get_raw_fd();
		if (fd >= 0) {
			struct pollfd pfds[2];
			nfds_t nfds = 1;
			pfds[0].fd = fd;
			pfds[0].events = 0;
			pfds[0].revents = 0;
			if (req & ENET_SOCKET_WAIT_RECEIVE) {
				pfds[0].events |= POLLIN;
			}
			if (req & ENET_SOCKET_WAIT_SEND) {
				pfds[0].events |= POLLOUT;
			}
			if (pfds[0].events == 0 && wakeup_read_fd < 0) {
				return 0;
			}
			if (wakeup_read_fd >= 0) {
				pfds[1].fd = wakeup_read_fd;
				pfds[1].events = POLLIN;
				pfds[1].revents = 0;
				nfds = 2;
			}

			int ret = ::poll(pfds, nfds, timeout_ms);
			if (ret < 0) {
				if (errno == EINTR) {
					*p_condition = ENET_SOCKET_WAIT_INTERRUPT;
					return 0;
				}
				return -1;
			}
			if (ret == 0) {
				return 0;
			}

			if (nfds == 2 && (pfds[1].revents & POLLIN)) {
				_drain_wakeup();
			}
			if ((req & ENET_SOCKET_WAIT_RECEIVE) && (pfds[0].revents & (POLLIN | POLLERR | POLLHUP))) {
				*p_condition |= ENET_SOCKET_WAIT_RECEIVE;
			}
			if ((req & ENET_SOCKET_WAIT_SEND) && (pfds[0].revents & POLLOUT)) {
				*p_condition |= ENET_SOCKET_WAIT_SEND;
			}
			return 0;
		}
#endif

		NetSocket::PollType poll_type;
		if ((req & ENET_SOCKET_WAIT_RECEIVE) && (req & ENET_SOCKET_WAIT_SEND)) {
			poll_type = NetSocket::POLL_TYPE_IN_OUT;
		} else if (req & ENET_SOCKET_WAIT_SEND) {
			poll_type = NetSocket::POLL_TYPE_OUT;
		} else if (req & ENET_SOCKET_WAIT_RECEIVE) {
			poll_type = NetSocket::POLL_TYPE_IN;
		} else {
			return 0;
		}

		Error err = sock->poll(poll_type, timeout_ms);
		if (err == OK) {
			if (req & ENET_SOCKET_WAIT_RECEIVE) {
				*p_condition |= ENET_SOCKET_WAIT_RECEIVE;
			}
			if (req & ENET_SOCKET_WAIT_SEND) {
				*p_condition |= ENET_SOCKET_WAIT_SEND;
			}
			return 0;
		}
		if (err == ERR_BUSY) {
			return 0;
		}
		return -1;
	}

	void close() {
#ifdef ENET_GODOT_POSIX_WAIT
		_close_wakeup();
#endif
#ifdef ENET_GODOT_LINUX_MMSG
		if (rx_batch) {
			rx_batch->head = 0;
			rx_batch->count = 0;
		}
		if (tx_batch) {
			tx_batch->count = 0;
			tx_batch->active = false;
		}
#endif
		sock->close();
		local_address.clear();
	}
};

/// DTLS Client ENet interface
class ENetDTLSClient : public ENetGodotSocket {
	bool connected = false;
	Ref<PacketPeerUDP> udp;
	Ref<PacketPeerDTLS> dtls;
	Ref<TLSOptions> tls_options;
	String for_hostname;
	IPAddress local_address;
	uint16_t local_port = 0;
	bool bound = false;

public:
	ENetDTLSClient(ENetUDP *p_base, String p_for_hostname, Ref<TLSOptions> p_options) {
		for_hostname = p_for_hostname;
		tls_options = p_options;
		udp.instantiate();
		dtls = Ref<PacketPeerDTLS>(PacketPeerDTLS::create());
		if (p_base->bound) {
			p_base->get_socket_address(&local_address, &local_port);
			p_base->close();
			bind(local_address, local_port);
		}
	}

	~ENetDTLSClient() {
		close();
	}

	Error bind(IPAddress p_ip, uint16_t p_port) {
		bound = true;
		local_address = p_ip;
		local_port = p_port;
		return udp->bind(p_port, p_ip);
	}

	Error get_socket_address(IPAddress *r_ip, uint16_t *r_port) {
		if (!udp->is_bound()) {
			return ERR_UNCONFIGURED;
		}
		*r_ip = local_address;
		*r_port = udp->get_local_port();
		return OK;
	}

	Error sendto(const uint8_t *p_buffer, int p_len, int &r_sent, IPAddress p_ip, uint16_t p_port) {
		if (!connected) {
			udp->connect_to_host(p_ip, p_port);
			if (dtls->connect_to_peer(udp, for_hostname, tls_options)) {
				close();
				if (bound) {
					bind(local_address, local_port);
				}
				return FAILED; // May still retry...
			}
			connected = true;
		}
		dtls->poll();
		if (dtls->get_status() == PacketPeerDTLS::STATUS_HANDSHAKING) {
			return ERR_BUSY;
		} else if (dtls->get_status() != PacketPeerDTLS::STATUS_CONNECTED) {
			close();
			if (bound) {
				bind(local_address, local_port);
			}
			return FAILED; // May still retry...
		}
		r_sent = p_len;
		return dtls->put_packet(p_buffer, p_len);
	}

	Error recvfrom(uint8_t *p_buffer, int p_len, int &r_read, IPAddress &r_ip, uint16_t &r_port) {
		dtls->poll();
		if (dtls->get_status() == PacketPeerDTLS::STATUS_HANDSHAKING) {
			return ERR_BUSY;
		}
		if (dtls->get_status() != PacketPeerDTLS::STATUS_CONNECTED) {
			close();
			if (bound) {
				bind(local_address, local_port);
			}
			return FAILED;
		}
		int pc = dtls->get_available_packet_count();
		if (pc == 0) {
			return ERR_BUSY;
		} else if (pc < 0) {
			return FAILED;
		}

		const uint8_t *buffer;
		Error err = dtls->get_packet(&buffer, r_read);
		ERR_FAIL_COND_V(err != OK, err);
		ERR_FAIL_COND_V(p_len < r_read, ERR_OUT_OF_MEMORY);

		memcpy(p_buffer, buffer, r_read);
		r_ip = udp->get_packet_address();
		r_port = udp->get_packet_port();
		return err;
	}

	int wait(enet_uint32 *p_condition, enet_uint32 p_timeout) override {
		if (!p_condition) {
			return -1;
		}
		const enet_uint32 req = *p_condition;
		*p_condition = ENET_SOCKET_WAIT_NONE;
		if ((req & ENET_SOCKET_WAIT_RECEIVE) && (dtls->get_available_packet_count() > 0 || udp->get_available_packet_count() > 0)) {
			*p_condition = ENET_SOCKET_WAIT_RECEIVE;
			return 0;
		}
		if (p_timeout > 0) {
			OS::get_singleton()->delay_usec(MIN(p_timeout, (enet_uint32)1) * 1000);
		}
		return 0;
	}

	int set_option(ENetSocketOption p_option, int p_value) {
		return -1;
	}

	void close() {
		dtls->disconnect_from_peer();
		udp->close();
		connected = false;
	}
};

/// DTLSServer - ENet interface
class ENetDTLSServer : public ENetGodotSocket {
	Ref<DTLSServer> server;
	Ref<UDPServer> udp_server;

	enum {
		ENET_DTLS_TIMEOUT_MS = 8000,
	};

	struct Peer {
		Ref<PacketPeerDTLS> conn;
		bool bound = false;
		uint64_t timeout = 0;
	};

	HashMap<String, Peer> peers;
	IPAddress local_address;
	size_t max_clients = 0;

public:
	ENetDTLSServer(ENetUDP *p_base, Ref<TLSOptions> p_options, size_t p_max_clients) {
		max_clients = p_max_clients;
		udp_server.instantiate();
		if (p_base->bound) {
			uint16_t port;
			p_base->get_socket_address(&local_address, &port);
			p_base->close();
			bind(local_address, port);
		}
		server = Ref<DTLSServer>(DTLSServer::create());
		server->setup(p_options);
	}

	~ENetDTLSServer() {
		close();
	}

	void set_refuse_new_connections(bool p_refuse) {
		udp_server->set_max_pending_connections(p_refuse ? 0 : 16);
	}

	Error bind(IPAddress p_ip, uint16_t p_port) {
		local_address = p_ip;
		return udp_server->listen(p_port, p_ip);
	}

	Error get_socket_address(IPAddress *r_ip, uint16_t *r_port) {
		if (!udp_server->is_listening()) {
			return ERR_UNCONFIGURED;
		}
		*r_ip = local_address;
		*r_port = udp_server->get_local_port();
		return OK;
	}

	Error sendto(const uint8_t *p_buffer, int p_len, int &r_sent, IPAddress p_ip, uint16_t p_port) {
		String key = String(p_ip) + ":" + itos(p_port);
		Peer *peer = peers.getptr(key);
		if (unlikely(peer == nullptr)) {
			// The peer might have been disconnected due to a DTLS error.
			// We need to wait for it to time out, just mark the packet as sent.
			r_sent = p_len;
			return OK;
		}
		Error err = peer->conn->put_packet(p_buffer, p_len);
		if (err == OK) {
			r_sent = p_len;
		} else if (err == ERR_BUSY) {
			r_sent = 0;
		} else {
			// The peer might have been disconnected due to a DTLS error.
			// We need to wait for it to time out, just mark the packet as sent.
			r_sent = p_len;
			return OK;
		}
		return err;
	}

	Error recvfrom(uint8_t *p_buffer, int p_len, int &r_read, IPAddress &r_ip, uint16_t &r_port) {
		udp_server->poll();
		// TODO limits? Maybe we can better enforce allowed connections!
		if (udp_server->is_connection_available()) {
			Ref<PacketPeerUDP> udp = udp_server->take_connection();
			IPAddress peer_ip = udp->get_packet_address();
			int peer_port = udp->get_packet_port();
			Ref<PacketPeerDTLS> peer = server->take_connection(udp);
			PacketPeerDTLS::Status status = peer->get_status();
			if (peers.size() < max_clients && status == PacketPeerDTLS::STATUS_HANDSHAKING || status == PacketPeerDTLS::STATUS_CONNECTED) {
				String key = String(peer_ip) + ":" + itos(peer_port);
				Peer p;
				p.conn = peer;
				p.timeout = OS::get_singleton()->get_ticks_msec() + ENET_DTLS_TIMEOUT_MS;
				peers[key] = p;
			}
		}

		List<String> remove;
		Error err = ERR_BUSY;
		// TODO this needs to be fair!

		for (KeyValue<String, Peer> &E : peers) {
			if (unlikely(!E.value.bound && OS::get_singleton()->get_ticks_msec() >= E.value.timeout)) {
				remove.push_back(E.key);
				continue;
			}
			Ref<PacketPeerDTLS> peer = E.value.conn;
			peer->poll();

			if (peer->get_status() == PacketPeerDTLS::STATUS_HANDSHAKING) {
				continue;
			} else if (peer->get_status() != PacketPeerDTLS::STATUS_CONNECTED) {
				// Peer disconnected, removing it.
				remove.push_back(E.key);
				continue;
			}

			if (peer->get_available_packet_count() > 0) {
				const uint8_t *buffer;
				err = peer->get_packet(&buffer, r_read);
				if (err != OK || p_len < r_read) {
					// Something wrong with this peer, removing it.
					remove.push_back(E.key);
					err = ERR_BUSY;
					r_read = 0;
					continue;
				}

				Vector<String> s = E.key.rsplit(":", false, 1);
				ERR_CONTINUE(s.size() != 2); // BUG!

				memcpy(p_buffer, buffer, r_read);
				r_ip = s[0];
				r_port = s[1].to_int();
				break; // err = OK
			}
		}

		// Remove disconnected peers from map.
		for (String &E : remove) {
			peers.erase(E);
		}

		return err; // OK, ERR_BUSY, or possibly an error.
	}

	int wait(enet_uint32 *p_condition, enet_uint32 p_timeout) override {
		if (!p_condition) {
			return -1;
		}
		const enet_uint32 req = *p_condition;
		*p_condition = ENET_SOCKET_WAIT_NONE;
		if (req & ENET_SOCKET_WAIT_RECEIVE) {
			if (udp_server->is_connection_available()) {
				*p_condition = ENET_SOCKET_WAIT_RECEIVE;
				return 0;
			}
			for (const KeyValue<String, Peer> &E : peers) {
				if (E.value.conn->get_available_packet_count() > 0) {
					*p_condition = ENET_SOCKET_WAIT_RECEIVE;
					return 0;
				}
			}
		}
		if (p_timeout > 0) {
			OS::get_singleton()->delay_usec(MIN(p_timeout, (enet_uint32)1) * 1000);
		}
		return 0;
	}

	int set_option(ENetSocketOption p_option, int p_value) {
		return -1;
	}

	void bind_peer(ENetPeer *p_peer) {
		if (p_peer == nullptr) {
			return;
		}
		IPAddress ip;
		ip.set_ipv6((uint8_t *)&(p_peer->address.host));
		int port = p_peer->address.port;
		const String key = String(ip) + ":" + itos(port);
		Peer *p = peers.getptr(key);
		if (p == nullptr) {
			return;
		}
		p->bound = true;
	}

	void disconnect_peer(ENetPeer *p_peer) {
		if (p_peer == nullptr) {
			return;
		}
		IPAddress ip;
		ip.set_ipv6((uint8_t *)&(p_peer->address.host));
		int port = p_peer->address.port;
		const String key = String(ip) + ":" + itos(port);
		peers.erase(key);
	};

	void close() {
		for (KeyValue<String, Peer> &E : peers) {
			E.value.conn->disconnect_from_peer();
		}
		peers.clear();
		udp_server->stop();
		server->stop();
		local_address.clear();
	}
};

static enet_uint32 timeBase = 0;

int enet_initialize(void) {
	return 0;
}

void enet_deinitialize(void) {
}

enet_uint32 enet_host_random_seed(void) {
	return (enet_uint32)OS::get_singleton()->get_unix_time();
}

enet_uint32 enet_time_get(void) {
	return OS::get_singleton()->get_ticks_msec() - timeBase;
}

void enet_time_set(enet_uint32 newTimeBase) {
	timeBase = OS::get_singleton()->get_ticks_msec() - newTimeBase;
}

int enet_address_set_host(ENetAddress *address, const char *name) {
	IPAddress ip = IP::get_singleton()->resolve_hostname(name);
	ERR_FAIL_COND_V(!ip.is_valid(), -1);

	enet_address_set_ip(address, ip.get_ipv6(), 16);
	return 0;
}

void enet_address_set_ip(ENetAddress *address, const uint8_t *ip, size_t size) {
	int len = size > 16 ? 16 : size;
	memset(address->host, 0, 16);
	memcpy(address->host, ip, len);
}

int enet_address_get_host_ip(const ENetAddress *address, char *name, size_t nameLength) {
	return -1;
}

int enet_address_get_host(const ENetAddress *address, char *name, size_t nameLength) {
	return -1;
}

ENetSocket enet_socket_create(ENetSocketType type) {
	ENetUDP *socket = memnew(ENetUDP);

	return socket;
}

void enet_peer_socket_bind(ENetPeer *p_peer) {
	if (p_peer == nullptr || p_peer->host == nullptr) {
		return;
	}
	ENetGodotSocket *sock = (ENetGodotSocket *)p_peer->host->socket;
	if (sock == nullptr) {
		return;
	}
	sock->bind_peer(p_peer);
}

void enet_peer_socket_destroy(ENetPeer *p_peer) {
	if (p_peer == nullptr || p_peer->host == nullptr) {
		return;
	}
	ENetGodotSocket *sock = (ENetGodotSocket *)p_peer->host->socket;
	if (sock == nullptr) {
		return;
	}
	sock->disconnect_peer(p_peer);
}

int enet_host_dtls_server_setup(ENetHost *host, void *p_options) {
	ERR_FAIL_COND_V_MSG(!DTLSServer::is_available(), -1, "DTLS server is not available in this build.");
	ENetGodotSocket *sock = (ENetGodotSocket *)host->socket;
	if (!sock->can_upgrade()) {
		return -1;
	}
	host->socket = memnew(ENetDTLSServer(static_cast<ENetUDP *>(sock), Ref<TLSOptions>(static_cast<TLSOptions *>(p_options)), host->peerCount));
	memdelete(sock);
	return 0;
}

int enet_host_dtls_client_setup(ENetHost *host, const char *p_for_hostname, void *p_options) {
	ERR_FAIL_COND_V_MSG(!PacketPeerDTLS::is_available(), -1, "DTLS is not available in this build.");
	ENetGodotSocket *sock = (ENetGodotSocket *)host->socket;
	if (!sock->can_upgrade()) {
		return -1;
	}
	host->socket = memnew(ENetDTLSClient(static_cast<ENetUDP *>(sock), String::utf8(p_for_hostname), Ref<TLSOptions>(static_cast<TLSOptions *>(p_options))));
	memdelete(sock);
	return 0;
}

void enet_host_refuse_new_connections(ENetHost *host, int p_refuse) {
	ERR_FAIL_NULL(host->socket);
	((ENetGodotSocket *)host->socket)->set_refuse_new_connections(p_refuse);
}

int enet_socket_bind(ENetSocket socket, const ENetAddress *address) {
	IPAddress ip;
	if (address->wildcard) {
		ip = IPAddress("*");
	} else {
		ip.set_ipv6(address->host);
	}

	ENetGodotSocket *sock = (ENetGodotSocket *)socket;
	if (sock->bind(ip, address->port) != OK) {
		return -1;
	}
	return 0;
}

void enet_socket_destroy(ENetSocket socket) {
	ENetGodotSocket *sock = (ENetGodotSocket *)socket;
	sock->close();
	memdelete(sock);
}

int enet_socket_send(ENetSocket socket, const ENetAddress *address, const ENetBuffer *buffers, size_t bufferCount) {
	ERR_FAIL_NULL_V(address, -1);

	ENetGodotSocket *sock = (ENetGodotSocket *)socket;
	IPAddress dest;
	size_t i = 0;

	dest.set_ipv6(address->host);

	size_t size = 0;
	for (i = 0; i < bufferCount; i++) {
		size += buffers[i].dataLength;
	}
	if (size > (size_t)INT_MAX) {
		return -1;
	}

	if (size <= ENET_PROTOCOL_MAXIMUM_MTU) {
		uint8_t stack_buf[ENET_PROTOCOL_MAXIMUM_MTU];
		int pos = 0;
		for (i = 0; i < bufferCount; i++) {
			if (buffers[i].dataLength > 0) {
				memcpy(&stack_buf[pos], buffers[i].data, buffers[i].dataLength);
				pos += (int)buffers[i].dataLength;
			}
		}
		return sock->send_packet(stack_buf, (int)size, dest, address->port);
	}

	Vector<uint8_t> out;
	out.resize((int)size);
	uint8_t *w = out.ptrw();
	int pos = 0;
	for (i = 0; i < bufferCount; i++) {
		if (buffers[i].dataLength > 0) {
			memcpy(&w[pos], buffers[i].data, buffers[i].dataLength);
			pos += (int)buffers[i].dataLength;
		}
	}

	return sock->send_packet(w, (int)size, dest, address->port);
}

void enet_socket_tx_begin(ENetSocket socket) {
	if (socket == nullptr) {
		return;
	}
	((ENetGodotSocket *)socket)->begin_tx_batch();
}

int enet_socket_tx_flush(ENetSocket socket) {
	if (socket == nullptr) {
		return 0;
	}
	return ((ENetGodotSocket *)socket)->flush_tx_batch();
}

int enet_socket_receive(ENetSocket socket, ENetAddress *address, ENetBuffer *buffers, size_t bufferCount) {
	ERR_FAIL_COND_V(bufferCount != 1, -1);

	ENetGodotSocket *sock = (ENetGodotSocket *)socket;

	int read;
	IPAddress ip;

	Error err = sock->recvfrom((uint8_t *)buffers[0].data, buffers[0].dataLength, read, ip, address->port);
	if (err == ERR_BUSY) {
		return 0;
	}
	if (err == ERR_OUT_OF_MEMORY) {
		// A packet above the ENET_PROTOCOL_MAXIMUM_MTU was received.
		return -2;
	}

	if (err != OK) {
		return -1;
	}

	enet_address_set_ip(address, ip.get_ipv6(), 16);

	return read;
}

int enet_socket_get_address(ENetSocket socket, ENetAddress *address) {
	IPAddress ip;
	uint16_t port;
	ENetGodotSocket *sock = (ENetGodotSocket *)socket;

	if (sock->get_socket_address(&ip, &port) != OK) {
		return -1;
	}

	enet_address_set_ip(address, ip.get_ipv6(), 16);
	address->port = port;

	return 0;
}

void enet_socket_enable_wakeup(ENetSocket socket) {
	if (socket == nullptr) {
		return;
	}
	((ENetGodotSocket *)socket)->enable_wakeup();
}

void enet_socket_wake(ENetSocket socket) {
	if (socket == nullptr) {
		return;
	}
	((ENetGodotSocket *)socket)->wake();
}

int enet_socket_wait(ENetSocket socket, enet_uint32 *condition, enet_uint32 timeout) {
	if (socket == nullptr || condition == nullptr) {
		return -1;
	}
	return ((ENetGodotSocket *)socket)->wait(condition, timeout);
}

int enet_socketset_select(ENetSocket maxSocket, ENetSocketSet *readSet, ENetSocketSet *writeSet, enet_uint32 timeout) {
	return -1;
}

int enet_socket_listen(ENetSocket socket, int backlog) {
	return -1;
}

int enet_socket_set_option(ENetSocket socket, ENetSocketOption option, int value) {
	ENetGodotSocket *sock = (ENetGodotSocket *)socket;
	return sock->set_option(option, value);
}

int enet_socket_get_option(ENetSocket socket, ENetSocketOption option, int *value) {
	return -1;
}

int enet_socket_connect(ENetSocket socket, const ENetAddress *address) {
	return -1;
}

ENetSocket enet_socket_accept(ENetSocket socket, ENetAddress *address) {
	return nullptr;
}

int enet_socket_shutdown(ENetSocket socket, ENetSocketShutdown how) {
	return -1;
}
