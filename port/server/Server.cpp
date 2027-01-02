// flatout-server: the list of internet games. Hosts tell it about their game, players ask for the list, and when somebody joins, the server tells the host the address, so that
// both send at once and their routers let the packets in. When they do not, it passes the packets of the two on, which stay sealed. It writes down nothing but its own key.
//   flatout-server [FILE.ini | PORT]
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif
#include <chrono>
#include <map>
#include <string>
#include <unordered_map>
#include "../src/Cipher.h"
#include "../src/ListServer.h"
#include "../src/Tunnel.h"
#include "../src/Udp.h"

const size_t MAX_ASKERS = 50000;
const int MAX_PACKETS = 60, MAX_LISTS = 6;		// of one address in a second
const int64_t LIFETIME = 30000, RELAY_LIFETIME = 60000;

struct Settings
{
	int m_port = LIST_PORT, m_maxGames = 100, m_maxGamesOfAddress = 8, m_maxConnections = 256, m_maxPlayerKBytes = 128, m_maxKBytes = 4096, m_maxPlayers = 64;
	bool m_isInternet = false, m_isRelay = true;
	std::string m_key = "flatout-server.key";
};
struct Place
{
	uint32_t m_tunnel = 0;
	uint16_t m_tunnelPort = 0;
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
struct Side
{
	uint32_t m_tunnel;
	uint16_t m_port;
};
struct Relay
{
	Side m_sides[2];		// who joins, the host
	uint64_t m_owner;		// of the first one
	uint32_t m_game;
	int64_t m_time;
	int m_bytes = 0;		// in this second
};
struct Asker
{
	int m_packets = 0, m_lists = 0;
};

static Settings s_settings;
static int s_file;
static std::map<uint32_t, Game> s_games;		// by number, the oldest first
static std::unordered_map<uint32_t, Relay> s_relays;	// by number
static std::unordered_map<uint64_t, Asker> s_askers;	// of this second
static uint32_t s_lastNumber;
static int64_t s_bytes;		// passed on in this second

static int64_t GetTime()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Whom the limits are for. With IPv6 a home has at least 2^64 addresses
static uint64_t GetOwner(const UdpAddress &address)
{
	uint64_t number;
	memcpy(&number, address.m_host, 8);
	return address.IsIPv4() ? address.GetIPv4() : number;
}

// Not reachable from the internet: 10/8, 172.16/12, 192.168/16, 169.254/16, 127/8, fc00::/7, fe80::/10, ::1
static bool IsNear(const UdpAddress &address)
{
	const uint8_t *host = address.m_host;
	if (address.IsIPv4())
	{
		host += 12;
		return host[0] == 10 || host[0] == 127 || (host[0] == 172 && host[1] >> 4 == 1) || (host[0] == 192 && host[1] == 168) || (host[0] == 169 && host[1] == 254);
	}
	static const uint8_t OWN[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
	return (host[0] & 0xFE) == 0xFC || (host[0] == 0xFE && host[1] >> 6 == 2) || !memcmp(host, OWN, 16);
}

static void Send(const ListPacket &packet, const Side &to) { SendTunnel(s_file, packet.m_data, packet.m_size, to.m_tunnel, to.m_port); }

// The key is only known to the game itself
static std::map<uint32_t, Game>::iterator FindGame(uint64_t key)
{
	auto game = s_games.begin();
	while (game != s_games.end() && game->second.m_key != key)
		++game;
	return game;
}

static void Host(const ListPacket &packet, const Side &side, const UdpAddress &address, uint16_t port, int64_t now)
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
		if (count >= s_settings.m_maxGamesOfAddress || s_games.size() >= (size_t)s_settings.m_maxGames)
			return;
		place = s_games.emplace(++s_lastNumber, Game()).first;
	}
	Game &game = place->second;
	Place &own = game.m_places[kind];
	own.m_tunnel = side.m_tunnel;
	own.m_tunnelPort = side.m_port;
	own.m_address = address;
	own.m_port = port;
	own.m_time = now;
	game.m_kind = (uint32_t)packet.GetNumber(LIST_HEAD, 4);
	game.m_key = packet.GetKey();
	game.m_time = now;
	memcpy(game.m_code, packet.m_data + LIST_HEAD + 4, LIST_CODE);
	game.m_infoSize = infoSize;
	memcpy(game.m_info, packet.m_data + LIST_HEAD + 4 + LIST_CODE, infoSize);
	Send(ListPacket(LIST_HEARD, packet.GetKey()), side);
}

