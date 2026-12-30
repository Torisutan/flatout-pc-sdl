// UDP over IPv4 as the system has it. Addresses and ports are in the byte order of the network.
// Apart from Sockets.cpp, because the names of the system's headers are those of Winsock.
#ifndef PORT_UDP_H
#define PORT_UDP_H
#include <stdint.h>

const uint32_t UDP_EVERYONE = 0xFFFFFFFF;	// all machines in the local networks

int OpenUdp();		// a socket that never waits, -1: none
void CloseUdp(int file);
bool BindUdp(int file, uint32_t address, uint16_t port);
bool ShareUdp(int file);		// several programs may have the same port
bool SendUdp(int file, const void *data, int size, uint32_t address, uint16_t port);
int ReceiveUdp(int file, void *data, int size, uint32_t &address, uint16_t &port);	// returns the size, -1: there is no packet
bool WaitUdp(const int *files, int count, int milliseconds);	// until one of them has a packet
int GetUdpAddresses(uint32_t *addresses, int count);	// of this machine
bool FindUdpAddress(const char *name, uint32_t &address);	// asks the name server, which can take seconds

#endif
