// The side of the game for the list of internet games, see include/Internet.h and ListServer.h.
#include <stdio.h>
#include <deque>
#include <vector>
#include <windows.h>
#include "../../include/Internet.h"
#include "../../include/JoinAddress.h"
#include "AddressLookup.h"
#include "ListServer.h"
#include "OptionList.h"
#include "Port.h"
#include "Tunnel.h"

struct InternetGame
{
	uint32_t m_number, m_address;		// the address is that of a tunnel
	uint16_t m_port;
	uint8_t m_way[LIST_GAME_HEAD - LIST_HEAD];	// code and addresses, as they came
	std::vector<uint8_t> m_info;
	uint32_t m_joinTime = 0, m_lastJoinTime = 0;
};
struct OutgoingPacket
{
	ListPacket m_packet;
	uint32_t m_address;
	uint16_t m_port;
};

// The server over IPv4 and over IPv6, each with a tunnel of its own
struct ServerWay
{
	bool m_known, m_isOpen;
	uint32_t m_address;
	uint32_t m_tryTime;
};
const uint32_t RELAY_WAIT = 1500;		// so long only the direct way is tried

static std::mutex s_lock;		// packets arrive in the thread of the network
static std::shared_ptr<AddressLookup> s_server;
static uint32_t s_lookupTime;
static bool s_hasCode;
static uint8_t s_code[LIST_CODE];
static ServerWay s_ways[2];
static uint64_t s_key;
static bool s_open, s_search, s_told, s_heard;
static std::vector<uint8_t> s_info;		// as it was sent last
static uint32_t s_tellTime, s_askTime, s_punchTime;
static int s_numPunches;
static std::vector<InternetGame> s_games;
static std::deque<InternetGame> s_newGames;
static std::deque<OutgoingPacket> s_outgoing;

bool PortHasServer() { return GetServer()[0] != 0; }
void PortSetInternetSearch(bool on)
{
	std::lock_guard<std::mutex> lock(s_lock);
	s_search = on && PortHasServer();
	s_askTime = 0;
	s_games.clear();
	s_newGames.clear();
}
void PortOpenToInternet(bool open) { s_open = open && PortHasServer(); }

// All below have the lock. The address of the server is looked up again when it does not answer, it can have a new one
static bool FindServer()
{
	const uint32_t now = GetClock();
	if (!s_server || (!s_ways[0].m_isOpen && !s_ways[1].m_isOpen && now - s_lookupTime > 60000))
	{
		std::string host;
		int number = LIST_PORT;
		if (!SplitCode(GetServer(), host, number, s_hasCode, s_code) || !(s_server = LookUpAddress(host, number)))
			return false;
		s_lookupTime = now;
		s_ways[0] = s_ways[1] = ServerWay();
		while (!s_key)
			FillRandom(&s_key, sizeof(s_key));
	}
	if (!s_ways[0].m_known && !s_ways[1].m_known)
	{
		std::vector<UdpAddress> addresses[2];
		for (const UdpAddress &address : s_server->GetAll())
			addresses[!address.IsIPv4()].push_back(address);
		for (int i = 0; i < 2; i++)
		{
			if (addresses[i].empty())
				continue;
			s_ways[i].m_known = true;
			s_ways[i].m_address = OpenTunnel(addresses[i], s_hasCode ? s_code : NULL);
			SetTunnelServer(s_ways[i].m_address);
		}
	}
	return s_ways[0].m_known || s_ways[1].m_known;
}

static void Push(const ListPacket &packet, uint32_t address, uint16_t port)
{
	if (s_outgoing.size() < 32)
		s_outgoing.push_back({ packet, address, port });
}

static bool PushToServer(ListPacketType type, uint32_t number = 0, const std::vector<uint8_t> &info = {}, const ServerWay *only = NULL)
{
	if (!FindServer())
		return false;
	for (const ServerWay &way : s_ways)
	{
		if (!way.m_known || (only && only != &way))
			continue;
		ListPacket packet(type, s_key);
		if (type != LIST_CLOSE)
			packet.AddNumber(number, 4);
		packet.Add(info.data(), (int)info.size());
		Push(packet, way.m_address, s_server->m_port);
	}
	return true;
}

