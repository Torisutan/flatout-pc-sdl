// UDP as the system has it. The game itself only knows IPv4, Tunnel.cpp has the rest. Addresses and ports are in the byte order of the network.
// Apart from Sockets.cpp, because the names of the system's headers are those of Winsock.
#ifndef PORT_UDP_H
#define PORT_UDP_H
#include <stdint.h>
#include <string.h>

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


struct UdpAddress
{
	uint8_t m_host[16] = {};	// IPv6, or IPv4 as ::ffff:1.2.3.4
	uint32_t m_network = 0;		// for fe80::, which is in each of the networks of this machine
	uint8_t m_own[16] = {};		// of this machine, where the packet came to and where the answer has to come from. 0: the system chooses

	bool IsIPv4() const;
	uint32_t GetIPv4() const;
	bool IsSameHost(const UdpAddress &other) const;
	static UdpAddress FromIPv4(uint32_t address);
};
// Only for IPv6. All ports in the byte order of the network
int OpenUdp6(uint16_t port, bool share);	// -1: there is no IPv6 or the port is taken
bool SendUdp6(int file, const void *data, int size, const UdpAddress &address, uint16_t port);
int ReceiveUdp6(int file, void *data, int size, UdpAddress &address, uint16_t &port);
int FindUdpAddresses(const char *name, UdpAddress *addresses, int count);	// both kinds, as the system would try them. "fe80::1%eth0" is one too

void FillRandom(void *data, int size);	// numbers that nobody can guess. Without them the program ends

inline bool UdpAddress::IsIPv4() const
{
	static const uint8_t START[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF };
	return !memcmp(m_host, START, 12);
}
inline uint32_t UdpAddress::GetIPv4() const
{
	uint32_t address;
	memcpy(&address, m_host + 12, 4);
	return address;
}
inline bool UdpAddress::IsSameHost(const UdpAddress &other) const { return !memcmp(m_host, other.m_host, 16) && m_network == other.m_network; }
inline UdpAddress UdpAddress::FromIPv4(uint32_t address)
{
	UdpAddress result;
	result.m_host[10] = result.m_host[11] = 0xFF;
	memcpy(result.m_host + 12, &address, 4);
	return result;
}

#endif
