// Tests the encryption (port/src/Cipher.cpp) with published values and the tunnel (port/src/Tunnel.cpp) with real sockets on this machine:
//   ninja -C BUILD tunneltest && BUILD/tunneltest
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <functional>
#include <thread>
#include "../port/src/Cipher.h"
#include "../port/src/Tunnel.h"

static int s_failed;
static void Pause(int milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }
#define CHECK(condition) do { if (!(condition)) { printf("line %d: %s\n", __LINE__, #condition); s_failed++; } } while (0)

typedef std::vector<uint8_t> Bytes;
static Bytes FromHex(const char *text)
{
	Bytes bytes;
	for (; *text; text += 2)
		bytes.push_back((uint8_t)strtol(std::string(text, 2).c_str(), NULL, 16));
	return bytes;
}

// The values of the library "cacophony" (https://github.com/haskell-cryptography/cacophony, vectors/cacophony.txt) for Noise_NK_25519_ChaChaPoly_BLAKE2b
static void TestCipher()
{
	const Bytes prologue = FromHex("4a6f686e2047616c74"), hostKey = FromHex("4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893"),
		publicKey = FromHex("31e0303fd6418d2f8c0e78b91f22e8caed0fbe48656dcf4767e4834f701b8f62"),
		guestNew = FromHex("893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a"), hostNew = FromHex("bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b");
	const char *const values[6][2] = {
		{ "4c756477696720766f6e204d69736573", "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c7944f3041e39b0c8ba56008f2d1183fea6ac83564ead0267b0842ec4c521ed1e1407" },
		{ "4d757272617920526f746862617264", "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088432281dcc1835131f305dca14525e15e27d1f32294aa835e40fc18be480c1db9" },
		{ "462e20412e20486179656b", "357e24e9f28ba22080666f7efacc01b2a0a4e358e742aeeff2aaf5" },
		{ "4361726c204d656e676572", "8b23b34ff3169de06a39551e969ca7876cc5122a4acff74bf2ec29" },
		{ "4a65616e2d426170746973746520536179", "5c104779b6f36e59fca73ed94b0ae092eae1d76dd109caf5060aaaedba385d7076" },
		{ "457567656e2042f6686d20766f6e2042617765726b", "34ae0518d0cd3aa641ed372ea94935ceecd87f8c4b422ce21a33d3f6f5493891e3e915d83f" } };
	uint8_t key[KEY_SIZE], buffer[128];
	MakePublicKey(key, hostKey.data());
	CHECK(!memcmp(key, publicKey.data(), KEY_SIZE));
	Handshake sides[2] = { { true, prologue.data(), (int)prologue.size(), publicKey.data(), guestNew.data() }, { false, prologue.data(), (int)prologue.size(), hostKey.data(), hostNew.data() } };
	Cipher sending[2], receiving[2];
	for (int i = 0; i < 6; i++)
	{
		const Bytes content = FromHex(values[i][0]), sealed = FromHex(values[i][1]);
		const int from = i % 2;
		if (i == 2)
			CHECK(sides[0].GetCiphers(sending[0], receiving[0]) && sides[1].GetCiphers(sending[1], receiving[1]));
		if (i < 2)
			CHECK(sides[from].Write(buffer, content.data(), (int)content.size()));
		else
			sending[from].Seal(buffer, content.data(), (int)content.size(), NULL, 0, i / 2 - 1);
		CHECK(!memcmp(buffer, sealed.data(), sealed.size()));
		if (i < 2)
			CHECK(sides[1 - from].Read(buffer, sealed.data(), (int)sealed.size()));
		else
			CHECK(receiving[1 - from].Open(buffer, sealed.data(), (int)sealed.size(), NULL, 0, i / 2 - 1));
		CHECK(!memcmp(buffer, content.data(), content.size()));
	}
	// Every changed bit shows
	const uint8_t content[4] = { 1, 2, 3, 4 };
	uint8_t sealed[20], open[3] = { 5, 6, 7 };
	sending[0].Seal(sealed, content, 4, open, 3, 9);
	CHECK(receiving[1].Open(buffer, sealed, 20, open, 3, 9) && !receiving[1].Open(buffer, sealed, 20, open, 3, 10) && !receiving[1].Open(buffer, sealed, 20, open, 2, 9));
	for (int bit = 0; bit < 160; bit++)
	{
		sealed[bit / 8] ^= 1 << bit % 8;
		CHECK(!receiving[1].Open(buffer, sealed, 20, open, 3, 9));
		sealed[bit / 8] ^= 1 << bit % 8;
	}
}