static void OpenRelay(const ListPacket &packet, const Side &side, const UdpAddress &address, uint32_t number, int64_t now)
{
	auto game = s_games.find(number);
	if (!s_settings.m_isRelay || game == s_games.end())
		return;
	const Place *places = game->second.m_places;
	const Place &host = places[places[1].m_time > places[0].m_time];
	if (now - host.m_time > LIFETIME)
		return;
	uint32_t way = 0;
	int count = 0;
	for (auto &entry : s_relays)
	{
		Relay &relay = entry.second;
		count += relay.m_owner == GetOwner(address);
		if (relay.m_game == number && relay.m_sides[0].m_tunnel == side.m_tunnel)
		{
			way = entry.first;
			relay.m_sides[1] = { host.m_tunnel, host.m_tunnelPort };
		}
	}
	if (!way)
	{
		if (s_relays.size() >= (size_t)s_settings.m_maxPlayers || count >= 16)
			return;
		while (!way || s_relays.count(way))
			FillRandom(&way, sizeof(way));
		Relay &relay = s_relays[way];
		relay.m_sides[0] = side;
		relay.m_sides[1] = { host.m_tunnel, host.m_tunnelPort };
		relay.m_owner = GetOwner(address);
		relay.m_game = number;
		relay.m_time = now;
	}
	ListPacket answer(LIST_WAY, packet.GetKey());
	answer.AddNumber(number, 4);
	answer.AddNumber(way, 4);
	Send(answer, side);
}

// Only from the two sides, and only to the other one. Goes on at once, nothing waits here
static void PassOn(const uint8_t *data, int size, const Side &from, int64_t now)
{
	uint32_t number = 0;
	for (int i = 0; i < 4; i++)
		number |= (uint32_t)data[4 + i] << 8 * i;
	auto entry = s_relays.find(number);
	if (entry == s_relays.end())
		return;
	Relay &relay = entry->second;
	const int side = relay.m_sides[1].m_tunnel == from.m_tunnel;
	if (relay.m_sides[side].m_tunnel != from.m_tunnel)
		return;
	if ((s_settings.m_maxPlayerKBytes && relay.m_bytes + size > s_settings.m_maxPlayerKBytes * 1024) || (s_settings.m_maxKBytes && s_bytes + size > s_settings.m_maxKBytes * (int64_t)1024))
		return;
	relay.m_bytes += size;
	s_bytes += size;
	relay.m_time = now;
	SendTunnel(s_file, data, size, relay.m_sides[1 - side].m_tunnel, relay.m_sides[1 - side].m_port);
}

static void Answer(const ListPacket &packet, const Side &side, int64_t now)
{
	UdpAddress address;
	uint16_t port;
	if (!packet.IsValid() || !GetTunnelPlace(side.m_tunnel, address, port))
		return;
	if (s_askers.size() >= MAX_ASKERS && !s_askers.count(GetOwner(address)))
		return;
	Asker &asker = s_askers[GetOwner(address)];
	if (++asker.m_packets > MAX_PACKETS)
		return;
	const uint32_t number = packet.m_size >= LIST_HEAD + 4 ? (uint32_t)packet.GetNumber(LIST_HEAD, 4) : 0;
	switch (packet.GetType())
	{
	case LIST_HOST:
		Host(packet, side, address, port, now);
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
			ListPacket answer(LIST_GAME, packet.GetKey());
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
			Send(answer, side);
			if (++count == LIST_MAX_GAMES)
				break;
		}
		Send(ListPacket(LIST_END, packet.GetKey()), side);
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
		ListPacket visitor(LIST_VISITOR, game->second.m_key);
		visitor.Add(address.m_host, 16);
		visitor.Add(&port, 2);
		Send(visitor, { place.m_tunnel, place.m_tunnelPort });
		break;
	}
	case LIST_RELAY:
		OpenRelay(packet, side, address, number, now);
		break;
	}
}

