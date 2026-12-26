// The network. Not there yet: opening a socket fails, so the game plays without.
#include <windows.h>

extern "C"
{
SOCKET socket(int, int, int) { return INVALID_SOCKET; }
int closesocket(SOCKET) { return 0; }
int bind(SOCKET, const sockaddr *, int) { return SOCKET_ERROR; }
int select(int, fd_set *, fd_set *, fd_set *, const timeval *) { return 0; }
int sendto(SOCKET, const char *, int, int, const sockaddr *, int) { return SOCKET_ERROR; }
int recvfrom(SOCKET, char *, int, int, sockaddr *, int *) { return SOCKET_ERROR; }
int setsockopt(SOCKET, int, int, const char *, int) { return SOCKET_ERROR; }
hostent *gethostbyname(const char *) { return NULL; }
int gethostname(char *, int) { return SOCKET_ERROR; }
ULONG inet_addr(const char *) { return INADDR_NONE; }
static const bool SWAP = __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__;
ULONG htonl(ULONG value) { return SWAP ? __builtin_bswap32(value) : value; }
USHORT htons(USHORT value) { return SWAP ? __builtin_bswap16(value) : value; }
int WSAStartup(WORD version, WSADATA *data) { data->wVersion = data->wHighVersion = version; return 0; }
int WSACleanup() { return 0; }
int WSAGetLastError() { return WSAEWOULDBLOCK; }
WSAEVENT WSACreateEvent() { return CreateEventA(NULL, TRUE, FALSE, NULL); }
BOOL WSACloseEvent(WSAEVENT event) { return CloseHandle(event); }
BOOL WSAResetEvent(WSAEVENT event) { return ResetEvent(event); }
BOOL WSAGetOverlappedResult(SOCKET, LPWSAOVERLAPPED, LPDWORD, BOOL, LPDWORD) { return FALSE; }
DWORD WSAWaitForMultipleEvents(DWORD, const WSAEVENT *events, BOOL, DWORD time, BOOL) { return WaitForSingleObject(events[0], time) == WAIT_OBJECT_0 ? WSA_WAIT_EVENT_0 : WSA_WAIT_TIMEOUT; }
int WSARecvFrom(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD, sockaddr *, int *, LPWSAOVERLAPPED, void *) { return SOCKET_ERROR; }
int WSASendTo(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr *, int, LPWSAOVERLAPPED, void *) { return SOCKET_ERROR; }
int WSAStringToAddressA(LPSTR, int, void *, sockaddr *, int *) { return SOCKET_ERROR; }
}