static void TestCode()
{
	uint8_t code[CODE_SIZE], read[CODE_SIZE];
	for (int i = 0; i < 1000; i++)
	{
		FillRandom(code, CODE_SIZE);
		std::string text = WriteCode(code);
		CHECK(text.size() == 19 && ReadCode(text, read) && !memcmp(code, read, CODE_SIZE));
		for (char &character : text)
			character = (char)tolower(character);
		CHECK(ReadCode(text, read) && !memcmp(code, read, CODE_SIZE));
	}
	for (const char *text : { "", "2345-6789-ABCD-EFG", "2345-6789-ABCD-EFGHJ", "2345-6789-ABCD-EFG0", "2345-6789-ABCD-EFG\xE4" })
		CHECK(!ReadCode(text, read));
}

const int HOST = 41200, GUEST = 41210, MIDDLE = 41220;
static int s_hostFile, s_guestFile;
static const int WAIT = 20;

static int Open(int port)
{
	int file = OpenUdp();
	CHECK(BindUdp(file, 0, htons(port)));
	BindTunnel(file, htons(port), false);
	return file;
}

struct Packet
{
	std::string m_text;
	uint32_t m_address = 0;
	uint16_t m_port = 0;
};
static bool Take(int file, Packet &packet)
{
	char data[600];
	int size = ReceiveTunnel(file, data, sizeof(data), packet.m_address, packet.m_port);
	if (size >= 0)
		packet.m_text.assign(data, size);
	return size >= 0;
}
static void Wait() { Pause(WAIT); }

// Until nothing has come for a while: some systems deliver late, even on one machine
static void Drain(const std::function<void()> &between = []() {})
{
	Packet packet;
	for (int quiet = 0; quiet < 6; quiet++)
	{
		Pause(10);
		between();
		while (Take(s_hostFile, packet) || Take(s_guestFile, packet))
			quiet = 0;
	}
}

// Sends until the host has got it. True: it arrived, and the answer too
static bool Talk(uint32_t alias, int port, const std::function<void()> &between = []() {})
{
	Packet packet, answer;
	for (int i = 0; i < 15; i++)
	{
		SendTunnel(s_guestFile, "question", 8, alias, htons(port));
		for (int j = 0; j < 3; j++)
		{
			Wait();
			between();
			if (Take(s_hostFile, packet))
			{
				CHECK(packet.m_text == "question" && IsTunnel(packet.m_address) && packet.m_address != alias);
				CHECK(SendTunnel(s_hostFile, "answer", 6, packet.m_address, packet.m_port));
			}
			if (Take(s_guestFile, answer))
			{
				CHECK(answer.m_text == "answer" && answer.m_address == alias && answer.m_port == htons(port));
				Drain(between);
				return true;
			}
		}
	}
	Drain(between);
	return false;
}

static std::vector<UdpAddress> Find(std::vector<const char *> names)
{
	std::vector<UdpAddress> addresses;
	for (const char *name : names)
	{
		UdpAddress found[4];
		int count = FindUdpAddresses(name, found, 4);
		CHECK(count > 0);
		addresses.insert(addresses.end(), found, found + count);
	}
	return addresses;
}