static bool ReadNumber(const std::string &text, int &number, int lowest, int highest)
{
	char *end;
	const long value = strtol(text.c_str(), &end, 10);
	if (text.empty() || *end || value < lowest || value > highest)
		return false;
	number = (int)value;
	return true;
}
static bool ReadChoice(const std::string &text, bool &choice)
{
	choice = text == "yes";
	return choice || text == "no";
}

// False: something in it is wrong, which is better said than guessed
static bool ReadSettings(const std::string &name)
{
	FILE *file = fopen(name.c_str(), "r");
	if (!file)
	{
		fprintf(stderr, "flatout-server: cannot read %s\n", name.c_str());
		return false;
	}
	char line[500];
	bool isGood = true;
	for (int number = 1; fgets(line, sizeof(line), file); number++)
	{
		auto trim = [](std::string text) {
			const size_t first = text.find_first_not_of(" \t\r\n"), last = text.find_last_not_of(" \t\r\n");
			return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
		};
		const std::string text = trim(line);
		if (text.empty() || text[0] == ';' || text[0] == '#' || text[0] == '[')
			continue;
		const size_t equals = text.find('=');
		const std::string key = trim(text.substr(0, equals)), value = equals == std::string::npos ? "" : trim(text.substr(equals + 1));
		Settings &to = s_settings;
		const bool isRight = key == "port" ? ReadNumber(value, to.m_port, 1, 65535) : key == "internet" ? ReadChoice(value, to.m_isInternet) :
			key == "max_games" ? ReadNumber(value, to.m_maxGames, 1, 1000) : key == "max_games_per_address" ? ReadNumber(value, to.m_maxGamesOfAddress, 1, 1000) :
			key == "max_connections" ? ReadNumber(value, to.m_maxConnections, 2, 4096) : key == "enabled" ? ReadChoice(value, to.m_isRelay) :
			key == "max_kbytes_per_player" ? ReadNumber(value, to.m_maxPlayerKBytes, 0, 1000000) : key == "max_kbytes" ? ReadNumber(value, to.m_maxKBytes, 0, 1000000) :
			key == "max_players" ? ReadNumber(value, to.m_maxPlayers, 1, 1000) : key == "key" && !value.empty() ? (to.m_key = value, true) : false;
		if (!isRight)
			fprintf(stderr, "flatout-server: %s, line %d is wrong: %s\n", name.c_str(), number, text.c_str());
		isGood &= isRight;
	}
	fclose(file);
	return isGood;
}

static bool ReadKey(const std::string &name)
{
	uint8_t key[KEY_SIZE];
	FILE *file = fopen(name.c_str(), "rb");
	if (file)
	{
		const bool isGood = fread(key, 1, KEY_SIZE, file) == (size_t)KEY_SIZE && fgetc(file) == EOF;
		fclose(file);
		if (!isGood)		// may be another file, so nothing is written over it
		{
			fprintf(stderr, "flatout-server: %s is no key\n", name.c_str());
			return false;
		}
	}
	else
	{
		FillRandom(key, KEY_SIZE);
#ifdef _WIN32
		const int created = open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_BINARY, 0600);
#else
		const int created = open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);		// only for this user
#endif
		const bool isGood = created >= 0 && write(created, key, KEY_SIZE) == KEY_SIZE;
		if (created >= 0)
			close(created);
		if (!isGood)
		{
			fprintf(stderr, "flatout-server: cannot write %s\n", name.c_str());
			return false;
		}
	}
	SetTunnelKey(key);
	return true;
}

