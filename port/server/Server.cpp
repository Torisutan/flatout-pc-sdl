// flatout-server: the list of internet games. Hosts tell it about their game, players ask for the list, and when somebody joins, the server tells the host the address, so that
// both send at once and their routers let the packets in. The race itself does not go over the server. It keeps nothing on the disk and writes no addresses down.
//   flatout-server [PORT]
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <map>
#include <unordered_map>
#include "../src/ListServer.h"
#include "../src/Udp.h"

const size_t MAX_GAMES = 1000, MAX_ASKERS = 50000;
const int MAX_GAMES_OF_ADDRESS = 8, MAX_PACKETS = 60, MAX_LISTS = 6;		// of one address in a second
const int64_t LIFETIME = 30000, COOKIE_TIME = 300000;

struct Place
{
	UdpAddress m_address;
	uint16_t m_port = 0;
	int64_t m_time = -LIFETIME - 1;
};
struct Game
{
	Place m_places[2];		// IPv4, IPv6
	uint8_t m_code[LIST_CODE];
	uint32_t m_kind;
	uint64_t m_key;
	int64_t m_time;
	uint8_t m_info[LIST_MAX_INFO];
	int m_infoSize;
};
struct Asker
{
	int m_packets = 0, m_lists = 0;
};

static int s_files[2] = { -1, -1 };		// IPv4, IPv6
static uint64_t s_secret[2];
static std::map<uint32_t, Game> s_games;		// by number, the oldest first
static std::unordered_map<uint64_t, Asker> s_askers;	// of this second
static uint32_t s_lastNumber;

static int64_t GetTime()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static uint64_t Turn(uint64_t value, int bits) { return value << bits | value >> (64 - bits); }

// SipHash-2-4 of three numbers
static uint64_t Hash(uint64_t first, uint64_t second, uint64_t third)
{
	uint64_t a = s_secret[0] ^ 0x736f6d6570736575ull, b = s_secret[1] ^ 0x646f72616e646f6dull, c = s_secret[0] ^ 0x6c7967656e657261ull, d = s_secret[1] ^ 0x7465646279746573ull;
	auto mix = [&](int count) {
		while (count--)
		{
			a += b; b = Turn(b, 13) ^ a; a = Turn(a, 32);
			c += d; d = Turn(d, 16) ^ c;
			a += d; d = Turn(d, 21) ^ a;
			c += b; b = Turn(b, 17) ^ c; c = Turn(c, 32);
		}
	};
	for (uint64_t part : { first, second, third, (uint64_t)24 << 56 })
	{
		d ^= part;
		mix(2);
		a ^= part;
	}
	c ^= 0xFF;
	mix(4);
	return a ^ b ^ c ^ d;
}

static uint64_t GetHalf(const UdpAddress &address, int half)
{
	uint64_t number;
	memcpy(&number, address.m_host + 8 * half, 8);
	return number;
}
static uint64_t GetCookie(const UdpAddress &address, uint16_t port, int64_t period) { return Hash(GetHalf(address, 0), GetHalf(address, 1), (uint64_t)period << 16 | port); }
// Whom the limits are for. With IPv6 a home has at least 2^64 addresses
static uint64_t GetOwner(const UdpAddress &address) { return address.IsIPv4() ? address.GetIPv4() : GetHalf(address, 0); }

static void Send(const ListPacket &packet, const UdpAddress &address, uint16_t port)
{
	if (address.IsIPv4())
		SendUdp(s_files[0], packet.m_data, packet.m_size, address.GetIPv4(), port);
	else
		SendUdp6(s_files[1], packet.m_data, packet.m_size, address, port);
}

// The key is only known to the game itself
static std::map<uint32_t, Game>::iterator FindGame(uint64_t key)
{
	auto game = s_games.begin();
	while (game != s_games.end() && game->second.m_key != key)
		++game;
	return game;
}

static void Host(const ListPacket &packet, const UdpAddress &address, uint16_t port, int64_t now)
{
	int infoSize = packet.m_size - LIST_HEAD - 4 - LIST_CODE;
	if (infoSize < 1 || infoSize > LIST_MAX_INFO)
		return;
	const int kind = !address.IsIPv4();
	auto place = FindGame(packet.GetKey());
	if (place == s_games.end())
	{
		int count = 0;
		for (const auto &other : s_games)
			count += now - other.second.m_places[kind].m_time <= LIFETIME && GetOwner(other.second.m_places[kind].m_address) == GetOwner(address);
		if (count >= MAX_GAMES_OF_ADDRESS || s_games.size() >= MAX_GAMES)
			return;
		place = s_games.emplace(++s_lastNumber, Game()).first;
	}
	Game &game = place->second;
	game.m_places[kind].m_address = address;
	game.m_places[kind].m_port = port;
	game.m_places[kind].m_time = now;
	game.m_kind = (uint32_t)packet.GetNumber(LIST_HEAD, 4);
	game.m_key = packet.GetKey();
	game.m_time = now;
	memcpy(game.m_code, packet.m_data + LIST_HEAD + 4, LIST_CODE);
	game.m_infoSize = infoSize;
	memcpy(game.m_info, packet.m_data + LIST_HEAD + 4 + LIST_CODE, infoSize);
}

