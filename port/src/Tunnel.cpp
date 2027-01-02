// See Tunnel.h.
#include <chrono>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include "Cipher.h"
#include "Tunnel.h"

const uint8_t TUNNEL_VERSION = 1;
enum TunnelPacketType : uint8_t { TUNNEL_ASK = 1, TUNNEL_KEY, TUNNEL_OPEN, TUNNEL_ANSWER, TUNNEL_DATA };
const int HEAD = 8, ASK_SIZE = 64, KEY_PACKET_SIZE = HEAD + 8 + KEY_SIZE, PROLOGUE_SIZE = 16, OPEN_SIZE = PROLOGUE_SIZE + HANDSHAKE_SIZE, DATA_HEAD = 20;
const int MAX_SIZE = 1200;				// of a packet, so that no network has to cut it
const int RETRY_TIME = 200, SILENT_TIME = 15000;
const int WINDOW = 256;					// a packet may come so much later than others
const int PROBE_TIME = 1000, MAX_PROBES = 15;	// of the direct way, while the server passes everything on
const int LOST_TIME = 700;				// without a packet over the direct way, then over the server again
const int KEEP_TIME = 10000;			// the way over the server must not be forgotten

namespace
{
struct Way
{
	UdpAddress m_address;
	uint16_t m_port;
};

// One connection: one socket of the game here, one there
struct Link
{
	int m_file;
	uint32_t m_alias;
	uint16_t m_gamePort;		// as the game knows it
	uint32_t m_number;
	bool m_isGuest, m_isOpen = false, m_isConfirmed = false;	// confirmed: the host has got something that only the right guest can seal
	Way m_way;
	std::unique_ptr<Handshake> m_handshake;		// of the guest, until the answer comes
	uint8_t m_open[OPEN_SIZE], m_answer[OPEN_SIZE];
	Cipher m_sending, m_receiving;
	uint64_t m_counter = 0, m_highest = 0, m_seen[WINDOW] = {};
	int64_t m_askTime = -RETRY_TIME, m_heardTime, m_probeTime = 0, m_keepTime = 0, m_directTime = 0;
	int m_numProbes = 0;
};

// A host that this machine wants to reach
struct Peer
{
	std::vector<UdpAddress> m_addresses;
	std::vector<uint16_t> m_ports;		// empty: that of the game
	bool m_hasCode = false, m_hasKey = false, m_wrongCode = false, m_isServer = false;
	uint8_t m_code[CODE_SIZE], m_key[KEY_SIZE], m_question[8];
	int64_t m_usedTime;
};
}

static std::mutex s_lock;
static std::map<int, int> s_companions;
static std::list<Link> s_links;
static std::map<uint32_t, Peer> s_peers;		// by alias
static std::list<std::pair<uint32_t, UdpAddress>> s_listAddresses;	// the last used first
static bool s_hasKey, s_isHost;
static size_t s_maxGuests = 64;			// connections to the host, each player needs up to two
static int s_maxQuestions = 100;		// in a second, the answers cost time
static bool (*s_mayCome)(const UdpAddress &address);
static uint8_t s_secretKey[KEY_SIZE], s_publicKey[KEY_SIZE];

static int64_t GetNow()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void GetCode(uint8_t *code, const uint8_t *publicKey)
{
	uint8_t hash[32];
	HashBytes(hash, sizeof(hash), "FlatOut SDL host", publicKey, KEY_SIZE);
	memcpy(code, hash, CODE_SIZE);
}

