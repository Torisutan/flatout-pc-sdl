// UDP with the real Winsock, the same functions as port/src/Udp.cpp has for POSIX.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <bcrypt.h>
#include <mstcpip.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <vector>
#include "../src/Udp.h"

static sockaddr_in MakeAddress(uint32_t address, uint16_t port)
{
	sockaddr_in result = {};
	result.sin_family = AF_INET;
	result.sin_addr.s_addr = address;
	result.sin_port = port;
	return result;
}

int OpenUdp()
{
	static bool started = []() {
		WSADATA data;
		timeBeginPeriod(1);		// else each wait for a packet can take 15 ms longer
		return WSAStartup(MAKEWORD(2, 2), &data) == 0;
	}();
	SOCKET file = started ? socket(AF_INET, SOCK_DGRAM, 0) : INVALID_SOCKET;
	if (file == INVALID_SOCKET)
		return -1;
	u_long isFree = 1;
	ioctlsocket(file, FIONBIO, &isFree);
	BOOL yes = TRUE;
	setsockopt(file, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof(yes));
	// Else a packet that found nobody makes the next receiving fail
	BOOL report = FALSE;
	DWORD size = 0;
	WSAIoctl(file, _WSAIOW(IOC_VENDOR, 12), &report, sizeof(report), NULL, 0, &size, NULL, NULL);
	return (int)file;		// handles of Windows fit into 32 bits
}

void CloseUdp(int file) { closesocket(file); }

bool BindUdp(int file, uint32_t address, uint16_t port)
{
	sockaddr_in name = MakeAddress(address, port);
	return bind(file, (const sockaddr *)&name, sizeof(name)) == 0;
}

bool ShareUdp(int file)
{
	BOOL yes = TRUE;
	return setsockopt(file, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes)) == 0;
}

static bool SendTo(int file, const void *data, int size, uint32_t address, uint16_t port)
{
	sockaddr_in name = MakeAddress(address, port);
	return sendto(file, (const char *)data, size, 0, (const sockaddr *)&name, sizeof(name)) == size;
}

struct Network
{
	uint32_t m_address, m_mask;
	bool m_isTunnel;
};

static std::vector<Network> ListNetworks()
{
	std::vector<Network> networks;
	ULONG size = 0;
	const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
	std::vector<char> memory;
	ULONG result = GetAdaptersAddresses(AF_INET, flags, NULL, NULL, &size);
	for (int i = 0; i < 3 && result == ERROR_BUFFER_OVERFLOW; i++)
	{
		memory.resize(size);
		result = GetAdaptersAddresses(AF_INET, flags, NULL, (IP_ADAPTER_ADDRESSES *)memory.data(), &size);
	}
	if (result != NO_ERROR || memory.empty())
		return networks;
	for (IP_ADAPTER_ADDRESSES *adapter = (IP_ADAPTER_ADDRESSES *)memory.data(); adapter; adapter = adapter->Next)
	{
		if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
			continue;
		for (IP_ADAPTER_UNICAST_ADDRESS *address = adapter->FirstUnicastAddress; address; address = address->Next)
		{
			Network network;
			network.m_address = ((const sockaddr_in *)address->Address.lpSockaddr)->sin_addr.s_addr;
			int length = address->OnLinkPrefixLength;
			network.m_mask = length ? htonl(0xFFFFFFFFu << (32 - length)) : 0;
			network.m_isTunnel = length > 30 || adapter->IfType == IF_TYPE_PPP || adapter->IfType == IF_TYPE_TUNNEL;
			networks.push_back(network);
		}
	}
	return networks;
}

bool SendUdp(int file, const void *data, int size, uint32_t address, uint16_t port)
{
	if (address != UDP_EVERYONE)
		return SendTo(file, data, size, address, port);
	// Windows sends this address into one network only. The game means all of them
	bool sent = false;
	for (const Network &network : ListNetworks())
	{
		if (!network.m_isTunnel)
			sent |= SendTo(file, data, size, network.m_address | ~network.m_mask, port);
	}
	return sent || SendTo(file, data, size, address, port);
}

int ReceiveUdp(int file, void *data, int size, uint32_t &address, uint16_t &port)
{
	sockaddr_in from;
	int fromSize = sizeof(from);
	int received = recvfrom(file, (char *)data, size, 0, (sockaddr *)&from, &fromSize);
	if (received >= 0)
	{
		address = from.sin_addr.s_addr;
		port = from.sin_port;
	}
	return received;
}

bool WaitUdp(const int *files, int count, int milliseconds)
{
	WSAPOLLFD entries[64];
	if (count > 64)
		count = 64;
	if (count == 0)
	{
		Sleep(milliseconds);
		return false;
	}
	for (int i = 0; i < count; i++)
	{
		entries[i].fd = files[i];
		entries[i].events = POLLRDNORM;
		entries[i].revents = 0;
	}
	return WSAPoll(entries, count, milliseconds) > 0;
}

int GetUdpAddresses(uint32_t *addresses, int count)
{
	int found = 0;
	// Real networks before tunnels, which cannot reach everyone at once
	for (int tunnels = 0; tunnels < 2; tunnels++)
	{
		for (const Network &network : ListNetworks())
		{
			if (found < count && network.m_isTunnel == (tunnels == 1))
				addresses[found++] = network.m_address;
		}
	}
	return found;
}

bool FindUdpAddress(const char *name, uint32_t &address)
{
	addrinfo hints = {}, *first = NULL;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_DGRAM;
	if (getaddrinfo(name, NULL, &hints, &first) != 0)
		return false;
	bool found = first != NULL;
	if (found)
		address = ((const sockaddr_in *)first->ai_addr)->sin_addr.s_addr;
	freeaddrinfo(first);
	return found;
}

