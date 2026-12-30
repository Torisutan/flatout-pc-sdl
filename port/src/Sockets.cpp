// The part of Winsock that the game uses, on top of Udp.cpp.
//
// The game starts to receive up to five packets ahead and then waits for one of their events ("overlapped"). Here such an operation is only noted;
// WSAWaitForMultipleEvents fills it when a packet has come, and sets its event. Sending never waits.
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include <windows.h>
#include "../../include/Settings.h"
#include "AddressLookup.h"
#include "Tunnel.h"

void SetLastError(DWORD error);		// Threads.cpp. Handles.h has names of unistd.h that are taken by those of Winsock

namespace
{
struct Operation
{
	int m_socket;
	WSABUF m_buffer;
	sockaddr *m_from;
	LPWSAOVERLAPPED m_overlapped;
};
std::mutex s_lock, s_sharedLock;
std::set<int> s_shared;						// other programs may have their port too
std::vector<Operation> s_operations;		// the oldest first
const int MAX_ADDRESSES = 4;				// The game has room for four and does not check it, see docs/RETAIL_BUGS.md

int Receive(int file, void *data, int size, sockaddr *from)
{
	uint32_t address;
	uint16_t port;
	int received = ReceiveTunnel(file, data, size, address, port);
	if (received >= 0 && from)
	{
		sockaddr_in *name = (sockaddr_in *)from;
		memset(name, 0, sizeof(*name));
		name->sin_family = AF_INET;
		name->sin_addr.s_addr = address;
		name->sin_port = port;
	}
	return received;
}

// Gives packets to the operations that wait for one
void Complete()
{
	for (size_t i = 0; i < s_operations.size(); )
	{
		Operation &operation = s_operations[i];
		int size = Receive(operation.m_socket, operation.m_buffer.buf, operation.m_buffer.len, operation.m_from);
		if (size < 0)
		{
			i++;
			continue;
		}
		operation.m_overlapped->InternalHigh = size;
		HANDLE event = operation.m_overlapped->hEvent;
		s_operations.erase(s_operations.begin() + i);
		SetEvent(event);
	}
}
template <class T> void Forget(T isGone)
{
	for (size_t i = s_operations.size(); i-- > 0; )
	{
		if (isGone(s_operations[i]))
			s_operations.erase(s_operations.begin() + i);
	}
}
}

