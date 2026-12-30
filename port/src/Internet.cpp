// The side of the game for the list of internet games, see include/Internet.h and ListServer.h.
#include <deque>
#include <vector>
#include <windows.h>
#include "../../include/Internet.h"
#include "../../include/JoinAddress.h"
#include "AddressLookup.h"
#include "ListServer.h"
#include "OptionList.h"
#include "Port.h"

struct InternetGame
{
	uint32_t m_number, m_address;
	uint16_t m_port;
	std::vector<uint8_t> m_info;
};
struct OutgoingPacket
{
	ListPacket m_packet;
	uint32_t m_address;
	uint16_t m_port;
};

static std::mutex s_lock;		// packets arrive in the thread of the network
static std::shared_ptr<AddressLookup> s_server;
static uint32_t s_lookupTime;
static uint64_t s_key, s_cookie;
static bool s_open, s_search, s_told;
static std::vector<uint8_t> s_info;		// as it was sent last
static uint32_t s_tellTime, s_askTime, s_cookieTime, s_punchTime;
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
static bool FindServer(uint32_t &address, uint16_t &port)
{
	const uint32_t now = GetClock();
	if (!s_server || (!s_cookie && now - s_lookupTime > 60000))
	{
		std::string host;
		int number = LIST_PORT;
		if (!SplitAddress(GetServer(), host, number) || !(s_server = LookUpAddress(host, number)))
			return false;
		s_lookupTime = now;
		if (!s_key)
		{
			s_key = (uint64_t)(uint32_t)PortMixNumber(0x5bd1e995) << 32;
			s_key |= (uint32_t)PortMixNumber((int)(s_key >> 32)) | 1;
		}
	}
	return s_server->Get(address, port);
}

static void Push(const ListPacket &packet, uint32_t address, uint16_t port)
{
	if (s_outgoing.size() < 32)
		s_outgoing.push_back({ packet, address, port });
}

static bool PushToServer(ListPacketType type, uint32_t number = 0, const std::vector<uint8_t> &info = {})
{
	uint32_t address;
	uint16_t port;
	if (!FindServer(address, port))
		return false;
	ListPacket packet(type, s_key, s_cookie);
	if (type != LIST_CLOSE)
		packet.AddNumber(number, 4);
	packet.Add(info.data(), (int)info.size());
	Push(packet, address, port);
	return true;
}

void PortAskInternet()
{
	std::lock_guard<std::mutex> lock(s_lock);
	if (s_search && PushToServer(LIST_ASK, PortGetCarNumber()))
		s_askTime = GetClock() | 1;
}

void PortTellInternet(const void *info, int size)
{
	std::lock_guard<std::mutex> lock(s_lock);
	if (!s_open || !info || size > LIST_MAX_INFO)
	{
		if (s_told)
			PushToServer(LIST_CLOSE);
		s_told = false;
		return;
	}
	const uint8_t *bytes = (const uint8_t *)info;
	const uint32_t past = GetClock() - s_tellTime;
	const bool isNew = !s_told || s_info.size() != (size_t)size || memcmp(s_info.data(), bytes, size);
	if (past < 500 || (!isNew && past < (s_cookie ? 10000u : 2000u)))
		return;
	std::vector<uint8_t> newInfo(bytes, bytes + size);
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

static const InternetGame *FindGame(uint32_t address, uint16_t port)
{
	for (const InternetGame &game : s_games)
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
	if (const InternetGame *game = FindGame(address, port))
		PushToServer(LIST_JOIN, game->m_number);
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

bool PortReceiveInternet(const void *data, int size, unsigned int address, unsigned short port)
{
	if (size < 4 || memcmp(data, "FOLS", 4))
		return false;
	if (size > LIST_MAX_PACKET)
		return true;
	ListPacket packet;
	packet.Add(data, size);
	std::lock_guard<std::mutex> lock(s_lock);
	uint32_t serverAddress;
	uint16_t serverPort;
	if (!packet.IsValid() || !s_server || !s_server->Get(serverAddress, serverPort) || address != serverAddress || port != serverPort || packet.GetKey() != s_key)
		return true;		// a host that opens the way for us, or a stranger
	const uint32_t now = GetClock();
	const uint8_t *rest = packet.m_data + LIST_HEAD;
	switch (packet.GetType())
	{
	case LIST_COOKIE:
		if (s_cookie && now - s_cookieTime < 200)
			break;
		s_cookie = packet.GetCookie();
		s_cookieTime = now;
		if (s_told)
			PushToServer(LIST_HOST, PortGetCarNumber(), s_info);
		if (s_search && s_askTime && now - s_askTime < 3000)
			PushToServer(LIST_ASK, PortGetCarNumber());
		break;
	case LIST_GAME:
	{
		if (!s_search || size <= LIST_HEAD + 10 || s_newGames.size() >= (size_t)LIST_MAX_GAMES)
			break;
		InternetGame game;
		game.m_number = (uint32_t)packet.GetNumber(LIST_HEAD, 4);
		memcpy(&game.m_address, rest + 4, 4);
		memcpy(&game.m_port, rest + 8, 2);
		game.m_info.assign(rest + 10, (const uint8_t *)packet.m_data + size);
		size_t i = 0;
		while (i < s_games.size() && (s_games[i].m_address != game.m_address || s_games[i].m_port != game.m_port))
			i++;
		if (i == s_games.size())
		{
			if (s_games.size() >= 200)
				break;
			s_games.push_back(game);
		}
		else
			s_games[i] = game;
		s_newGames.push_back(game);
		break;
	}
	case LIST_VISITOR:
	{
		if (!s_told || size != LIST_HEAD + 6)
			break;
		if (now - s_punchTime >= 1000)
		{
			s_punchTime = now;
			s_numPunches = 0;
		}
		if (++s_numPunches > 24)
			break;
		uint32_t visitor;
		uint16_t visitorPort;
		memcpy(&visitor, rest, 4);
		memcpy(&visitorPort, rest + 4, 2);
		Push(ListPacket(LIST_PUNCH, 0, 0), visitor, visitorPort);
		break;
	}
	}
	return true;
}
