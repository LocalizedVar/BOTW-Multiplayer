#pragma once
// The few things the client needs from the machine it runs on: network_switch.cpp in the game, network_pc.cpp in the tests.
#include <cstddef>
#include <cstdint>

namespace mp::network {

bool Start();                                              // once, before anything else. False: there is no network
int Open(const char* address, uint16_t port);              // "127.0.0.1". May take a while. -1: nobody there
bool Send(int connection, const void* data, size_t size);  // all of it, or false
int Receive(int connection, void* to, size_t most, unsigned waitMs);   // bytes; 0: nothing came in that time; -1: the connection is gone
void Close(int connection);
int LastError();                                           // for the log
uint64_t Milliseconds();                                   // never goes back
void Sleep(unsigned ms);
void Random(void* to, size_t size);                        // that nobody can guess

}  // namespace mp::network