// The tunnels only open while something is sent, and nothing arrives before they are
static void OpenServer()
{
	const uint32_t now = GetClock();
	const bool isAsking = s_search && s_askTime && now - s_askTime < 3000;
	if (!s_told && !isAsking)
		return;
	for (ServerWay &way : s_ways)
	{
		if (!way.m_known)
			continue;
		const bool isOpen = IsTunnelOpen(way.m_address);
		if (isOpen ? way.m_isOpen : now - way.m_tryTime < 100)
			continue;
		if (!isOpen && !way.m_tryTime && GetTunnelState(way.m_address) == TUNNEL_SEARCHING && !s_hasCode)
			fprintf(stderr, "server: no code behind its name, so nobody can tell whether the right one answers\n");
		way.m_isOpen = isOpen;
		way.m_tryTime = now | 1;
		if (s_told)
			PushToServer(LIST_HOST, PortGetCarNumber(), s_info, &way);
		if (isAsking)
			PushToServer(LIST_ASK, PortGetCarNumber(), {}, &way);
	}
}

void PortAskInternet()
{
	std::lock_guard<std::mutex> lock(s_lock);
	if (!s_search)
		return;
	if (GetClock() - s_askTime > 1500)		// a new search, it asks several times
		s_heard = false;
	PushToServer(LIST_ASK, PortGetCarNumber());
	s_askTime = GetClock() | 1;
}

bool PortIsServerSilent()
{
	std::lock_guard<std::mutex> lock(s_lock);
	return s_search && !s_heard;
}

void PortTellInternet(const void *info, int size)
{
	std::lock_guard<std::mutex> lock(s_lock);
	OpenServer();
	if (!s_open || !info || size > LIST_MAX_INFO)
	{
		if (s_told)
			PushToServer(LIST_CLOSE);
		s_told = false;
		return;
	}
	std::vector<uint8_t> newInfo(LIST_CODE);
	if (!ReadCode(GetTunnelCode(), newInfo.data()))
		return;
	newInfo.insert(newInfo.end(), (const uint8_t *)info, (const uint8_t *)info + size);
	const uint32_t past = GetClock() - s_tellTime;
	const bool isNew = !s_told || s_info != newInfo;
	if (past < 500 || (!isNew && past < 10000u))
		return;
	if (!PushToServer(LIST_HOST, PortGetCarNumber(), newInfo))
		return;
	s_info = newInfo;
	s_told = true;
	s_tellTime = GetClock();
}

bool PortTakeInternetGame(void *info, int size, unsigned int *address, unsigned short *port)
{
	std::lock_guard<std::mutex> lock(s_lock);
	while (!s_newGames.empty())
	{
		InternetGame game = s_newGames.front();
		s_newGames.pop_front();
		if (game.m_info.size() != (size_t)size)
			continue;
		memcpy(info, game.m_info.data(), size);
		*address = game.m_address;
		*port = game.m_port;
		return true;
	}
	return false;
}

static InternetGame *FindGame(uint32_t address, uint16_t port)
{
	for (InternetGame &game : s_games)
	{
		if (game.m_address == address && game.m_port == port)
			return &game;
	}
	return NULL;
}

bool PortIsInternetGame(unsigned int address, unsigned short port)
{
	std::lock_guard<std::mutex> lock(s_lock);
	return FindGame(address, port) != NULL;
}

void PortJoinInternetGame(unsigned int address, unsigned short port)
{
	std::lock_guard<std::mutex> lock(s_lock);
	InternetGame *game = FindGame(address, port);
	if (!game || IsTunnelOpen(address))
		return;
	const uint32_t now = GetClock();
	if (now - game->m_lastJoinTime > 5000)
		game->m_joinTime = now;
	game->m_lastJoinTime = now;
	PushToServer(LIST_JOIN, game->m_number);
	if (now - game->m_joinTime < RELAY_WAIT)
		return;
	for (const ServerWay &way : s_ways)
	{
		if (!way.m_known || !IsTunnelOpen(way.m_address))
			continue;
		PushToServer(LIST_RELAY, game->m_number, {}, &way);
		break;
	}
}

int PortGetInternetPacket(const void **data, unsigned int *address, unsigned short *port)
{
	static OutgoingPacket current;		// only the thread of the game sends them
	std::lock_guard<std::mutex> lock(s_lock);
	if (s_outgoing.empty())
		return 0;
	current = s_outgoing.front();
	s_outgoing.pop_front();
	*data = current.m_packet.m_data;
	*address = current.m_address;
	*port = current.m_port;
	return current.m_packet.m_size;
}

