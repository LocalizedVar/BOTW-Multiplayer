#pragma once
// The sockets of Windows and of Linux under the same names. For the server and the tests; the game has its own.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <cstddef>

namespace mp::sockets {

#ifdef _WIN32

using Socket = SOCKET;
using Length = int;                                        // of an address
using Watched = WSAPOLLFD;
inline constexpr Socket kNone = INVALID_SOCKET;

inline bool Begin() { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }
inline void End() { WSACleanup(); }
inline int Error() { return WSAGetLastError(); }
inline bool NothingYet() { return Error() == WSAEWOULDBLOCK; }                             // after Receive or Send: try again later
inline bool Taken() { return Error() == WSAEADDRINUSE || Error() == WSAEACCES; }          // after bind
inline void Close(Socket s) { closesocket(s); }
inline void DontWait(Socket s, bool dont = true) { u_long on = dont; ioctlsocket(s, FIONBIO, &on); }
inline bool OnItsWay() { return NothingYet(); }                                             // after connect
inline int Wait(Watched* all, size_t n, int ms) { return WSAPoll(all, static_cast<ULONG>(n), ms); }
inline int Receive(Socket s, void* to, size_t most) { return recv(s, static_cast<char*>(to), static_cast<int>(most), 0); }
inline int Send(Socket s, const void* data, size_t n) { return send(s, static_cast<const char*>(data), static_cast<int>(n), 0); }
// Or another program could take the same port.
inline void OnlyMine(Socket s) { const BOOL yes = 1; setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&yes), sizeof(yes)); }

#else

using Socket = int;
using Length = socklen_t;
using Watched = pollfd;
inline constexpr Socket kNone = -1;

inline bool Begin() { return true; }
inline void End() {}
inline int Error() { return errno; }
inline bool NothingYet() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
inline bool Taken() { return errno == EADDRINUSE; }
inline void Close(Socket s) { close(s); }
inline void DontWait(Socket s, bool dont = true) {
    const int flags = fcntl(s, F_GETFL);
    fcntl(s, F_SETFL, dont ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
}
inline bool OnItsWay() { return errno == EINPROGRESS; }
inline int Wait(Watched* all, size_t n, int ms) { return poll(all, static_cast<nfds_t>(n), ms); }
inline int Receive(Socket s, void* to, size_t most) { return static_cast<int>(recv(s, to, most, 0)); }
// MSG_NOSIGNAL: or a player who hangs up would end the program.
inline int Send(Socket s, const void* data, size_t n) { return static_cast<int>(send(s, data, n, MSG_NOSIGNAL)); }
// Here a port is only one program's anyway. But without this it stays taken for a minute after the server has ended.
inline void OnlyMine(Socket s) { const int yes = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)); }

#endif

inline void AtOnce(Socket s) { const int yes = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes)); }

}  // namespace mp::sockets