int main(int count, char **arguments)
{
	std::string folder;
	int port = 0;
	if (count > 1 && !ReadNumber(arguments[1], port, 1, 65535))
	{
		const std::string name = arguments[1];
		if (name[0] == '-' || count > 2)
		{
			printf("flatout-server [FILE.ini | PORT]\n");
			return 1;
		}
		if (!ReadSettings(name))
			return 1;
		const size_t slash = name.find_last_of("/\\");
		folder = slash == std::string::npos ? "" : name.substr(0, slash + 1);
	}
	else if (port)
		s_settings.m_port = port;
	std::string key = s_settings.m_key;
	if (key[0] != '/' && key[0] != '\\' && key.find(':') == std::string::npos)
	{
		const char *state = getenv("STATE_DIRECTORY");		// of systemd, the folder of the settings may not be written then
		key = (state ? std::string(state) + "/" : folder) + key;
	}
	if (!ReadKey(key))
		return 1;

	port = s_settings.m_port;
	s_file = OpenUdp();
	const uint16_t test = 1;
	const bool lowFirst = *(const uint8_t *)&test == 1;
	const uint16_t networkPort = lowFirst ? (uint16_t)((port & 0xFF) << 8 | port >> 8) : (uint16_t)port;
	if (s_file < 0 || !BindUdp(s_file, 0, networkPort))
	{
		fprintf(stderr, "flatout-server: cannot use UDP port %d\n", port);
		return 1;
	}
	BindTunnel(s_file, networkPort, false);
	SetTunnelLimits(s_settings.m_maxConnections, 100, s_settings.m_isInternet ? NULL : IsNear);
	SetTunnelHost(true);
	const int files[2] = { s_file, GetTunnelFile(s_file) };
	printf("flatout-server: UDP port %d, %s, for %s, relay %s\n", port, files[1] >= 0 ? "IPv4 and IPv6" : "IPv4", s_settings.m_isInternet ? "the internet" : "this network only", s_settings.m_isRelay ? "on" : "off");
	printf("for the players, in Savegame/port.cfg:  server = ADDRESS:%d#%s\n", port, GetTunnelCode().c_str());
	fflush(stdout);
	int64_t second = 0;
	size_t shown = 0, shownRelays = 0;
	for (;;)
	{
		WaitUdp(files, files[1] >= 0 ? 2 : 1, 1000);
		const int64_t now = GetTime();
		if (now / 1000 != second)
		{
			second = now / 1000;
			s_askers.clear();
			s_bytes = 0;
			for (auto game = s_games.begin(); game != s_games.end(); )
				game = now - game->second.m_time > LIFETIME ? s_games.erase(game) : std::next(game);
			for (auto relay = s_relays.begin(); relay != s_relays.end(); )
			{
				relay->second.m_bytes = 0;
				relay = now - relay->second.m_time > RELAY_LIFETIME ? s_relays.erase(relay) : std::next(relay);
			}
			if (s_games.size() != shown || s_relays.size() != shownRelays)
			{
				shown = s_games.size();
				shownRelays = s_relays.size();
				printf("games: %d, players over the relay: %d\n", (int)shown, (int)shownRelays);
				fflush(stdout);
			}
		}
		uint8_t data[1500];
		Side from;
		int size;
		for (int i = 0; i < 1000 && (size = ReceiveTunnel(s_file, data, sizeof(data), from.m_tunnel, from.m_port)) >= 0; i++)
		{
			if (!IsTunnel(from.m_tunnel))
				continue;
			if (size >= RELAY_HEAD && !memcmp(data, "FORL", 4))
				PassOn(data, size, from, now);
			else if (size <= LIST_MAX_PACKET)
			{
				ListPacket packet;
				packet.Add(data, size);
				Answer(packet, from, now);
			}
		}
	}
}
