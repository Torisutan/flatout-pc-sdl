// flatout-server: the list of internet games. Hosts tell it about their game, players ask for the list, and when somebody joins, the server tells the host the address, so that
// both send at once and their routers let the packets in. The race itself does not go over the server. It keeps nothing on the disk and writes no addresses down.
//   flatout-server [PORT]
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <map>
#include <random>
#include <unordered_map>
#include "../src/ListServer.h"
#include "../src/Udp.h"

const size_t MAX_GAMES = 1000, MAX_ASKERS = 50000;
const int MAX_GAMES_OF_ADDRESS = 8, MAX_PACKETS = 60, MAX_LISTS = 6;		// of one address in a second
const int64_t LIFETIME = 30000, COOKIE_TIME = 300000;

struct Game
{
	uint32_t m_address;
	uint16_t m_port;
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

static int s_file;
static uint64_t s_secret[2];
static std::map<uint32_t, Game> s_games;		// by number, the oldest first
static std::unordered_map<uint32_t, Asker> s_askers;	// of this second
static uint32_t s_lastNumber;

static int64_t GetTime()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static uint64_t Turn(uint64_t value, int bits) { return value << bits | value >> (64 - bits); }

// SipHash-2-4 of two numbers
static uint64_t Hash(uint64_t first, uint64_t second)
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
	for (uint64_t part : { first, second, (uint64_t)16 << 56 })
	{
		d ^= part;
		mix(2);
		a ^= part;
	}
	c ^= 0xFF;
	mix(4);
	return a ^ b ^ c ^ d;
}

static uint64_t GetCookie(uint32_t address, uint16_t port, int64_t period) { return Hash((uint64_t)address << 16 | port, (uint64_t)period); }
static void Send(const ListPacket &packet, uint32_t address, uint16_t port) { SendUdp(s_file, packet.m_data, packet.m_size, address, port); }

static std::map<uint32_t, Game>::iterator FindGame(uint32_t address, uint16_t port)
{
	auto game = s_games.begin();
	while (game != s_games.end() && (game->second.m_address != address || game->second.m_port != port))
		++game;
	return game;
}

static void Host(const ListPacket &packet, uint32_t address, uint16_t port, int64_t now)
{
	int infoSize = packet.m_size - LIST_HEAD - 4;
	if (infoSize < 1 || infoSize > LIST_MAX_INFO)
		return;
	auto place = FindGame(address, port);
	if (place == s_games.end())
	{
		int count = 0;
		for (const auto &other : s_games)
			count += other.second.m_address == address;
		if (count >= MAX_GAMES_OF_ADDRESS || s_games.size() >= MAX_GAMES)
			return;
		place = s_games.emplace(++s_lastNumber, Game()).first;
	}
	Game &game = place->second;
	game.m_address = address;
	game.m_port = port;
	game.m_kind = (uint32_t)packet.GetNumber(LIST_HEAD, 4);
	game.m_key = packet.GetKey();
	game.m_time = now;
	game.m_infoSize = infoSize;
	memcpy(game.m_info, packet.m_data + LIST_HEAD + 4, infoSize);
}

static void Answer(const ListPacket &packet, uint32_t address, uint16_t port, int64_t now)
{
	if (!packet.IsValid())
		return;
	if (s_askers.size() >= MAX_ASKERS && !s_askers.count(address))
		return;
	Asker &asker = s_askers[address];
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
		auto game = FindGame(address, port);
		if (game != s_games.end() && game->second.m_key == packet.GetKey())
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
			answer.Add(&game.m_address, 4);
			answer.Add(&game.m_port, 2);
			answer.Add(game.m_info, game.m_infoSize);
			Send(answer, address, port);
			if (++count == LIST_MAX_GAMES)
				break;
		}
		break;
	}
	case LIST_JOIN:
	{
		auto game = s_games.find(number);
		if (game == s_games.end())
			break;
		ListPacket visitor(LIST_VISITOR, game->second.m_key, 0);
		visitor.Add(&address, 4);
		visitor.Add(&port, 2);
		Send(visitor, game->second.m_address, game->second.m_port);
		break;
	}
	}
}

int main(int count, char **arguments)
{
	const int port = count > 1 ? atoi(arguments[1]) : LIST_PORT;
	s_file = OpenUdp();
	const uint16_t networkPort = (uint16_t)((port & 0xFF) << 8 | port >> 8);
	const uint16_t test = 1;
	const bool lowFirst = *(const uint8_t *)&test == 1;
	if (port < 1 || port > 65535 || s_file < 0 || !BindUdp(s_file, 0, lowFirst ? networkPort : (uint16_t)port))
	{
		fprintf(stderr, "flatout-server [PORT]: cannot use UDP port %d\n", port);
		return 1;
	}
	std::random_device random;
	for (uint64_t &secret : s_secret)
		secret = (uint64_t)random() << 32 | random();
	printf("flatout-server: UDP port %d\n", port);
	fflush(stdout);
	int64_t second = 0;
	size_t shown = 0;
	for (;;)
	{
		WaitUdp(&s_file, 1, 1000);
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
		uint32_t address;
		uint16_t from;
		for (int i = 0; i < 500 && (packet.m_size = ReceiveUdp(s_file, packet.m_data, sizeof(packet.m_data), address, from)) >= 0; i++)
			Answer(packet, address, from, now);
	}
}