static UdpAddress FromSystem(const sockaddr_in6 &name)
{
	UdpAddress address;
	memcpy(address.m_host, &name.sin6_addr, 16);
	if (address.m_host[0] == 0xFE && (address.m_host[1] & 0xC0) == 0x80)
		address.m_network = name.sin6_scope_id;
	return address;
}

static sockaddr_in6 ToSystem(const UdpAddress &address, uint16_t port)
{
	sockaddr_in6 name;
	memset(&name, 0, sizeof(name));
	name.sin6_family = AF_INET6;
	name.sin6_port = port;
	name.sin6_scope_id = address.m_network;
	memcpy(&name.sin6_addr, address.m_host, 16);
	return name;
}

static bool HasOwn(const UdpAddress &address)
{
	static const uint8_t NONE[16] = {};
	return memcmp(address.m_own, NONE, 16) != 0;
}

int FindUdpAddresses(const char *name, UdpAddress *addresses, int count)
{
	addrinfo hints = {}, *first = NULL;
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_DGRAM;
	if (getaddrinfo(name, NULL, &hints, &first) != 0)
		return 0;
	int found = 0;
	for (const addrinfo *entry = first; entry && found < count; entry = entry->ai_next)
	{
		if (entry->ai_family == AF_INET)
			addresses[found++] = UdpAddress::FromIPv4(((const sockaddr_in *)entry->ai_addr)->sin_addr.s_addr);
		else if (entry->ai_family == AF_INET6)
			addresses[found++] = FromSystem(*(const sockaddr_in6 *)entry->ai_addr);
	}
	freeaddrinfo(first);
	return found;
}

// Beside a packet: the address of this machine
union OwnAddress
{
	WSACMSGHDR m_header;
	char m_data[WSA_CMSG_SPACE(sizeof(in6_pktinfo))];
};

static LPFN_WSARECVMSG s_receiveMessage;

int OpenUdp6(uint16_t port, bool share)
{
	SOCKET file = socket(AF_INET6, SOCK_DGRAM, 0);
	if (file == INVALID_SOCKET)
		return -1;
	u_long isFree = 1;
	ioctlsocket(file, FIONBIO, &isFree);
	DWORD yes = 1, size = 0;
	bool isGood = setsockopt(file, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&yes, sizeof(yes)) == 0;
	setsockopt(file, IPPROTO_IPV6, IPV6_PKTINFO, (const char *)&yes, sizeof(yes));
	if (share)
		setsockopt(file, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));
	BOOL report = FALSE;
	WSAIoctl(file, _WSAIOW(IOC_VENDOR, 12), &report, sizeof(report), NULL, 0, &size, NULL, NULL);
	GUID name = WSAID_WSARECVMSG;
	isGood &= WSAIoctl(file, SIO_GET_EXTENSION_FUNCTION_POINTER, &name, sizeof(name), &s_receiveMessage, sizeof(s_receiveMessage), &size, NULL, NULL) == 0;
	sockaddr_in6 own = ToSystem(UdpAddress(), port);
	if (isGood && bind(file, (const sockaddr *)&own, sizeof(own)) == 0)
		return (int)file;
	closesocket(file);
	return -1;
}

bool SendUdp6(int file, const void *data, int size, const UdpAddress &address, uint16_t port)
{
	sockaddr_in6 name = ToSystem(address, port);
	if (HasOwn(address))
	{
		OwnAddress own;
		memset(&own, 0, sizeof(own));
		WSABUF part = { (ULONG)size, (char *)data };
		WSAMSG message = { (sockaddr *)&name, sizeof(name), &part, 1, { sizeof(own.m_data), own.m_data }, 0 };
		WSACMSGHDR *header = WSA_CMSG_FIRSTHDR(&message);
		header->cmsg_level = IPPROTO_IPV6;
		header->cmsg_type = IPV6_PKTINFO;
		header->cmsg_len = WSA_CMSG_LEN(sizeof(in6_pktinfo));
		in6_pktinfo info;
		memset(&info, 0, sizeof(info));
		memcpy(&info.ipi6_addr, address.m_own, 16);
		memcpy(WSA_CMSG_DATA(header), &info, sizeof(info));
		DWORD sent = 0;
		if (WSASendMsg(file, &message, 0, &sent, NULL, NULL) == 0 && sent == (DWORD)size)
			return true;		// else the address may be gone, some only last for hours
	}
	return sendto(file, (const char *)data, size, 0, (const sockaddr *)&name, sizeof(name)) == size;
}

int ReceiveUdp6(int file, void *data, int size, UdpAddress &address, uint16_t &port)
{
	sockaddr_in6 name;
	OwnAddress own;
	WSABUF part = { (ULONG)size, (char *)data };
	WSAMSG message = { (sockaddr *)&name, sizeof(name), &part, 1, { sizeof(own.m_data), own.m_data }, 0 };
	DWORD received = 0;
	if (s_receiveMessage(file, &message, &received, NULL, NULL) != 0)
		return -1;
	address = FromSystem(name);
	port = name.sin6_port;
	for (WSACMSGHDR *header = WSA_CMSG_FIRSTHDR(&message); header; header = WSA_CMSG_NXTHDR(&message, header))
	{
		if (header->cmsg_level == IPPROTO_IPV6 && header->cmsg_type == IPV6_PKTINFO)
		{
			in6_pktinfo info;
			memcpy(&info, WSA_CMSG_DATA(header), sizeof(info));
			memcpy(address.m_own, &info.ipi6_addr, 16);
		}
	}
	return (int)received;
}

void FillRandom(void *data, int size)
{
	if (BCryptGenRandom(NULL, (PUCHAR)data, size, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
		abort();
}
