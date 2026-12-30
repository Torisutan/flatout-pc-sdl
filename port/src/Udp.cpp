// UDP with the sockets of POSIX.
#ifdef __APPLE__
#define __APPLE_USE_RFC_3542		// for IPV6_PKTINFO
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>
#include "Udp.h"

static sockaddr_in MakeAddress(uint32_t address, uint16_t port)
{
	sockaddr_in result;
	memset(&result, 0, sizeof(result));
	result.sin_family = AF_INET;
	result.sin_addr.s_addr = address;
	result.sin_port = port;
	return result;
}

int OpenUdp()
{
	int file = socket(AF_INET, SOCK_DGRAM, 0);
	if (file < 0)
		return -1;
	fcntl(file, F_SETFD, FD_CLOEXEC);
	fcntl(file, F_SETFL, fcntl(file, F_GETFL) | O_NONBLOCK);
	int yes = 1;
	setsockopt(file, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
	return file;
}

void CloseUdp(int file) { close(file); }

bool BindUdp(int file, uint32_t address, uint16_t port)
{
	sockaddr_in name = MakeAddress(address, port);
	return bind(file, (const sockaddr *)&name, sizeof(name)) == 0;
}

bool ShareUdp(int file)
{
	int yes = 1;
	return setsockopt(file, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == 0;
}

static bool SendTo(int file, const void *data, int size, uint32_t address, uint16_t port)
{
	sockaddr_in name = MakeAddress(address, port);
	return sendto(file, data, size, 0, (const sockaddr *)&name, sizeof(name)) == size;
}

bool SendUdp(int file, const void *data, int size, uint32_t address, uint16_t port)
{
	if (address != UDP_EVERYONE)
		return SendTo(file, data, size, address, port);
	// The system sends this address into one network only, or into none when there is no way to the internet. The game means all of them
	bool sent = false;
	ifaddrs *first = NULL;
	if (getifaddrs(&first) == 0)
	{
		for (ifaddrs *entry = first; entry; entry = entry->ifa_next)
		{
			if (entry->ifa_addr && entry->ifa_addr->sa_family == AF_INET && entry->ifa_flags & IFF_UP && entry->ifa_flags & IFF_BROADCAST && entry->ifa_broadaddr)
				sent |= SendTo(file, data, size, ((const sockaddr_in *)entry->ifa_broadaddr)->sin_addr.s_addr, port);
		}
		freeifaddrs(first);
	}
	return sent || SendTo(file, data, size, address, port);
}

int ReceiveUdp(int file, void *data, int size, uint32_t &address, uint16_t &port)
{
	sockaddr_in from;
	for (;;)
	{
		socklen_t fromSize = sizeof(from);
		int received = recvfrom(file, data, size, 0, (sockaddr *)&from, &fromSize);
		if (received < 0 && (errno == ECONNREFUSED || errno == EINTR))
			continue;		// tells that an earlier packet found nobody
		if (received >= 0)
		{
			address = from.sin_addr.s_addr;
			port = from.sin_port;
		}
		return received;
	}
}

bool WaitUdp(const int *files, int count, int milliseconds)
{
	pollfd entries[64];
	if (count > 64)
		count = 64;
	for (int i = 0; i < count; i++)
	{
		entries[i].fd = files[i];
		entries[i].events = POLLIN;
	}
	return poll(entries, count, milliseconds) > 0;
}

int GetUdpAddresses(uint32_t *addresses, int count)
{
	int found = 0;
	ifaddrs *first = NULL;
	if (getifaddrs(&first) != 0)
		return 0;
	// Real networks before tunnels, which cannot reach everyone at once
	for (int tunnels = 0; tunnels < 2; tunnels++)
	{
		for (ifaddrs *entry = first; entry && found < count; entry = entry->ifa_next)
		{
			if (entry->ifa_addr && entry->ifa_addr->sa_family == AF_INET && entry->ifa_flags & IFF_UP && !(entry->ifa_flags & IFF_LOOPBACK)
				&& !(entry->ifa_flags & IFF_BROADCAST) == (tunnels == 1))
				addresses[found++] = ((const sockaddr_in *)entry->ifa_addr)->sin_addr.s_addr;
		}
	}
	freeifaddrs(first);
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
	cmsghdr m_header;
	char m_data[CMSG_SPACE(sizeof(in6_pktinfo))];
};

int OpenUdp6(uint16_t port, bool share)
{
	int file = socket(AF_INET6, SOCK_DGRAM, 0);
	if (file < 0)
		return -1;
	fcntl(file, F_SETFD, FD_CLOEXEC);
	fcntl(file, F_SETFL, fcntl(file, F_GETFL) | O_NONBLOCK);
	int yes = 1;
	bool isGood = setsockopt(file, IPPROTO_IPV6, IPV6_V6ONLY, &yes, sizeof(yes)) == 0;
	setsockopt(file, IPPROTO_IPV6, IPV6_RECVPKTINFO, &yes, sizeof(yes));
	if (share)
		setsockopt(file, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
	sockaddr_in6 name = ToSystem(UdpAddress(), port);
	if (isGood && bind(file, (const sockaddr *)&name, sizeof(name)) == 0)
		return file;
	close(file);
	return -1;
}

bool SendUdp6(int file, const void *data, int size, const UdpAddress &address, uint16_t port)
{
	sockaddr_in6 name = ToSystem(address, port);
	if (HasOwn(address))
	{
		OwnAddress own;
		memset(&own, 0, sizeof(own));
		iovec part = { (void *)data, (size_t)size };
		msghdr message;
		memset(&message, 0, sizeof(message));
		message.msg_name = &name;
		message.msg_namelen = sizeof(name);
		message.msg_iov = &part;
		message.msg_iovlen = 1;
		message.msg_control = own.m_data;
		message.msg_controllen = sizeof(own.m_data);
		cmsghdr *header = CMSG_FIRSTHDR(&message);
		header->cmsg_level = IPPROTO_IPV6;
		header->cmsg_type = IPV6_PKTINFO;
		header->cmsg_len = CMSG_LEN(sizeof(in6_pktinfo));
		in6_pktinfo info;
		memset(&info, 0, sizeof(info));
		memcpy(&info.ipi6_addr, address.m_own, 16);
		memcpy(CMSG_DATA(header), &info, sizeof(info));
		if (sendmsg(file, &message, 0) == size)
			return true;		// else the address may be gone, some only last for hours
	}
	return sendto(file, data, size, 0, (const sockaddr *)&name, sizeof(name)) == size;
}

int ReceiveUdp6(int file, void *data, int size, UdpAddress &address, uint16_t &port)
{
	for (;;)
	{
		sockaddr_in6 name;
		OwnAddress own;
		iovec part = { data, (size_t)size };
		msghdr message;
		memset(&message, 0, sizeof(message));
		message.msg_name = &name;
		message.msg_namelen = sizeof(name);
		message.msg_iov = &part;
		message.msg_iovlen = 1;
		message.msg_control = own.m_data;
		message.msg_controllen = sizeof(own.m_data);
		int received = recvmsg(file, &message, 0);
		if (received < 0 && (errno == ECONNREFUSED || errno == EINTR))
			continue;
		if (received < 0)
			return -1;
		address = FromSystem(name);
		port = name.sin6_port;
		for (cmsghdr *header = CMSG_FIRSTHDR(&message); header; header = CMSG_NXTHDR(&message, header))
		{
			if (header->cmsg_level == IPPROTO_IPV6 && header->cmsg_type == IPV6_PKTINFO)
			{
				in6_pktinfo info;
				memcpy(&info, CMSG_DATA(header), sizeof(info));
				memcpy(address.m_own, &info.ipi6_addr, 16);
			}
		}
		return received;
	}
}

void FillRandom(void *data, int size)
{
	for (int done = 0; done < size; done += 256)
	{
		if (getentropy((char *)data + done, size - done < 256 ? size - done : 256) != 0)
			abort();
	}
}