// The rest of the packet begins with the code, then come both addresses
static bool OpenGame(InternetGame &game, const uint8_t *code)
{
	std::vector<UdpAddress> addresses;
	std::vector<uint16_t> ports;
	const uint8_t *place = code + LIST_CODE;
	uint32_t host;
	uint16_t port;
	memcpy(&host, place, 4);
	memcpy(&port, place + 4, 2);
	if (port)
	{
		addresses.push_back(UdpAddress::FromIPv4(host));
		ports.push_back(port);
	}
	memcpy(&port, place + 22, 2);
	if (port)
	{
		UdpAddress address;
		memcpy(address.m_host, place + 6, 16);
		addresses.push_back(address);
		ports.push_back(port);
	}
	if (addresses.empty())
		return false;
	game.m_address = OpenTunnel(addresses, code, ports);
	game.m_port = ports[0];
	return true;
}

bool PortReceiveInternet(const void *data, int size, unsigned int address, unsigned short port)
{
	if (size < 4 || memcmp(data, "FOLS", 4))
		return false;
	if (size > LIST_MAX_PACKET)
		return true;
	ListPacket packet;
	packet.Add(data, size);
	std::lock_guard<std::mutex> lock(s_lock);
	ServerWay *way = NULL;
	for (ServerWay &other : s_ways)
	{
		if (other.m_known && other.m_address == address)
			way = &other;
	}
	if (!packet.IsValid() || !s_server || !way || port != s_server->m_port || packet.GetKey() != s_key)
		return true;		// a host that opens the way for us, or a stranger
	const uint32_t now = GetClock();
	const uint8_t *rest = packet.m_data + LIST_HEAD;
	switch (packet.GetType())
	{
	case LIST_END:
		s_heard = true;
		break;
	case LIST_WAY:
		if (size != LIST_HEAD + 8)
			break;
		for (const InternetGame &game : s_games)
		{
			if (game.m_number == (uint32_t)packet.GetNumber(LIST_HEAD, 4) && game.m_lastJoinTime && now - game.m_lastJoinTime < 5000)
				AddTunnelRelay(game.m_address, way->m_address, (uint32_t)packet.GetNumber(LIST_HEAD + 4, 4));
		}
		break;
	case LIST_GAME:
	{
		if (!s_search || size <= LIST_GAME_HEAD || s_newGames.size() >= (size_t)LIST_MAX_GAMES)
			break;
		s_heard = true;
		InternetGame game;
		game.m_number = (uint32_t)packet.GetNumber(LIST_HEAD, 4);
		memcpy(game.m_way, rest, sizeof(game.m_way));
		game.m_info.assign(rest + LIST_GAME_HEAD - LIST_HEAD, rest + size - LIST_HEAD);
		size_t i = 0;
		while (i < s_games.size() && s_games[i].m_number != game.m_number)
			i++;
		if (i < s_games.size() && !memcmp(s_games[i].m_way, game.m_way, sizeof(game.m_way)))
		{
			game.m_address = s_games[i].m_address;
			game.m_port = s_games[i].m_port;
			game.m_joinTime = s_games[i].m_joinTime;
			game.m_lastJoinTime = s_games[i].m_lastJoinTime;
		}
		else if (!OpenGame(game, rest + 4) || (i == s_games.size() && i >= 200))
			break;
		if (i == s_games.size())
			s_games.push_back(game);
		else
			s_games[i] = game;
		s_newGames.push_back(game);
		break;
	}
	case LIST_VISITOR:
	{
		if (!s_told || size != LIST_HEAD + 18)
			break;
		if (now - s_punchTime >= 1000)
		{
			s_punchTime = now;
			s_numPunches = 0;
		}
		if (++s_numPunches > 24)
			break;
		UdpAddress visitor;
		uint16_t visitorPort;
		memcpy(visitor.m_host, rest, 16);
		memcpy(&visitorPort, rest + 16, 2);
		Push(ListPacket(LIST_PUNCH, 0), GetListAddress(visitor), visitorPort);
		break;
	}
	}
	return true;
}
