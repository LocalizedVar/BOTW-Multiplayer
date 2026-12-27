// The network in the game: nn::socket and nn::nifm of the game's SDK, found by name.
// The game itself never uses them, so they have to be set up here.
#if SWITCH_BUILD
#include "network.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "base/thread.hpp"
#include "../shared/text.hpp"

struct sockaddr {                                          // an IPv4 address, as BSD has it
    uint8_t length, family;
    uint8_t port[2], address[4];                           // the high byte first
    uint8_t zero[8];
};
// This older form of Poll and the plain numbers are the only ones that every version of the game has.
struct pollfd { int socket; short wanted, happened; };

namespace nn {
namespace os { void GenerateRandomBytes(void* to, unsigned long size); }
namespace nifm {
uint32_t Initialize();
void SubmitNetworkRequestAndWait();
bool IsNetworkAvailable();
}  // namespace nifm
namespace socket {
uint32_t Initialize(void* pool, unsigned long poolSize, unsigned long allocatorSize, int atOnce);
int Socket(int family, int type, int protocol);
int Connect(int socket, const sockaddr* to, unsigned size);
long Send(int socket, const void* data, unsigned long size, int flags);
long Recv(int socket, void* to, unsigned long size, int flags);
int Poll(pollfd* sockets, unsigned long count, int waitMs);
int Fcntl(int socket, int command, ...);
int GetSockOpt(int socket, int level, int option, void* value, unsigned* size);
int SetSockOpt(int socket, int level, int option, const void* value, unsigned size);
int Close(int socket);
}  // namespace socket
}  // namespace nn

namespace mp::network {
namespace {

constexpr unsigned long kPool = 0x600000, kAllocator = 0x20000;
alignas(0x1000) uint8_t g_Pool[kPool];                     // the system's buffers for sending and receiving
bool g_Started = false;

constexpr short kIn = 1, kOut = 4, kError = 8, kHungUp = 16;                // for Poll
constexpr int kSetFlags = 4, kDontWait = 0x800;            // for Fcntl
constexpr int kSocketLevel = 0xffff, kErrorOption = 0x1007, kTcp = 6, kNoDelay = 1;

// Connects without waiting for it, so that the player can give up: the system itself would only do so after minutes.
bool Connect(int s, const sockaddr& to, const std::atomic<bool>& stop) {
    constexpr int kTries = 200, kEachMs = 50;
    nn::socket::Fcntl(s, kSetFlags, kDontWait);
    if (nn::socket::Connect(s, &to, sizeof(to)) != 0) {
        pollfd one{s, kOut, 0};
        int tries = 0;
        while (nn::socket::Poll(&one, 1, kEachMs) == 0) if (++tries == kTries || stop) return false;
        int error = 0;
        unsigned size = sizeof(error);
        nn::socket::GetSockOpt(s, kSocketLevel, kErrorOption, &error, &size);
        if (error || !(one.happened & kOut) || one.happened & (kError | kHungUp)) return false;
    }
    return nn::socket::Fcntl(s, kSetFlags, 0) == 0;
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

int Open(const char* address, uint16_t port, const std::atomic<bool>& stop) {
    sockaddr to{sizeof(sockaddr), 2, {static_cast<uint8_t>(port >> 8), static_cast<uint8_t>(port)}, {}, {}};
    if (!ReadAddress(address, to.address)) { base::Log("'%s' is no address like 192.168.0.10", address); return -1; }
    const int s = nn::socket::Socket(2, 1, kTcp);          // IPv4, stream
    if (s < 0) return -1;
    if (!Connect(s, to, stop)) { Close(s); return -1; }
    const int yes = 1;
    nn::socket::SetSockOpt(s, kTcp, kNoDelay, &yes, sizeof(yes));                 // small messages at once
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
    pollfd one{s, kIn, 0};
    const int ready = nn::socket::Poll(&one, 1, static_cast<int>(waitMs));
    if (ready == 0) return 0;
    if (ready < 0) return -1;
    const long n = nn::socket::Recv(s, to, most, 0);
    return n > 0 ? static_cast<int>(n) : -1;               // 0: the other side has hung up
}

void Close(int s) { nn::socket::Close(s); }
uint64_t Milliseconds() { return base::Ticks() * 1000 / base::kTicksPerSecond; }
void Random(void* to, size_t size) { nn::os::GenerateRandomBytes(to, size); }
void Sleep(unsigned ms) { base::Sleep(ms); }

}  // namespace mp::network
#endif
