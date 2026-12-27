// The same on a PC, Windows or Linux, for the tests: they run the client the game runs.
#if _WIN32 || __linux__
#include "network.hpp"
#include <chrono>
#include <random>
#include <thread>
#include "../shared/sockets.hpp"

namespace mp::network {

bool Start() { return sockets::Begin(); }

int Open(const char* address, uint16_t port, const std::atomic<bool>& stop) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    if (inet_pton(AF_INET, address, &to.sin_addr) != 1) return -1;
    const sockets::Socket s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == sockets::kNone) return -1;
    sockets::DontWait(s);
    bool there = connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0;
    if (!there && sockets::OnItsWay()) {
        for (int i = 0; i < 200 && !there && !stop; ++i) {
            sockets::Watched one{s, POLLOUT, 0};
            if (sockets::Wait(&one, 1, 50) == 0) continue;
            int error = 0;
            sockets::Length size = sizeof(error);
            getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
            there = error == 0 && (one.revents & POLLOUT) && !(one.revents & (POLLERR | POLLHUP));
            break;
        }
    }
    if (!there) { sockets::Close(s); return -1; }
    sockets::DontWait(s, false);
    sockets::AtOnce(s);
    return static_cast<int>(s);
}

bool Send(int s, const void* data, size_t size) {
    const char* p = static_cast<const char*>(data);
    while (size) {
        const int n = sockets::Send(static_cast<sockets::Socket>(s), p, size);
        if (n <= 0) return false;
        p += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}

int Receive(int s, void* to, size_t most, unsigned waitMs) {
    sockets::Watched one{static_cast<sockets::Socket>(s), POLLIN, 0};
    const int ready = sockets::Wait(&one, 1, static_cast<int>(waitMs));
    if (ready == 0) return 0;
    if (ready < 0) return -1;
    const int n = sockets::Receive(static_cast<sockets::Socket>(s), to, most);
    return n > 0 ? n : -1;
}

void Close(int s) { sockets::Close(static_cast<sockets::Socket>(s)); }
uint64_t Milliseconds() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
void Random(void* to, size_t size) { std::random_device r; for (size_t i = 0; i < size; ++i) static_cast<uint8_t*>(to)[i] = static_cast<uint8_t>(r()); }
void Sleep(unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

}  // namespace mp::network
#endif
