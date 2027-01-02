// Tests flatout-server (port/server/Server.cpp) and the way over it with real sockets on this machine. It has to run already, for this network only or for all:
//   ninja -C BUILD flatout-server servertest && (BUILD/flatout-server 23999 > server.log &) && BUILD/servertest 23999 CODE
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <thread>
#include "../port/src/Cipher.h"
#include "../port/src/ListServer.h"
#include "../port/src/Tunnel.h"

static int s_failed;
#define CHECK(condition) do { if (!(condition)) { printf("line %d: %s\n", __LINE__, #condition); s_failed++; } } while (0)
typedef std::vector<uint8_t> Bytes;
typedef std::chrono::steady_clock Clock;
static void Pause(int milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }
static double GetMilliseconds(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

const int KIND = 99, FIRST_PORT = 41300;
static uint16_t s_serverPort;
static uint8_t s_serverCode[CODE_SIZE];

struct Player
{
	int m_file, m_port;
	uint32_t m_server;
	uint64_t m_key;
	std::vector<Bytes> m_list, m_race;
	uint32_t m_from = 0;		// of the last one in m_race
	uint16_t m_fromPort = 0;

	Player(int number, const char *server, const uint8_t *code = s_serverCode) : m_file(OpenUdp()), m_port(FIRST_PORT + number)
	{
		CHECK(BindUdp(m_file, 0, htons(m_port)));
		BindTunnel(m_file, htons(m_port), false);
		UdpAddress address;
		CHECK(FindUdpAddresses(server, &address, 1) == 1);
		m_server = OpenTunnel({ address }, code);
		SetTunnelServer(m_server);
		FillRandom(&m_key, sizeof(m_key));
	}
	~Player()
	{
		CloseTunnel(m_file);
		CloseUdp(m_file);
	}
	void Take()
	{
		uint8_t data[600];
		uint32_t from;
		uint16_t port;
		int size;
		while ((size = ReceiveTunnel(m_file, data, sizeof(data), from, port)) >= 0)
		{
			if (from == m_server)
				m_list.push_back(Bytes(data, data + size));
			else if (size < 4 || memcmp(data, "FOLS", 4))
			{
				m_race.push_back(Bytes(data, data + size));
				m_from = from;
				m_fromPort = port;
			}
		}
	}
	void Say(ListPacketType type, uint32_t number = 0, const Bytes &rest = {})
	{
		ListPacket packet(type, m_key);
		packet.AddNumber(number, 4);
		packet.Add(rest.data(), (int)rest.size());
		SendTunnel(m_file, packet.m_data, packet.m_size, m_server, s_serverPort);
	}
	// The first answer of this type
	Bytes Ask(ListPacketType type, uint32_t number, ListPacketType wanted, const Bytes &rest = {}, int numTries = 10)
	{
		for (int i = 0; i < numTries; i++)
		{
			m_list.clear();
			Say(type, number, rest);
			for (int j = 0; j < 20; j++)
			{
				Pause(10);
				Take();
				for (const Bytes &bytes : m_list)
				{
					if (bytes[5] == wanted)
					{
						Pause(20);
						Take();
						return bytes;
					}
				}
			}
			Pause(200);		// there is a limit in each second
		}
		return Bytes();
	}
	int CountGames()
	{
		if (Ask(LIST_ASK, KIND, LIST_END).empty())
			return -1;
		return (int)std::count_if(m_list.begin(), m_list.end(), [](const Bytes &bytes) { return bytes[5] == LIST_GAME; });
	}
};

static uint32_t ReadNumber(const Bytes &bytes, size_t position)
{
	uint32_t number = 0;
	for (int i = 0; i < 4 && position + i < bytes.size(); i++)
		number |= (uint32_t)bytes[position + i] << 8 * i;
	return number;
}

// The guest says something until the host has got it and the answer is back. Returns the milliseconds of the last round, -1: nothing came
static double Talk(Player &guest, Player &host, uint32_t alias, int numTries = 40)
{
	const Bytes question = { 1, 2, 3 }, answer = { 4, 5 };
	for (int i = 0; i < numTries; i++)
	{
		guest.m_race.clear();
		host.m_race.clear();
		const Clock::time_point start = Clock::now();
		SendTunnel(guest.m_file, question.data(), 3, alias, htons(host.m_port));
		bool isAnswered = false;
		while (GetMilliseconds(start) < 60)
		{
			const int files[4] = { guest.m_file, host.m_file, GetTunnelFile(guest.m_file), GetTunnelFile(host.m_file) };
			WaitUdp(files, files[2] >= 0 && files[3] >= 0 ? 4 : 2, 5);
			host.Take();
			guest.Take();
			if (!isAnswered && !host.m_race.empty())
			{
				CHECK(host.m_race[0] == question);
				SendTunnel(host.m_file, answer.data(), 2, host.m_from, host.m_fromPort);
				isAnswered = true;
			}
			if (!guest.m_race.empty())
			{
				CHECK(guest.m_race[0] == answer && guest.m_from == alias);
				return GetMilliseconds(start);
			}
		}
	}
	return -1;
}

static uint32_t Join(const Bytes &game, uint16_t port, const char *host = "127.0.0.1")
{
	UdpAddress address;
	CHECK(FindUdpAddresses(host, &address, 1) == 1);
	return OpenTunnel({ address }, game.data() + LIST_HEAD + 4, { port });
}

int main(int count, char **arguments)
{
	if (count != 3 || !ReadCode(arguments[2], s_serverCode))
	{
		printf("servertest PORT CODE\n");
		return 1;
	}
	s_serverPort = htons(atoi(arguments[1]));
	uint8_t secret[KEY_SIZE], code[CODE_SIZE];
	FillRandom(secret, KEY_SIZE);
	SetTunnelKey(secret);
	SetTunnelHost(true);
	CHECK(ReadCode(GetTunnelCode(), code));
	Bytes info(code, code + CODE_SIZE);
	info.insert(info.end(), 92, 'I');

	Player host(0, "127.0.0.1"), guest(1, "127.0.0.1"), stranger(2, "127.0.0.1");
	// The list
	CHECK(!host.Ask(LIST_HOST, KIND, LIST_HEARD, info).empty());
	const Bytes game = guest.Ask(LIST_ASK, KIND, LIST_GAME);
	const size_t addresses = LIST_HEAD + 4 + CODE_SIZE;
	CHECK(game.size() == (size_t)LIST_GAME_HEAD + 92 && !memcmp(&game[LIST_HEAD + 4], code, CODE_SIZE) && game.back() == 'I');
	if (game.empty())
		return 1;
	const uint32_t here = inet_addr("127.0.0.1");
	const uint16_t hostPort = htons(host.m_port);
	CHECK(!memcmp(&game[addresses], &here, 4) && !memcmp(&game[addresses + 4], &hostPort, 2));
	const uint32_t number = ReadNumber(game, LIST_HEAD);
	CHECK(guest.Ask(LIST_ASK, KIND + 1, LIST_GAME, {}, 2).empty());
	stranger.Say(LIST_CLOSE);
	Pause(1100);
	CHECK(guest.CountGames() == 1);		// nobody else closes it
	// The host hears about a visitor
	guest.Say(LIST_JOIN, number);
	Pause(50);
	host.Take();
	host.m_list.clear();
	guest.Say(LIST_JOIN, number);
	Pause(50);
	host.Take();
	const uint16_t guestPort = htons(guest.m_port);
	CHECK(host.m_list.size() == 1 && host.m_list[0][5] == LIST_VISITOR && !memcmp(&host.m_list[0][LIST_HEAD + 12], &here, 4) && !memcmp(&host.m_list[0][LIST_HEAD + 16], &guestPort, 2));
	// Another key than that of the code
	uint8_t wrong[CODE_SIZE];
	memcpy(wrong, s_serverCode, CODE_SIZE);
	wrong[3] ^= 4;
	{
		Player careful(3, "127.0.0.1", wrong);
		CHECK(careful.Ask(LIST_ASK, KIND, LIST_END, {}, 3).empty() && GetTunnelState(careful.m_server) == TUNNEL_WRONG_CODE);
	}

	// A way that leads nowhere at first: only the server connects the two
	int middle = OpenUdp();
	const uint16_t middlePort = htons(FIRST_PORT + 50);
	CHECK(BindUdp(middle, 0, middlePort));
	const uint32_t alias = Join(game, middlePort);
	CHECK(Talk(guest, host, alias, 10) < 0);
	const Bytes way = guest.Ask(LIST_RELAY, number, LIST_WAY);
	CHECK(way.size() == (size_t)LIST_HEAD + 8 && ReadNumber(way, LIST_HEAD) == number);
	const uint32_t wayNumber = ReadNumber(way, LIST_HEAD + 4);
	CHECK(ReadNumber(guest.Ask(LIST_RELAY, number, LIST_WAY), LIST_HEAD + 4) == wayNumber);		// the same again
	AddTunnelRelay(alias, guest.m_server, wayNumber);
	CHECK(Talk(guest, host, alias) >= 0);
	UdpAddress place;
	uint16_t port;
	CHECK(!GetTunnelPlace(alias, place, port));		// over the server
	std::vector<double> rounds;
	for (int i = 0; i < 300; i++)
		rounds.push_back(Talk(guest, host, alias, 1));
	std::sort(rounds.begin(), rounds.end());
	printf("over the server there and back: middle %.2f ms, 99 %% %.2f ms, lost %d of 300\n", rounds[150], rounds[297], (int)(std::upper_bound(rounds.begin(), rounds.end(), -0.5) - rounds.begin()));
	CHECK(rounds[2] >= 0);
	// A stranger knows the number, but is not one of the two
	uint8_t forged[RELAY_HEAD + 64] = { 'F', 'O', 'R', 'L' };
	for (int i = 0; i < 4; i++)
		forged[4 + i] = (uint8_t)(wayNumber >> 8 * i);
	memcpy(forged + RELAY_HEAD, "FOTU\1\1", 6);		// who are you?
	host.Take();
	for (int i = 0; i < 20; i++)
		SendTunnel(stranger.m_file, forged, sizeof(forged), stranger.m_server, s_serverPort);
	Pause(100);
	host.m_race.clear();
	host.Take();
	guest.Take();
	stranger.Take();
	CHECK(host.m_race.empty());

	// Now the direct way works too, and both go over to it
	uint16_t ports[2] = { guestPort, hostPort };
	bool isDirect = false;
	std::deque<std::pair<Clock::time_point, std::pair<Bytes, uint16_t>>> waiting;		// slower than the server, so packets overtake each other
	auto pass = [&]() {
		uint8_t data[1500];
		uint32_t from;
		uint16_t sender;
		int size;
		while ((size = ReceiveUdp(middle, data, sizeof(data), from, sender)) >= 0)
			waiting.push_back({ Clock::now(), { Bytes(data, data + size), sender == ports[0] ? ports[1] : ports[0] } });
		for (; !waiting.empty() && GetMilliseconds(waiting.front().first) >= 35; waiting.pop_front())
			SendUdp(middle, waiting.front().second.first.data(), (int)waiting.front().second.first.size(), here, waiting.front().second.second);
	};
	while (true)		// what has waited there
	{
		uint8_t data[1500];
		uint32_t from;
		if (ReceiveUdp(middle, data, sizeof(data), from, port) < 0)
			break;
	}
	auto race = [&](int milliseconds, bool isOpen) {		// both send all the time, as in a race. Returns the longest time without a packet from the host
		const Clock::time_point start = Clock::now();
		double longest = 0;
		Clock::time_point last = start;
		const uint8_t data[4] = { 7, 7, 7, 7 };
		while (GetMilliseconds(start) < milliseconds)
		{
			SendTunnel(guest.m_file, data, 4, alias, hostPort);
			if (host.m_from)
				SendTunnel(host.m_file, data, 4, host.m_from, host.m_fromPort);
			Pause(10);
			if (isOpen)
				pass();
			host.Take();
			guest.m_race.clear();
			guest.Take();
			if (!guest.m_race.empty())
				last = Clock::now();
			longest = std::max(longest, GetMilliseconds(last));
		}
		return longest;
	};
	double gap = race(3000, true);
	isDirect = GetTunnelPlace(alias, place, port) && place.GetIPv4() == here && port == middlePort && GetTunnelPlace(host.m_from, place, port) && port == middlePort;
	CHECK(isDirect && gap < 200);
	printf("change to the direct way: longest gap %.0f ms\n", gap);
	// It breaks: back over the server
	gap = race(3000, false);
	CHECK(!GetTunnelPlace(alias, place, port) && gap < 1500 && Talk(guest, host, alias) >= 0);
	printf("the direct way breaks: longest gap %.0f ms\n", gap);

	// IPv6 and the other kind at the other end
	if (GetTunnelFile(host.m_file) >= 0)
	{
		Player modern(4, "::1");
		const Bytes found = modern.Ask(LIST_ASK, KIND, LIST_GAME);
		const Bytes modernWay = modern.Ask(LIST_RELAY, number, LIST_WAY);
		CHECK(!found.empty() && !modernWay.empty());
		if (!modernWay.empty())
		{
			const uint32_t other = Join(found, middlePort);
			AddTunnelRelay(other, modern.m_server, ReadNumber(modernWay, LIST_HEAD + 4));
			CHECK(Talk(modern, host, other) >= 0);
		}
	}
	else
		printf("no IPv6 here\n");

	// Nonsense inside of a tunnel and outside of one. The server has to live, and to know its game still
	int noise = OpenUdp();
	for (int i = 0; i < 40000; i++)
	{
		uint8_t data[1400];
		const int size = rand() % 3 ? rand() % 300 : rand() % 1160;
		FillRandom(data, sizeof(data));
		if (rand() % 4)
			memcpy(data, rand() % 2 ? "FOLS" : "FORL", 4);
		if (rand() % 2)
		{
			data[4] = LIST_VERSION;
			data[5] = rand() % 8;
		}
		if (i % 4)
			SendTunnel(stranger.m_file, data, size, stranger.m_server, s_serverPort);
		else
		{
			if (rand() % 2)
			{
				memcpy(data, "FOTU\1", 5);
				data[5] = rand() % 7;
			}
			SendUdp(noise, data, rand() % 2 ? 64 : size, here, s_serverPort);
		}
		if (i % 100 == 0)
		{
			stranger.Take();
			stranger.m_list.clear();
			Pause(1);
		}
	}
	CloseUdp(noise);
	CloseUdp(middle);
	Pause(1500);
	CHECK(!host.Ask(LIST_HOST, KIND, LIST_HEARD, info).empty() && guest.CountGames() >= 1);
	host.Say(LIST_CLOSE);
	Pause(1100);
	const Bytes rest = guest.Ask(LIST_ASK, KIND, LIST_GAME, {}, 1);
	CHECK(rest.empty() || ReadNumber(rest, LIST_HEAD) != number);
	printf(s_failed ? "%d failed\n" : "all good\n", s_failed);
	return s_failed != 0;
}
