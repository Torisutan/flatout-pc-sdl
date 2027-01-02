// Encrypted connections between two copies of the port, over IPv4 or IPv6, below the network code of the game. That one only knows IPv4 addresses: whoever is at the
// other end of a tunnel gets one of 240.0.0.0/4, which exist nowhere. What is sent there is sealed, and what comes out of a tunnel seems to come from there. Everything else goes through
// as it is, so the original and older versions can still play in the local network.
//
// Packets, all begin with "FOTU", version, type, two bytes that are 0:
//   ASK     number (8), zeros up to 64 bytes: who are you? Never shorter than the answer
//   KEY     the same number, public key of the host (32)
//   OPEN    number of the connection (4), 4 zeros, first message of the handshake (48). The 16 bytes before that are its prologue
//   ANSWER  the same number, 4 zeros, second message (48)
//   DATA    the same number, counter (8), the sealed packet of the game and its tag (16). Empty: only says that the connection stands
// A tunnel to flatout-server can also carry the packets of another tunnel, when two routers do not let the two sides speak directly. Inside of it such a packet has "FORL" and a number
// of the server (4) before it. It stays sealed for the other side, so the server passes on what it cannot read.
// The code of a host is the beginning of a hash of its public key. A guest who has it cannot end up with somebody else.
#ifndef PORT_TUNNEL_H
#define PORT_TUNNEL_H
#include <string>
#include <vector>
#include "Udp.h"

const int CODE_SIZE = 10;		// 80 bits, 16 letters
enum TunnelState
{
	TUNNEL_SEARCHING,		// nobody has answered yet
	TUNNEL_WRONG_CODE,		// somebody has, but with another key
	TUNNEL_KNOWN			// the key is there
};

// For the host: nobody gets an answer before. The key is secret
void SetTunnelKey(const uint8_t *secretKey);
void SetTunnelHost(bool isHost);
std::string GetTunnelCode();		// "K7QM-2XPA-9RTD-4HWE"
std::string WriteCode(const uint8_t *code);
bool ReadCode(const std::string &text, uint8_t *code);	// small letters and other places of the "-" are right too

// For the guest: returns the address for the game. All addresses are tried, the first one that answers is taken. Without a code any key is right.
// Behind routers each address can have a port of its own, else it is the one that the game sends to
uint32_t OpenTunnel(const std::vector<UdpAddress> &addresses, const uint8_t *code, const std::vector<uint16_t> &ports = {});
TunnelState GetTunnelState(uint32_t address);
bool IsTunnel(uint32_t address);
bool IsTunnelOpen(uint32_t address);
bool GetTunnelPlace(uint32_t address, UdpAddress &place, uint16_t &port);	// where the other side really is. False: it is not known, or behind the server
// The tunnel leads to the server, and packets of other tunnels may come out of it
void SetTunnelServer(uint32_t address);
// One more way to the host: over this server, which has given the number. The direct ones are still tried, and taken as soon as they work
void AddTunnelRelay(uint32_t address, uint32_t server, uint32_t number);
// For the server. mayCome: whose packets are looked at at all
void SetTunnelLimits(int guests, int questions, bool (*mayCome)(const UdpAddress &address));
const int RELAY_HEAD = 8;
// For the empty packets that open the way for a visitor: what the game has to use for an address. For IPv6 it is one of those above, and only packets of ListServer.h go there
uint32_t GetListAddress(const UdpAddress &address);

// As those of Udp.h, for a socket of the game. Its companion has the same port for IPv6
void BindTunnel(int file, uint16_t port, bool share);
void CloseTunnel(int file);
int GetTunnelFile(int file);		// the companion, -1: there is none
bool SendTunnel(int file, const void *data, int size, uint32_t address, uint16_t port);
int ReceiveTunnel(int file, void *data, int size, uint32_t &address, uint16_t &port);

#endif
