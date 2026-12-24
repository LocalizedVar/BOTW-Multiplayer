// The network in the game: nn::socket and nn::nifm of the game's SDK, found by name.
// The game itself never uses them, so they have to be set up here.
#if SWITCH_BUILD
#include "network.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "base/thread.hpp"

struct sockaddr {                                          // an IPv4 address, as BSD has it
    uint8_t length, family;
    uint8_t port[2], address[4];                           // the high byte first
    uint8_t zero[8];
};

namespace nn {
namespace os { void GenerateRandomBytes(void* to, unsigned long size); }
namespace nifm {
uint32_t Initialize();
void SubmitNetworkRequestAndWait();
bool IsNetworkAvailable();
}  // namespace nifm
namespace socket {
enum class PollEvent : uint16_t { None = 0, In = 1 };
struct PollFd { int socket; PollEvent wanted, happened; };
uint32_t Initialize(void* pool, unsigned long poolSize, unsigned long allocatorSize, int atOnce);
int Socket(int family, int type, int protocol);
int Connect(int socket, const sockaddr* to, unsigned size);
long Send(int socket, const void* data, unsigned long size, int flags);
long Recv(int socket, void* to, unsigned long size, int flags);
int Poll(PollFd* sockets, unsigned long count, int waitMs);
int SetSockOpt(int socket, int level, int option, const void* value, unsigned size);
int Close(int socket);
int GetLastErrno();
}  // namespace socket
}  // namespace nn

namespace mp::network {
namespace {

constexpr unsigned long kPool = 0x600000, kAllocator = 0x20000;
alignas(0x1000) uint8_t g_Pool[kPool];                     // the system's buffers for sending and receiving
bool g_Started = false;

bool ParseAddress(const char* s, uint8_t (&out)[4]) {
    for (int i = 0; i < 4; ++i) {
        unsigned v = 0, digits = 0;
        for (; *s >= '0' && *s <= '9' && digits < 4; ++s, ++digits) v = v * 10 + static_cast<unsigned>(*s - '0');
        if (!digits || v > 255 || *s != (i < 3 ? '.' : '\0')) return false;
        out[i] = static_cast<uint8_t>(v);
        ++s;
    }
    return true;
}

}  // namespace

bool Start() {
    if (g_Started) return true;
    const uint32_t a = nn::nifm::Initialize();
    if (a) { base::Log("nifm: %x", a); return false; }
    nn::nifm::SubmitNetworkRequestAndWait();
    const bool there = nn::nifm::IsNetworkAvailable();
    const uint32_t b = nn::socket::Initialize(g_Pool, kPool, kAllocator, 4);
    base::Log("network %s, sockets %x", there ? "there" : "NOT there", b);
    g_Started = b == 0;
    return g_Started;                                      // a server on this very machine works without a network
}

int Open(const char* address, uint16_t port) {
    sockaddr to{sizeof(sockaddr), 2, {static_cast<uint8_t>(port >> 8), static_cast<uint8_t>(port)}, {}, {}};
    if (!ParseAddress(address, to.address)) { base::Log("'%s' is no address like 192.168.0.10", address); return -1; }
    const int s = nn::socket::Socket(2, 1, 6);             // IPv4, stream, TCP
    if (s < 0) return -1;
    if (nn::socket::Connect(s, &to, sizeof(to)) != 0) { Close(s); return -1; }
    const int yes = 1;
    nn::socket::SetSockOpt(s, 6, 1, &yes, sizeof(yes));    // send small messages at once
    return s;
}

bool Send(int s, const void* data, size_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    while (size) {
        const long n = nn::socket::Send(s, p, size, 0);
        if (n <= 0) return false;
        p += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}

int Receive(int s, void* to, size_t most, unsigned waitMs) {
    nn::socket::PollFd one{s, nn::socket::PollEvent::In, nn::socket::PollEvent::None};
    const int ready = nn::socket::Poll(&one, 1, static_cast<int>(waitMs));
    if (ready == 0) return 0;
    if (ready < 0) return -1;
    const long n = nn::socket::Recv(s, to, most, 0);
    return n > 0 ? static_cast<int>(n) : -1;               // 0: the other side has hung up
}

void Close(int s) { nn::socket::Close(s); }
int LastError() { return nn::socket::GetLastErrno(); }
uint64_t Milliseconds() { return base::Ticks() * 1000 / base::kTicksPerSecond; }
void Random(void* to, size_t size) { nn::os::GenerateRandomBytes(to, size); }
void Sleep(unsigned ms) { base::Sleep(ms); }

}  // namespace mp::network
#endif
