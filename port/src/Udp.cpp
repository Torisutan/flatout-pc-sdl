// UDP with the sockets of POSIX.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <poll.h>
#include <string.h>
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
