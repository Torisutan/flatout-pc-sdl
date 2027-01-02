// What the game and flatout-server (port/server/Server.cpp) say to each other. All of it goes through a tunnel (Tunnel.h), in which the server is the host: nobody else can read or
// change it, and the handshake shows that the game really is where it says. Without a code behind the name of the server the game cannot tell whether the right server answers.
// A packet has a head of 16 bytes: "FOLS", version, type, two bytes that are 0, key. The key is a random number of the game. Numbers have their lowest byte first, addresses are as in
// the network.
//
// A game speaks to the server over IPv4 and over IPv6, each with a tunnel of its own, as far as it has both. The key says that both are the same game.
// The code of a host is that of Tunnel.h: whoever joins only gets connected to the owner of it.
#ifndef PORT_LISTSERVER_H
#define PORT_LISTSERVER_H
#include <stdint.h>
#include <string.h>

const int LIST_PORT = 23760, LIST_VERSION = 3;
const int LIST_HEAD = 16, LIST_MAX_INFO = 160, LIST_CODE = 10, LIST_GAME_HEAD = LIST_HEAD + 4 + LIST_CODE + 6 + 18, LIST_MAX_PACKET = LIST_GAME_HEAD + LIST_MAX_INFO;
const int LIST_MAX_GAMES = 40;		// that one question gets
enum ListPacketType : uint8_t
{
	LIST_HOST = 1,		// kind (4), code of the host (10), information about the game: comes every 10 seconds, after 30 seconds without it the game is gone
	LIST_CLOSE,			// the game is over or begins
	LIST_ASK,			// kind (4): which games are there of the same kind
	LIST_JOIN,			// number of the game (4): its host shall open the way, for the address that this comes from
	LIST_PUNCH,			// from the host to the visitor, the only one outside of a tunnel. Only the routers need it, it says nothing
	LIST_RELAY,			// number of the game (4): the direct way does not work, the server shall pass the packets on
	LIST_HEARD = 0x81,	// the answer to LIST_HOST
	LIST_GAME,			// number (4), code (10), IPv4 address (4), port (2), IPv6 address (16), port (2), information. Port 0: it does not have this one
	LIST_END,			// after the games: that was the list, it can be empty
	LIST_VISITOR,		// address (16, IPv4 as ::ffff:), port (2): somebody wants to join
	LIST_WAY			// the answer to LIST_RELAY: number of the game (4), number for the packets (4), see Tunnel.h
};

struct ListPacket
{
	uint8_t m_data[LIST_MAX_PACKET];
	int m_size;

	ListPacket() : m_size(0) {}
	ListPacket(ListPacketType type, uint64_t key) : m_size(0)
	{
		const uint8_t start[8] = { 'F', 'O', 'L', 'S', LIST_VERSION, type, 0, 0 };
		Add(start, 8);
		AddNumber(key, 8);
	}
	void Add(const void *data, int size)
	{
		if (size > 0)
			memcpy(m_data + m_size, data, size);
		m_size += size;
	}
	void AddNumber(uint64_t number, int size)
	{
		for (int i = 0; i < size; i++)
			m_data[m_size++] = (uint8_t)(number >> 8 * i);
	}
	uint64_t GetNumber(int position, int size) const
	{
		uint64_t number = 0;
		for (int i = 0; i < size; i++)
			number |= (uint64_t)m_data[position + i] << 8 * i;
		return number;
	}
	bool IsValid() const { return m_size >= LIST_HEAD && !memcmp(m_data, "FOLS", 4) && m_data[4] == LIST_VERSION; }
	int GetType() const { return m_data[5]; }
	uint64_t GetKey() const { return GetNumber(8, 8); }
};

#endif