static const char LETTERS[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";		// none that look alike

std::string WriteCode(const uint8_t *code)
{
	std::string text;
	for (int i = 0; i < 16; i++)
	{
		int value = 0;
		for (int bit = i * 5; bit < i * 5 + 5; bit++)
			value = value << 1 | (code[bit / 8] >> (7 - bit % 8) & 1);
		if (i && i % 4 == 0)
			text += '-';
		text += LETTERS[value];
	}
	return text;
}

bool ReadCode(const std::string &text, uint8_t *code)
{
	int count = 0;
	memset(code, 0, CODE_SIZE);
	for (char character : text)
	{
		if (character == '-')
			continue;
		if (character >= 'a' && character <= 'z')
			character -= 'a' - 'A';
		const char *place = character ? strchr(LETTERS, character) : NULL;
		if (!place || count == 16)
			return false;
		for (int i = 0; i < 5; i++)
		{
			int bit = count * 5 + i;
			code[bit / 8] |= ((place - LETTERS) >> (4 - i) & 1) << (7 - bit % 8);
		}
		count++;
	}
	return count == 16;
}

void SetTunnelKey(const uint8_t *secretKey)
{
	std::lock_guard<std::mutex> lock(s_lock);
	memcpy(s_secretKey, secretKey, KEY_SIZE);
	MakePublicKey(s_publicKey, secretKey);
	s_hasKey = true;
}
void SetTunnelHost(bool isHost)
{
	std::lock_guard<std::mutex> lock(s_lock);
	s_isHost = isHost;
}
std::string GetTunnelCode()
{
	std::lock_guard<std::mutex> lock(s_lock);
	uint8_t code[CODE_SIZE];
	if (!s_hasKey)
		return "";
	GetCode(code, s_publicKey);
	return WriteCode(code);
}

bool IsTunnel(uint32_t address) { return *(const uint8_t *)&address >= 240 && address != UDP_EVERYONE; }

// All below have the lock. The first number of the address is 240 to 254
static uint32_t MakeAlias()
{
	for (;;)
	{
		uint32_t alias;
		uint8_t *bytes = (uint8_t *)&alias;
		FillRandom(bytes, 4);
		bytes[0] = 240 + bytes[0] % 15;
		bool isKnown = s_peers.count(alias) != 0;
		for (const auto &entry : s_listAddresses)
			isKnown |= entry.first == alias;
		for (const Link &link : s_links)
			isKnown |= link.m_alias == alias;
		if (!isKnown)
			return alias;
	}
}

uint32_t GetListAddress(const UdpAddress &address)
{
	if (address.IsIPv4())
		return address.GetIPv4();
	std::lock_guard<std::mutex> lock(s_lock);
	for (auto entry = s_listAddresses.begin(); entry != s_listAddresses.end(); ++entry)
	{
		if (entry->second.IsSameHost(address))
		{
			s_listAddresses.splice(s_listAddresses.begin(), s_listAddresses, entry);
			return entry->first;
		}
	}
	s_listAddresses.emplace_front(MakeAlias(), address);
	if (s_listAddresses.size() > 64)
		s_listAddresses.pop_back();
	return s_listAddresses.front().first;
}

uint32_t OpenTunnel(const std::vector<UdpAddress> &addresses, const uint8_t *code, const std::vector<uint16_t> &ports)
{
	std::lock_guard<std::mutex> lock(s_lock);
	const int64_t now = GetNow();
	for (auto peer = s_peers.begin(); peer != s_peers.end(); )		// those of earlier attempts
	{
		if (now - peer->second.m_usedTime <= 600000)
		{
			++peer;
			continue;
		}
		s_links.remove_if([&](const Link &link) { return link.m_alias == peer->first; });
		peer = s_peers.erase(peer);
	}
	const uint32_t alias = MakeAlias();
	Peer &peer = s_peers[alias];
	peer.m_addresses = addresses;
	if (ports.size() == addresses.size())
		peer.m_ports = ports;
	peer.m_usedTime = now;
	FillRandom(peer.m_question, sizeof(peer.m_question));
	if (code)
	{
		peer.m_hasCode = true;
		memcpy(peer.m_code, code, CODE_SIZE);
	}
	return alias;
}

TunnelState GetTunnelState(uint32_t address)
{
	std::lock_guard<std::mutex> lock(s_lock);
	auto peer = s_peers.find(address);
	if (peer == s_peers.end())
		return TUNNEL_SEARCHING;
	return peer->second.m_hasKey ? TUNNEL_KNOWN : peer->second.m_wrongCode ? TUNNEL_WRONG_CODE : TUNNEL_SEARCHING;
}

bool IsTunnelOpen(uint32_t address)
{
	std::lock_guard<std::mutex> lock(s_lock);
	for (const Link &link : s_links)
	{
		if (link.m_alias == address && link.m_isOpen && GetNow() - link.m_heardTime <= SILENT_TIME)
			return true;
	}
	return false;
}

// A way over the server looks like an address of 100::/64, which leads nowhere (RFC 6666): with the alias of the server and the number behind it
static const uint8_t RELAY_START[8] = { 1 };
static bool IsRelay(const UdpAddress &address) { return !memcmp(address.m_host, RELAY_START, 8); }
static UdpAddress MakeRelay(uint32_t server, uint32_t number)
{
	UdpAddress address;
	memcpy(address.m_host, RELAY_START, 8);
	memcpy(address.m_host + 8, &server, 4);
	memcpy(address.m_host + 12, &number, 4);
	return address;
}

bool GetTunnelPlace(uint32_t address, UdpAddress &place, uint16_t &port)
{
	std::lock_guard<std::mutex> lock(s_lock);
	for (const Link &link : s_links)
	{
		if (link.m_alias != address || !link.m_isOpen || IsRelay(link.m_way.m_address))
			continue;
		place = link.m_way.m_address;
		port = link.m_way.m_port;
		return true;
	}
	return false;
}

void SetTunnelServer(uint32_t address)
{
	std::lock_guard<std::mutex> lock(s_lock);
	auto peer = s_peers.find(address);
	if (peer != s_peers.end())
		peer->second.m_isServer = true;
}

void AddTunnelRelay(uint32_t address, uint32_t server, uint32_t number)
{
	std::lock_guard<std::mutex> lock(s_lock);
	auto entry = s_peers.find(address);
	if (entry == s_peers.end())
		return;
	Peer &peer = entry->second;
	const UdpAddress relay = MakeRelay(server, number);
	for (UdpAddress &other : peer.m_addresses)
	{
		if (IsRelay(other))		// the server has been started again
		{
			other = relay;
			return;
		}
	}
	peer.m_addresses.push_back(relay);
	if (!peer.m_ports.empty())
		peer.m_ports.push_back(0);
}

void SetTunnelLimits(int guests, int questions, bool (*mayCome)(const UdpAddress &address))
{
	std::lock_guard<std::mutex> lock(s_lock);
	s_maxGuests = guests;
	s_maxQuestions = questions;
	s_mayCome = mayCome;
}

static int FindCompanion(int file)
{
	auto companion = s_companions.find(file);
	return companion == s_companions.end() ? -1 : companion->second;
}
int GetTunnelFile(int file)
{
	std::lock_guard<std::mutex> lock(s_lock);
	return FindCompanion(file);
}

void BindTunnel(int file, uint16_t port, bool share)
{
	std::lock_guard<std::mutex> lock(s_lock);
	const int companion = OpenUdp6(port, share);
	if (companion >= 0)
		s_companions[file] = companion;
}

void CloseTunnel(int file)
{
	std::lock_guard<std::mutex> lock(s_lock);
	const int companion = FindCompanion(file);
	if (companion >= 0)
		CloseUdp(companion);
	s_companions.erase(file);
	s_links.remove_if([file](const Link &link) { return link.m_file == file; });
}

static bool SendOverServer(int file, const void *data, int size, const UdpAddress &address);
static bool SendRaw(int file, const void *data, int size, const UdpAddress &address, uint16_t port)
{
	if (IsRelay(address))
		return SendOverServer(file, data, size, address);
	if (address.IsIPv4())
		return SendUdp(file, data, size, address.GetIPv4(), port);
	const int companion = FindCompanion(file);
	return companion >= 0 && SendUdp6(companion, data, size, address, port);
}

static void WriteHead(uint8_t *packet, TunnelPacketType type)
{
	const uint8_t head[HEAD] = { 'F', 'O', 'T', 'U', TUNNEL_VERSION, type, 0, 0 };
	memcpy(packet, head, HEAD);
}
static void WriteNumber(uint8_t *to, uint64_t number, int size)
{
	for (int i = 0; i < size; i++)
		to[i] = (uint8_t)(number >> 8 * i);
}
static uint64_t ReadNumber(const uint8_t *from, int size)
{
	uint64_t number = 0;
	for (int i = 0; i < size; i++)
		number |= (uint64_t)from[i] << 8 * i;
	return number;
}

static bool SendSealedTo(Link &link, const void *data, int size, const Way &way)
{
	uint8_t packet[MAX_SIZE];
	if (size + DATA_HEAD + TAG_SIZE > MAX_SIZE)
		return false;
	WriteHead(packet, TUNNEL_DATA);
	WriteNumber(packet + HEAD, link.m_number, 4);
	WriteNumber(packet + 12, link.m_counter, 8);
	link.m_sending.Seal(packet + DATA_HEAD, data, size, packet, DATA_HEAD, link.m_counter);
	link.m_counter++;
	return SendRaw(link.m_file, packet, DATA_HEAD + size + TAG_SIZE, way.m_address, way.m_port);
}
static bool SendSealed(Link &link, const void *data, int size) { return SendSealedTo(link, data, size, link.m_way); }

// The guest looks after the way, when there is one over the server too
static void ChooseWay(Link &link, const Peer &peer, int64_t now)
{
	const UdpAddress *relay = NULL;
	for (const UdpAddress &address : peer.m_addresses)
	{
		if (IsRelay(address))
			relay = &address;
	}
	if (!relay)
		return;
	if (!IsRelay(link.m_way.m_address))
	{
		if (now - link.m_directTime > LOST_TIME)
		{
			link.m_way = { *relay, 0 };
			link.m_numProbes = 0;
		}
		else if (now - link.m_keepTime >= KEEP_TIME)
		{
			link.m_keepTime = now;
			SendSealedTo(link, NULL, 0, { *relay, 0 });
		}
	}
	else if (now - link.m_probeTime >= PROBE_TIME && link.m_numProbes < MAX_PROBES)
	{
		link.m_probeTime = now;
		link.m_numProbes++;
		for (size_t i = 0; i < peer.m_addresses.size(); i++)
		{
			if (!IsRelay(peer.m_addresses[i]))
				SendSealedTo(link, NULL, 0, { peer.m_addresses[i], peer.m_ports.empty() ? link.m_gamePort : peer.m_ports[i] });
		}
	}
}

// The guest, as often as the game wants to send something: the question or the handshake again
static void GoOn(Link &link, Peer &peer, int64_t now)
{
	if (now - link.m_askTime < RETRY_TIME)
		return;
	link.m_askTime = now;
	uint8_t packet[ASK_SIZE] = {};
	const uint8_t *data = packet;
	if (!peer.m_hasKey)
	{
		WriteHead(packet, TUNNEL_ASK);
		memcpy(packet + HEAD, peer.m_question, sizeof(peer.m_question));
	}
	else
	{
		if (!link.m_handshake)
		{
			uint8_t newKey[KEY_SIZE];
			FillRandom(newKey, KEY_SIZE);
			FillRandom(&link.m_number, 4);
			memset(link.m_open, 0, PROLOGUE_SIZE);
			WriteHead(link.m_open, TUNNEL_OPEN);
			WriteNumber(link.m_open + HEAD, link.m_number, 4);
			link.m_handshake.reset(new Handshake(true, link.m_open, PROLOGUE_SIZE, peer.m_key, newKey));
			if (!link.m_handshake->Write(link.m_open + PROLOGUE_SIZE))
			{
				link.m_handshake.reset();		// no key at all
				peer.m_hasKey = false;
				return;
			}
		}
		data = link.m_open;
	}
	static_assert(ASK_SIZE == OPEN_SIZE, "both are sent below");
	for (size_t i = 0; i < peer.m_addresses.size(); i++)
		SendRaw(link.m_file, data, ASK_SIZE, peer.m_addresses[i], peer.m_ports.empty() ? link.m_gamePort : peer.m_ports[i]);
}

static bool SendToAlias(int file, const void *data, int size, uint32_t address, uint16_t port);
bool SendTunnel(int file, const void *data, int size, uint32_t address, uint16_t port)
{
	static const uint8_t NOWHERE[4] = { 192, 0, 2, 1 };		// PORT_NOWHERE in include/JoinAddress.h
	if (!memcmp(&address, NOWHERE, 4))
		return true;
	if (!IsTunnel(address))
		return SendUdp(file, data, size, address, port);
	std::lock_guard<std::mutex> lock(s_lock);
	for (const auto &entry : s_listAddresses)
	{
		if (entry.first == address)
			return size < 4 || memcmp(data, "FOLS", 4) || SendRaw(file, data, size, entry.second, port);
	}
	return SendToAlias(file, data, size, address, port);
}

static bool SendToAlias(int file, const void *data, int size, uint32_t address, uint16_t port)
{
	const int64_t now = GetNow();
	Link *link = NULL;
	for (Link &other : s_links)
	{
		if (other.m_file == file && other.m_alias == address && (!other.m_isGuest || other.m_gamePort == port))
			link = &other;
	}
	auto peer = s_peers.find(address);
	if (peer == s_peers.end())
		return !link || !link->m_isConfirmed || SendSealed(*link, data, size);		// a guest, or nobody. It got lost, as packets do
	peer->second.m_usedTime = now;
	if (!link)
	{
		s_links.emplace_back();
		link = &s_links.back();
		link->m_file = file;
		link->m_alias = address;
		link->m_gamePort = port;
		link->m_isGuest = true;
		link->m_heardTime = now;
	}
	if (link->m_isOpen && now - link->m_heardTime > SILENT_TIME)		// the host may have been started again and know nothing of us
	{
		link->m_isOpen = false;
		link->m_heardTime = now;
	}
	if (link->m_isOpen)
	{
		ChooseWay(*link, peer->second, now);
		return SendSealed(*link, data, size);
	}
	GoOn(*link, peer->second, now);
	return true;
}

static bool SendOverServer(int file, const void *data, int size, const UdpAddress &address)
{
	uint8_t packet[MAX_SIZE];
	uint32_t server;
	memcpy(&server, address.m_host + 8, 4);
	auto peer = s_peers.find(server);
	if (size > MAX_SIZE - RELAY_HEAD - DATA_HEAD - TAG_SIZE || peer == s_peers.end() || !peer->second.m_isServer)
		return false;
	memcpy(packet, "FORL", 4);
	uint32_t number;
	memcpy(&number, address.m_host + 12, 4);
	WriteNumber(packet + 4, number, 4);
	memcpy(packet + RELAY_HEAD, data, size);
	for (const Link &link : s_links)
	{
		if (link.m_file == file && link.m_alias == server)
			return SendToAlias(file, packet, RELAY_HEAD + size, server, link.m_gamePort);
	}
	return false;
}

static bool MayAnswer(int64_t now)
{
	static int64_t second;
	static int count;
	if (now / 1000 != second)
		count = 0;
	second = now / 1000;
	return s_isHost && s_hasKey && count++ < s_maxQuestions;
}

static void OnOpen(int file, const uint8_t *packet, const Way &way, int64_t now)
{
	const uint32_t number = (uint32_t)ReadNumber(packet + HEAD, 4);
	for (Link &link : s_links)
	{
		if (link.m_isGuest || link.m_file != file || link.m_number != number)
			continue;
		if (!memcmp(link.m_open, packet, OPEN_SIZE) && !link.m_isConfirmed)		// the answer got lost
			SendRaw(file, link.m_answer, OPEN_SIZE, way.m_address, way.m_port);
		return;
	}
	if (!MayAnswer(now))
		return;
	size_t count = 0;
	auto oldest = s_links.end();		// that is of no use: one that never went on, or silent for long
	for (auto link = s_links.begin(); link != s_links.end(); ++link)
	{
		if (link->m_isGuest)
			continue;
		count++;
		if ((!link->m_isConfirmed || now - link->m_heardTime > 60000) && (oldest == s_links.end() || link->m_heardTime < oldest->m_heardTime))
			oldest = link;
	}
	if (count >= s_maxGuests && oldest == s_links.end())
		return;
	uint8_t newKey[KEY_SIZE], nothing[1];
	FillRandom(newKey, KEY_SIZE);
	Handshake handshake(false, packet, PROLOGUE_SIZE, s_secretKey, newKey);
	uint8_t answer[OPEN_SIZE] = {};
	WriteHead(answer, TUNNEL_ANSWER);
	WriteNumber(answer + HEAD, number, 4);
	if (!handshake.Read(nothing, packet + PROLOGUE_SIZE, HANDSHAKE_SIZE) || !handshake.Write(answer + PROLOGUE_SIZE))
		return;
	const uint32_t alias = MakeAlias();
	if (count >= s_maxGuests)
		s_links.erase(oldest);
	s_links.emplace_back();
	Link &link = s_links.back();
	link.m_file = file;
	link.m_alias = alias;
	link.m_gamePort = way.m_port;
	link.m_number = number;
	link.m_isGuest = false;
	link.m_isOpen = true;
	link.m_way = way;
	link.m_heardTime = now;
	memcpy(link.m_open, packet, OPEN_SIZE);
	memcpy(link.m_answer, answer, OPEN_SIZE);
	handshake.GetCiphers(link.m_sending, link.m_receiving);
	SendRaw(file, answer, OPEN_SIZE, way.m_address, way.m_port);
}

static void OnAnswer(int file, const uint8_t *packet, const Way &way, int64_t now)
{
	const uint32_t number = (uint32_t)ReadNumber(packet + HEAD, 4);
	for (Link &link : s_links)
	{
		if (!link.m_isGuest || link.m_file != file || !link.m_handshake || link.m_isOpen || link.m_number != number)
			continue;
		Handshake handshake = *link.m_handshake;		// a false answer must not spoil it
		uint8_t nothing[1];
		if (!handshake.Read(nothing, packet + PROLOGUE_SIZE, HANDSHAKE_SIZE) || !handshake.GetCiphers(link.m_sending, link.m_receiving))
			return;
		link.m_handshake.reset();
		link.m_isOpen = true;
		link.m_counter = link.m_highest = 0;
		memset(link.m_seen, 0, sizeof(link.m_seen));
		link.m_way = way;
		link.m_heardTime = link.m_directTime = now;
		SendSealed(link, NULL, 0);
		return;
	}
}

// Returns the size of the packet for the game, -1: there is none
static int OnData(int file, const uint8_t *packet, int size, const Way &way, int64_t now, void *data, int maxSize, uint32_t &alias, uint16_t &port)
{
	const uint32_t number = (uint32_t)ReadNumber(packet + HEAD, 4);
	const uint64_t counter = ReadNumber(packet + 12, 8);
	const int contentSize = size - DATA_HEAD - TAG_SIZE;
	uint8_t content[MAX_SIZE];
	for (Link &link : s_links)
	{
		if (link.m_file != file || !link.m_isOpen || link.m_number != number)
			continue;
		// m_seen has the counters plus 1
		if (counter == UINT64_MAX || (link.m_highest > counter && link.m_highest - counter >= WINDOW) || link.m_seen[counter % WINDOW] == counter + 1)
			return -1;
		if (!link.m_receiving.Open(content, packet + DATA_HEAD, size - DATA_HEAD, packet, DATA_HEAD, counter))
			return -1;
		link.m_seen[counter % WINDOW] = counter + 1;
		// An empty packet only tries the direct way. The host answers it there, and when that arrives, the guest goes over to it, and the host follows with the first real packet
		const bool isNew = counter >= link.m_highest, isOverServer = IsRelay(way.m_address), wasOverServer = IsRelay(link.m_way.m_address);
		if (isNew)
			link.m_highest = counter;
		// Others are still on their way over the server then, which changes nothing: back there the guest only goes in ChooseWay
		if (!isOverServer)
			link.m_directTime = now;
		if (isOverServer != wasOverServer && link.m_isGuest)
		{
			if (wasOverServer)
				link.m_way = way;
		}
		else if (isOverServer != wasOverServer && contentSize == 0)
		{
			if (wasOverServer)
				SendSealedTo(link, NULL, 0, way);
		}
		else if (isNew)
			link.m_way = way;		// a router may give another port in the middle of the game
		link.m_heardTime = now;
		link.m_isConfirmed = true;
		if (contentSize == 0 || contentSize > maxSize)
			return -1;
		memcpy(data, content, contentSize);
		alias = link.m_alias;
		port = link.m_gamePort;
		return contentSize;
	}
	return -1;
}

// Returns the size of the packet for the game, -1: there is none. inner: then there is one of another tunnel in its place, which came over the server and has to be looked at
static int OnPacket(int file, uint8_t *packet, int received, Way &way, int64_t now, void *data, int size, uint32_t &address, uint16_t &port, int &inner)
{
	inner = -1;
	if (received < HEAD || memcmp(packet, "FOTU", 4) || packet[4] != TUNNEL_VERSION)
		return -1;
	switch (packet[5])
	{
	case TUNNEL_ASK:
		if (received == ASK_SIZE && MayAnswer(now))
		{
			uint8_t answer[KEY_PACKET_SIZE];
			WriteHead(answer, TUNNEL_KEY);
			memcpy(answer + HEAD, packet + HEAD, 8);
			memcpy(answer + HEAD + 8, s_publicKey, KEY_SIZE);
			SendRaw(file, answer, sizeof(answer), way.m_address, way.m_port);
		}
		break;
	case TUNNEL_KEY:
		for (auto &entry : s_peers)
		{
			Peer &peer = entry.second;
			if (received != KEY_PACKET_SIZE || peer.m_hasKey || memcmp(peer.m_question, packet + HEAD, 8))
				continue;
			uint8_t code[CODE_SIZE];
			GetCode(code, packet + HEAD + 8);
			if (peer.m_hasCode && memcmp(code, peer.m_code, CODE_SIZE))
			{
				peer.m_wrongCode = true;
				continue;
			}
			memcpy(peer.m_key, packet + HEAD + 8, KEY_SIZE);
			peer.m_hasKey = true;
			for (Link &link : s_links)		// goes on at once
			{
				if (link.m_file == file && link.m_alias == entry.first && !link.m_isOpen)
				{
					link.m_askTime = now - RETRY_TIME;
					GoOn(link, peer, now);
				}
			}
		}
		break;
	case TUNNEL_OPEN:
		if (received == OPEN_SIZE)
			OnOpen(file, packet, way, now);
		break;
	case TUNNEL_ANSWER:
		if (received == OPEN_SIZE)
			OnAnswer(file, packet, way, now);
		break;
	case TUNNEL_DATA:
		if (received >= DATA_HEAD + TAG_SIZE)
		{
			uint8_t content[MAX_SIZE];
			const int result = OnData(file, packet, received, way, now, content, MAX_SIZE, address, port);
			if (result < 0)
				break;
			auto peer = s_peers.find(address);
			if (peer != s_peers.end() && peer->second.m_isServer && result >= RELAY_HEAD && !memcmp(content, "FORL", 4))
			{
				if (IsRelay(way.m_address))		// not twice
					break;
				const uint32_t number = (uint32_t)ReadNumber(content + 4, 4);
				inner = result - RELAY_HEAD;
				memcpy(packet, content + RELAY_HEAD, inner);
				way = { MakeRelay(address, number), 0 };
				break;
			}
			if (result > size)
				break;
			memcpy(data, content, result);
			return result;
		}
		break;
	}
	return -1;
}

int ReceiveTunnel(int file, void *data, int size, uint32_t &address, uint16_t &port)
{
	uint8_t packet[MAX_SIZE + 1];		// a packet that is too long shows by this byte
	std::lock_guard<std::mutex> lock(s_lock);
	const int companion = FindCompanion(file);
	int inner = -1;			// size of a packet that came over the server
	Way way;
	for (;;)
	{
		if (inner >= 0)
		{
			const int result = OnPacket(file, packet, inner, way, GetNow(), data, size, address, port, inner);
			if (result >= 0)
				return result;
			continue;
		}
		uint32_t from;
		bool isIPv6 = false;
		way = Way();
		int received = ReceiveUdp(file, packet, sizeof(packet), from, way.m_port);
		if (received >= 0)
			way.m_address = UdpAddress::FromIPv4(from);
		else if (companion >= 0)
		{
			isIPv6 = true;
			received = ReceiveUdp6(companion, packet, sizeof(packet), way.m_address, way.m_port);
		}
		if (received < 0)
			return -1;
		if (received > MAX_SIZE || IsRelay(way.m_address) || (s_mayCome && !s_mayCome(way.m_address)))
			continue;
		if (received < HEAD || memcmp(packet, "FOTU", 4))
		{
			if (isIPv6)		// only comes through a tunnel, or from the server with the list
			{
				from = 0;
				for (const auto &entry : s_listAddresses)
				{
					if (received >= 4 && !memcmp(packet, "FOLS", 4) && entry.second.IsSameHost(way.m_address))
						from = entry.first;
				}
				if (!from)
					continue;
			}
			else if (IsTunnel(from))
				continue;
			if (received > size)
				continue;
			memcpy(data, packet, received);
			address = from;
			port = way.m_port;
			return received;
		}
		const int result = OnPacket(file, packet, received, way, GetNow(), data, size, address, port, inner);
		if (result >= 0)
			return result;
	}
}
