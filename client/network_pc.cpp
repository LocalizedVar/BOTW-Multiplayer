// The same on a Windows PC, for the tests: they run the client the game runs.
#if _WIN32
#include "network.hpp"
#include <chrono>
#include <random>
#include <thread>
#include <winsock2.h>
#include <ws2tcpip.h>

namespace mp::network {

bool Start() { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }

int Open(const char* address, uint16_t port) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    if (inet_pton(AF_INET, address, &to.sin_addr) != 1) return -1;
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return -1;
    if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) != 0) { closesocket(s); return -1; }
    const BOOL yes = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
    return static_cast<int>(s);
}

bool Send(int s, const void* data, size_t size) {
    const char* p = static_cast<const char*>(data);
    while (size) {
        const int n = send(s, p, static_cast<int>(size), 0);
        if (n <= 0) return false;
        p += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}

int Receive(int s, void* to, size_t most, unsigned waitMs) {
    WSAPOLLFD one{static_cast<SOCKET>(s), POLLIN, 0};
    const int ready = WSAPoll(&one, 1, static_cast<int>(waitMs));
    if (ready == 0) return 0;
    if (ready < 0) return -1;
    const int n = recv(s, static_cast<char*>(to), static_cast<int>(most), 0);
    return n > 0 ? n : -1;
}

void Close(int s) { closesocket(s); }
int LastError() { return WSAGetLastError(); }
uint64_t Milliseconds() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
void Random(void* to, size_t size) { std::random_device r; for (size_t i = 0; i < size; ++i) static_cast<uint8_t*>(to)[i] = static_cast<uint8_t>(r()); }
void Sleep(unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

}  // namespace mp::network
#endif