static void Answer(const ListPacket &packet, const UdpAddress &address, uint16_t port, int64_t now)
{
	if (!packet.IsValid())
		return;
	if (s_askers.size() >= MAX_ASKERS && !s_askers.count(GetOwner(address)))
		return;
	Asker &asker = s_askers[GetOwner(address)];
	if (++asker.m_packets > MAX_PACKETS)
		return;
	const int64_t period = now / COOKIE_TIME;
	const uint64_t cookie = GetCookie(address, port, period);
	if (packet.GetCookie() != cookie && packet.GetCookie() != GetCookie(address, port, period - 1))
	{
		Send(ListPacket(LIST_COOKIE, packet.GetKey(), cookie), address, port);		// never more than the question has
		return;
	}
	const uint32_t number = packet.m_size >= LIST_HEAD + 4 ? (uint32_t)packet.GetNumber(LIST_HEAD, 4) : 0;
	switch (packet.GetType())
	{
	case LIST_HOST:
		Host(packet, address, port, now);
		break;
	case LIST_CLOSE:
	{
		auto game = FindGame(packet.GetKey());
		if (game != s_games.end())
			s_games.erase(game);
		break;
	}
	case LIST_ASK:
	{
		if (++asker.m_lists > MAX_LISTS)
			break;
		int count = 0;
		for (const auto &entry : s_games)
		{
			const Game &game = entry.second;
			if (game.m_kind != number || now - game.m_time > LIFETIME)
				continue;
			ListPacket answer(LIST_GAME, packet.GetKey(), cookie);
			answer.AddNumber(entry.first, 4);
			answer.Add(game.m_code, LIST_CODE);
			for (int i = 0; i < 2; i++)
			{
				const Place &place = game.m_places[i];
				static const uint8_t NOTHING[18] = {};
				if (now - place.m_time > LIFETIME)
				{
					answer.Add(NOTHING, i ? 18 : 6);
					continue;
				}
				answer.Add(i ? place.m_address.m_host : place.m_address.m_host + 12, i ? 16 : 4);
				answer.Add(&place.m_port, 2);
			}
			answer.Add(game.m_info, game.m_infoSize);
			Send(answer, address, port);
			if (++count == LIST_MAX_GAMES)
				break;
		}
		Send(ListPacket(LIST_END, packet.GetKey(), cookie), address, port);
		break;
	}
	case LIST_JOIN:
	{
		auto game = s_games.find(number);
		if (game == s_games.end())
			break;
		const Place &place = game->second.m_places[!address.IsIPv4()];
		if (now - place.m_time > LIFETIME)
			break;
		ListPacket visitor(LIST_VISITOR, game->second.m_key, 0);
		visitor.Add(address.m_host, 16);
		visitor.Add(&port, 2);
		Send(visitor, place.m_address, place.m_port);
		break;
	}
	}
}

int main(int count, char **arguments)
{
	const int port = count > 1 ? atoi(arguments[1]) : LIST_PORT;
	s_files[0] = OpenUdp();
	const uint16_t networkPort = (uint16_t)((port & 0xFF) << 8 | port >> 8);
	const uint16_t test = 1;
	const bool lowFirst = *(const uint8_t *)&test == 1;
	if (port < 1 || port > 65535 || s_files[0] < 0 || !BindUdp(s_files[0], 0, lowFirst ? networkPort : (uint16_t)port))
	{
		fprintf(stderr, "flatout-server [PORT]: cannot use UDP port %d\n", port);
		return 1;
	}
	s_files[1] = OpenUdp6(lowFirst ? networkPort : (uint16_t)port, false);
	FillRandom(s_secret, sizeof(s_secret));
	printf("flatout-server: UDP port %d, %s\n", port, s_files[1] >= 0 ? "IPv4 and IPv6" : "IPv4");
	fflush(stdout);
	int64_t second = 0;
	size_t shown = 0;
	for (;;)
	{
		WaitUdp(s_files, s_files[1] >= 0 ? 2 : 1, 1000);
		const int64_t now = GetTime();
		if (now / 1000 != second)
		{
			second = now / 1000;
			s_askers.clear();
			for (auto game = s_games.begin(); game != s_games.end(); )
				game = now - game->second.m_time > LIFETIME ? s_games.erase(game) : std::next(game);
			if (s_games.size() != shown)
			{
				shown = s_games.size();
				printf("games: %d\n", (int)shown);
				fflush(stdout);
			}
		}
		ListPacket packet;
		UdpAddress address;
		uint32_t host;
		uint16_t from;
		for (int i = 0; i < 500 && (packet.m_size = ReceiveUdp(s_files[0], packet.m_data, sizeof(packet.m_data), host, from)) >= 0; i++)
			Answer(packet, UdpAddress::FromIPv4(host), from, now);
		for (int i = 0; i < 500 && s_files[1] >= 0 && (packet.m_size = ReceiveUdp6(s_files[1], packet.m_data, sizeof(packet.m_data), address, from)) >= 0; i++)
			Answer(packet, address, from, now);
	}
}
