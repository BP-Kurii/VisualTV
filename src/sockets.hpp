// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// BSD sockets on Linux, Winsock on Windows – one small set of helpers so the network code is shared.
// Sockets are plain ints on both (Winsock handles fit; INVALID_SOCKET becomes -1).
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cerrno>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifndef SHUT_RDWR
#define SHUT_RDWR SD_BOTH
#endif
#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0
#endif
namespace visualtv {
inline bool winsock_started() {
    static const bool ok = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
    return ok;
}
// every translation unit that uses sockets starts Winsock before main()
static const bool kWinsockStarted [[maybe_unused]] = winsock_started();
inline int sock_close(int fd) { return ::closesocket(SOCKET(fd)); }
inline int sock_poll(pollfd* p, unsigned n, int timeout_ms) { return ::WSAPoll(p, ULONG(n), timeout_ms); }
inline bool sock_would_block() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
inline bool sock_interrupted() { return WSAGetLastError() == WSAEINTR; }
inline void sock_nonblocking(int fd, bool on) { u_long m = on ? 1 : 0; ::ioctlsocket(SOCKET(fd), FIONBIO, &m); }
inline void sock_timeout(int fd, int opt, int ms) {
    DWORD t = DWORD(ms);
    ::setsockopt(SOCKET(fd), SOL_SOCKET, opt, reinterpret_cast<const char*>(&t), sizeof t);
}
inline int sock_accept(int listen_fd) {
    SOCKET s = ::accept(SOCKET(listen_fd), nullptr, nullptr);
    if (s == INVALID_SOCKET) return -1;
    SetHandleInformation(HANDLE(s), HANDLE_FLAG_INHERIT, 0);
    return int(s);
}
inline int sock_open(int domain, int type, int proto) {
    SOCKET s = ::socket(domain, type, proto);
    if (s == INVALID_SOCKET) return -1;
    SetHandleInformation(HANDLE(s), HANDLE_FLAG_INHERIT, 0);  // like SOCK_CLOEXEC
    return int(s);
}
}  // namespace visualtv
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
namespace visualtv {
inline int sock_close(int fd) { return ::close(fd); }
inline int sock_poll(pollfd* p, unsigned n, int timeout_ms) { return ::poll(p, nfds_t(n), timeout_ms); }
inline bool sock_would_block() { return errno == EINPROGRESS || errno == EAGAIN || errno == EWOULDBLOCK; }
inline bool sock_interrupted() { return errno == EINTR; }
inline void sock_nonblocking(int fd, bool on) {
    const int f = ::fcntl(fd, F_GETFL);
    ::fcntl(fd, F_SETFL, on ? (f | O_NONBLOCK) : (f & ~O_NONBLOCK));
}
inline void sock_timeout(int fd, int opt, int ms) {
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    ::setsockopt(fd, SOL_SOCKET, opt, &tv, sizeof tv);
}
inline int sock_accept(int listen_fd) { return ::accept4(listen_fd, nullptr, nullptr, SOCK_CLOEXEC); }
inline int sock_open(int domain, int type, int proto) { return ::socket(domain, type | SOCK_CLOEXEC, proto); }
}  // namespace visualtv
#endif

namespace visualtv {
// receive (SO_RCVTIMEO) and send (SO_SNDTIMEO) timeout
inline void sock_timeouts(int fd, int ms) {
    sock_timeout(fd, SO_RCVTIMEO, ms);
    sock_timeout(fd, SO_SNDTIMEO, ms);
}
}  // namespace visualtv