static void TestTunnel()
{
	uint8_t secret[KEY_SIZE], code[CODE_SIZE], wrong[CODE_SIZE];
	Packet packet;
	s_hostFile = Open(HOST);
	s_guestFile = Open(GUEST);
	const bool hasIPv6 = GetTunnelFile(s_hostFile) >= 0;
	FillRandom(secret, KEY_SIZE);
	SetTunnelKey(secret);
	CHECK(ReadCode(GetTunnelCode(), code));

	uint32_t alias = OpenTunnel(Find({ "127.0.0.1" }), code);
	CHECK(!Talk(alias, HOST) && GetTunnelState(alias) == TUNNEL_SEARCHING);		// is no host
	SetTunnelHost(true);
	CHECK(Talk(alias, HOST) && GetTunnelState(alias) == TUNNEL_KNOWN);
	CHECK(Talk(OpenTunnel(Find({ "127.0.0.1" }), NULL), HOST));
	if (hasIPv6)
	{
		CHECK(Talk(OpenTunnel(Find({ "::1" }), code), HOST));
		CHECK(Talk(OpenTunnel(Find({ "2001:db8::1", "192.0.2.1", "::1" }), code), HOST));	// the first two are nobody
	}
	else
		printf("no IPv6 here\n");
	memcpy(wrong, code, CODE_SIZE);
	wrong[9] ^= 1;
	uint32_t other = OpenTunnel(Find({ "127.0.0.1" }), wrong);
	CHECK(!Talk(other, HOST) && GetTunnelState(other) == TUNNEL_WRONG_CODE);

	// The old way stays, but cannot look like a tunnel
	CHECK(SendTunnel(s_guestFile, "plain", 5, inet_addr("127.0.0.1"), htons(HOST)));
	Pause(100);
	CHECK(Take(s_hostFile, packet) && packet.m_text == "plain" && packet.m_address == inet_addr("127.0.0.1") && packet.m_port == htons(GUEST));
	if (hasIPv6)
	{
		int plain = OpenUdp6(0, false);
		CHECK(SendUdp6(plain, "plain", 5, Find({ "::1" })[0], htons(HOST)));
		Wait();
		CHECK(!Take(s_hostFile, packet));
		CloseUdp(plain);
	}

	// Somebody between the two, who sees everything
	int middle = OpenUdp();
	CHECK(BindUdp(middle, 0, htons(MIDDLE)));
	std::vector<Bytes> seen;
	uint16_t guestPort = htons(GUEST);
	auto pass = [&](bool damage) {
		uint8_t data[1500];
		uint32_t from;
		uint16_t port;
		int size;
		while ((size = ReceiveUdp(middle, data, sizeof(data), from, port)) >= 0)
		{
			seen.push_back(Bytes(data, data + size));
			if (damage && size > 8)
				data[8 + rand() % (size - 8)] ^= 1 << rand() % 8;
			SendUdp(middle, data, size, inet_addr("127.0.0.1"), port == guestPort ? htons(HOST) : guestPort);
		}
	};
	alias = OpenTunnel(Find({ "127.0.0.1" }), code);
	CHECK(Talk(alias, MIDDLE, [&]() { pass(false); }));
	for (const Bytes &bytes : seen)
	{
		std::string text(bytes.begin(), bytes.end());
		CHECK(text.find("question") == std::string::npos && text.find("answer") == std::string::npos);
	}
	// All again, and to both
	const std::vector<Bytes> known = seen;		// all of them were delivered
	for (const Bytes &bytes : known)
	{
		SendUdp(middle, bytes.data(), (int)bytes.size(), inet_addr("127.0.0.1"), htons(HOST));
		SendUdp(middle, bytes.data(), (int)bytes.size(), inet_addr("127.0.0.1"), guestPort);
	}
	Pause(100);
	CHECK(!Take(s_hostFile, packet) && !Take(s_guestFile, packet));
	// Damaged ones never arrive, and spoil nothing
	for (int i = 0; i < 100; i++)
	{
		SendTunnel(s_guestFile, "question", 8, alias, htons(MIDDLE));
		Pause(1);
		pass(true);
	}
	Pause(100);
	pass(true);
	Pause(100);
	CHECK(!Take(s_hostFile, packet) && !Take(s_guestFile, packet));
	CHECK(Talk(alias, MIDDLE, [&]() { pass(false); }));
	CHECK(!Talk(OpenTunnel(Find({ "127.0.0.1" }), code), MIDDLE, [&]() { pass(true); }));

	// Nonsense of every kind, and more questions than are answered
	for (int i = 0; i < 100000; i++)
	{
		Bytes bytes = known[rand() % known.size()];
		bytes.resize(rand() % 3 ? bytes.size() : rand() % 1400);
		for (int j = rand() % 4; j > 0 && bytes.size() > 5; j--)
			bytes[5 + rand() % (bytes.size() - 5)] = (uint8_t)rand();
		SendUdp(middle, bytes.data(), (int)bytes.size(), inet_addr("127.0.0.1"), i % 2 ? htons(HOST) : guestPort);
		if (i % 50 == 0)
		{
			while (Take(s_hostFile, packet) || Take(s_guestFile, packet))
				CHECK(!IsTunnel(packet.m_address));
			uint8_t data[1500];
			uint32_t from;
			uint16_t port;
			while (ReceiveUdp(middle, data, sizeof(data), from, port) >= 0) {}
		}
	}
	Drain();
	Pause(1100);
	CHECK(Talk(alias, MIDDLE, [&]() { pass(false); }));		// who is in stays in
	CHECK(Talk(OpenTunnel(Find({ "127.0.0.1" }), code), HOST));	// and a new one gets in

	// Many guests: those that are gone make room
	for (int i = 0; i < 80; i++)
		CHECK(Talk(OpenTunnel(Find({ "127.0.0.1" }), code), HOST) || i >= 50);
	CloseTunnel(s_hostFile);
	CloseTunnel(s_guestFile);
	CloseUdp(s_hostFile);
	CloseUdp(s_guestFile);
	CloseUdp(middle);
}

int main()
{
	TestCipher();
	TestCode();
	TestTunnel();
	printf(s_failed ? "%d failed\n" : "all good\n", s_failed);
	return s_failed != 0;
}
