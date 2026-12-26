// The part of Winsock that the game uses. The layouts of sockaddr and sockaddr_in are those of Windows, port/src/Sockets.cpp converts them.
#ifndef PORT_WINSOCK2_H
#define PORT_WINSOCK2_H

#include <windows.h>

#define fd_set PortFdSet
#define timeval PortTimeval
#undef FD_SETSIZE
#undef FD_ZERO
#undef FD_SET

typedef UINT_PTR SOCKET;
typedef HANDLE WSAEVENT;
typedef OVERLAPPED WSAOVERLAPPED;
typedef WSAOVERLAPPED *LPWSAOVERLAPPED;
struct WSADATA { WORD wVersion, wHighVersion; };
struct WSABUF { ULONG len; char *buf; };
typedef WSABUF *LPWSABUF;
struct in_addr { union { struct { BYTE s_b1, s_b2, s_b3, s_b4; } S_un_b; ULONG S_addr; } S_un; };
#define s_addr S_un.S_addr
struct sockaddr { WORD sa_family; char sa_data[14]; };
struct sockaddr_in { SHORT sin_family; USHORT sin_port; in_addr sin_addr; char sin_zero[8]; };
typedef sockaddr SOCKADDR;
typedef sockaddr_in SOCKADDR_IN;
typedef sockaddr *LPSOCKADDR;
struct hostent { char *h_name; char **h_aliases; SHORT h_addrtype, h_length; char **h_addr_list; };
#define h_addr h_addr_list[0]
struct timeval { LONG tv_sec, tv_usec; };
#define FD_SETSIZE 64
struct fd_set { UINT fd_count; SOCKET fd_array[FD_SETSIZE]; };
#define FD_ZERO(set) ((set)->fd_count = 0)
#define FD_SET(socket, set) ((set)->fd_array[(set)->fd_count++] = (socket))

#define INVALID_SOCKET ((SOCKET)~0)
#define SOCKET_ERROR (-1)
#define AF_INET 2
#define SOCK_DGRAM 2
#define IPPROTO_IP 0
#define IPPROTO_UDP 17
#define SOL_SOCKET 0xFFFF
#define SO_BROADCAST 0x20
#define SO_REUSEADDR 0x4
#define INADDR_ANY 0
#define INADDR_BROADCAST 0xFFFFFFFF
#define INADDR_NONE 0xFFFFFFFF
#define WSA_IO_PENDING 997
#define WSA_WAIT_EVENT_0 0
#define WSA_WAIT_TIMEOUT 258
#define WSA_WAIT_FAILED 0xFFFFFFFF
#define WSA_INFINITE 0xFFFFFFFF
#define WSAEWOULDBLOCK 10035
#define WSAECONNRESET 10054

extern "C"
{
#define socket PortSocket
#define bind PortBind
#define select PortSelect
#define sendto PortSendto
#define recvfrom PortRecvfrom
#define setsockopt PortSetsockopt
#define gethostbyname PortGethostbyname
#define gethostname PortGethostname
#define inet_addr PortInetAddr
#define htonl PortHtonl
#define htons PortHtons
#define ntohl PortHtonl
#define ntohs PortHtons
SOCKET socket(int family, int type, int protocol);
int closesocket(SOCKET s);
int bind(SOCKET s, const sockaddr *address, int size);
int select(int unused, fd_set *read, fd_set *write, fd_set *error, const timeval *time);
int sendto(SOCKET s, const char *data, int size, int flags, const sockaddr *to, int toSize);
int recvfrom(SOCKET s, char *data, int size, int flags, sockaddr *from, int *fromSize);
int setsockopt(SOCKET s, int level, int option, const char *value, int size);
hostent *gethostbyname(const char *name);
int gethostname(char *name, int size);
ULONG inet_addr(const char *text);
ULONG htonl(ULONG value);
USHORT htons(USHORT value);
int WSAStartup(WORD version, WSADATA *data);
int WSACleanup();
int WSAGetLastError();
WSAEVENT WSACreateEvent();
BOOL WSACloseEvent(WSAEVENT event);
BOOL WSAResetEvent(WSAEVENT event);
BOOL WSAGetOverlappedResult(SOCKET s, LPWSAOVERLAPPED overlapped, LPDWORD done, BOOL wait, LPDWORD flags);
DWORD WSAWaitForMultipleEvents(DWORD count, const WSAEVENT *events, BOOL all, DWORD time, BOOL alertable);
int WSARecvFrom(SOCKET s, LPWSABUF buffers, DWORD count, LPDWORD done, LPDWORD flags, sockaddr *from, int *fromSize, LPWSAOVERLAPPED overlapped, void *routine);
int WSASendTo(SOCKET s, LPWSABUF buffers, DWORD count, LPDWORD done, DWORD flags, const sockaddr *to, int toSize, LPWSAOVERLAPPED overlapped, void *routine);
int WSAStringToAddressA(LPSTR text, int family, void *protocol, sockaddr *address, int *size);
}
#define WSAStringToAddress WSAStringToAddressA

#endif