extern "C"
{
int WSAStartup(WORD version, WSADATA *data) { data->wVersion = data->wHighVersion = version; return 0; }
int WSACleanup() { return 0; }
int WSAGetLastError() { return GetLastError(); }

SOCKET socket(int, int, int)
{
	int file = OpenUdp();
	return file < 0 ? INVALID_SOCKET : (SOCKET)file;
}
int closesocket(SOCKET s)
{
	std::lock_guard<std::mutex> lock(s_lock);
	Forget([s](const Operation &operation) { return operation.m_socket == (int)s; });
	CloseTunnel((int)s);
	CloseUdp((int)s);
	std::lock_guard<std::mutex> sharedLock(s_sharedLock);
	s_shared.erase((int)s);
	return 0;
}
int bind(SOCKET s, const sockaddr *address, int)
{
	const sockaddr_in *name = (const sockaddr_in *)address;
	if (!BindUdp((int)s, name->sin_addr.s_addr, name->sin_port))
		return SOCKET_ERROR;
	std::lock_guard<std::mutex> lock(s_sharedLock);
	BindTunnel((int)s, name->sin_port, s_shared.count((int)s) != 0);
	return 0;
}
int setsockopt(SOCKET s, int level, int option, const char *, int)
{
	if (level == SOL_SOCKET && option == SO_REUSEADDR)
	{
		std::lock_guard<std::mutex> lock(s_sharedLock);
		s_shared.insert((int)s);
		return ShareUdp((int)s) ? 0 : SOCKET_ERROR;
	}
	return level == SOL_SOCKET && option == SO_BROADCAST ? 0 : SOCKET_ERROR;	// always allowed
}
// The game only asks whether there is a packet
int select(int, fd_set *read, fd_set *write, fd_set *error, const timeval *time)
{
	if (error)
		error->fd_count = 0;
	if (!read)
		return write ? write->fd_count : 0;
	UINT count = 0;
	for (UINT i = 0; i < read->fd_count; i++)
	{
		int file = (int)read->fd_array[i];
		int files[2] = { file, GetTunnelFile(file) };
		if (WaitUdp(files, files[1] >= 0 ? 2 : 1, time ? time->tv_sec * 1000 + time->tv_usec / 1000 : -1))
			read->fd_array[count++] = read->fd_array[i];
	}
	read->fd_count = count;
	return count + (write ? write->fd_count : 0);
}
int sendto(SOCKET s, const char *data, int size, int, const sockaddr *to, int)
{
	const sockaddr_in *name = (const sockaddr_in *)to;
	return SendTunnel((int)s, data, size, name->sin_addr.s_addr, name->sin_port) ? size : SOCKET_ERROR;
}
int recvfrom(SOCKET s, char *data, int size, int, sockaddr *from, int *)
{
	int received = Receive((int)s, data, size, from);
	SetLastError(received < 0 ? WSAEWOULDBLOCK : 0);
	return received < 0 ? SOCKET_ERROR : received;
}

int WSASendTo(SOCKET s, LPWSABUF buffers, DWORD, LPDWORD done, DWORD, const sockaddr *to, int toSize, LPWSAOVERLAPPED, void *)
{
	int sent = sendto(s, buffers->buf, buffers->len, 0, to, toSize);
	SetLastError(0);
	*done = sent == SOCKET_ERROR ? 0 : sent;
	return sent == SOCKET_ERROR ? SOCKET_ERROR : 0;
}
int WSARecvFrom(SOCKET s, LPWSABUF buffers, DWORD, LPDWORD done, LPDWORD, sockaddr *from, int *, LPWSAOVERLAPPED overlapped, void *)
{
	std::lock_guard<std::mutex> lock(s_lock);
	Complete();		// the older ones come first
	int size = -1;
	bool isFirst = true;
	for (const Operation &operation : s_operations)
		isFirst &= operation.m_socket != (int)s;
	if (isFirst)
		size = Receive((int)s, buffers->buf, buffers->len, from);
	if (size >= 0)
	{
		*done = size;
		return 0;
	}
	s_operations.push_back({ (int)s, *buffers, from, overlapped });
	SetLastError(WSA_IO_PENDING);
	return SOCKET_ERROR;
}
BOOL WSAGetOverlappedResult(SOCKET, LPWSAOVERLAPPED overlapped, LPDWORD done, BOOL, LPDWORD flags)
{
	*done = overlapped->InternalHigh;
	*flags = 0;
	return TRUE;
}

WSAEVENT WSACreateEvent() { return CreateEventA(NULL, TRUE, FALSE, NULL); }
BOOL WSACloseEvent(WSAEVENT event)
{
	std::lock_guard<std::mutex> lock(s_lock);
	Forget([event](const Operation &operation) { return operation.m_overlapped->hEvent == event; });
	return CloseHandle(event);
}
BOOL WSAResetEvent(WSAEVENT event) { return ResetEvent(event); }
DWORD WSAWaitForMultipleEvents(DWORD count, const WSAEVENT *events, BOOL, DWORD time, BOOL)
{
	DWORD start = timeGetTime();
	for (;;)
	{
		int files[64], numFiles = 0;
		{
			std::lock_guard<std::mutex> lock(s_lock);
			Complete();
			for (const Operation &operation : s_operations)
			{
				bool isKnown = numFiles == 64;
				for (int i = 0; i < numFiles; i++)
					isKnown |= files[i] == operation.m_socket;
				if (isKnown)
					continue;
				files[numFiles++] = operation.m_socket;
				const int companion = GetTunnelFile(operation.m_socket);
				if (companion >= 0 && numFiles < 64)
					files[numFiles++] = companion;
			}
		}
		for (DWORD i = 0; i < count; i++)
		{
			if (WaitForSingleObject(events[i], 0) == WAIT_OBJECT_0)
				return WSA_WAIT_EVENT_0 + i;
		}
		if (time != INFINITE && timeGetTime() - start >= time)
			return WSA_WAIT_TIMEOUT;
		WaitUdp(files, numFiles, 1);	// a packet ends it at once, other events are seen a millisecond later
	}
}

int gethostname(char *name, int size) { snprintf(name, size, "localhost"); return 0; }
// Only asked for the addresses of this machine
hostent *gethostbyname(const char *)
{
	static uint32_t addresses[MAX_ADDRESSES];
	static char *list[MAX_ADDRESSES + 1];
	static hostent host = { NULL, NULL, AF_INET, 4, list };
	int count = GetUdpAddresses(addresses, MAX_ADDRESSES);
	for (int i = 0; i <= count; i++)
		list[i] = i < count ? (char *)&addresses[i] : NULL;
	return &host;
}
ULONG inet_addr(const char *text)
{
	unsigned int part[4];
	char end;
	if (sscanf(text, "%u.%u.%u.%u%c", &part[0], &part[1], &part[2], &part[3], &end) != 4 || part[0] > 255 || part[1] > 255 || part[2] > 255 || part[3] > 255)
		return INADDR_NONE;
	return htonl(part[0] << 24 | part[1] << 16 | part[2] << 8 | part[3]);
}
// "1.2.3.4" or "1.2.3.4:5". Everything else goes through a tunnel: names, IPv6, and what has the code of the host behind it
int WSAStringToAddressA(LPSTR text, int, void *, sockaddr *address, int *)
{
	if (!text)		// "-join" without "=ADDRESS"
		return SOCKET_ERROR;
	std::string host = text;
	size_t colon = host.find(':');
	int port = colon == std::string::npos ? 0 : atoi(host.c_str() + colon + 1);
	ULONG number = inet_addr(host.substr(0, colon).c_str());
	if (number == INADDR_NONE || host.find('#') != std::string::npos)
	{
		port = g_settings.m_port;
		number = OpenTunnelTo(text, port);
		if (!number)
			return SOCKET_ERROR;
	}
	if (port < 0 || port > 65535)
		return SOCKET_ERROR;
	sockaddr_in *name = (sockaddr_in *)address;
	name->sin_family = AF_INET;
	name->sin_addr.s_addr = number;
	name->sin_port = htons(port);
	return 0;
}

static const bool SWAP = __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__;
ULONG htonl(ULONG value) { return SWAP ? __builtin_bswap32(value) : value; }
USHORT htons(USHORT value) { return SWAP ? __builtin_bswap16(value) : value; }
}
