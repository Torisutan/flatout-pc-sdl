// Joining a network game by its address, see include/JoinAddress.h.
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <deque>
#include <thread>
#include <windows.h>
#include <SDL3/SDL.h>
#include "../../include/JoinAddress.h"
#include "../../include/Settings.h"
#include "AddressLookup.h"
#include "OptionList.h"
#include "Cipher.h"
#include "Port.h"
#include "System.h"
#include "Tunnel.h"

static bool s_typing;
static std::deque<char> s_typed;

static std::shared_ptr<AddressLookup> s_search;		// the thread that looks up a name keeps its own, a newer one replaces it here

void PortTypeAddress(bool typing)
{
	s_typing = typing;
	s_typed.clear();
}

bool PortIsTypingAddress() { return s_typing; }

int PortMixNumber(int number)
{
	SDL_Time now = 0;
	SDL_GetCurrentTime(&now);		// in nanoseconds
	uint64_t mixed = (uint64_t)now ^ SDL_GetPerformanceCounter() << 20;
	mixed = (mixed ^ mixed >> 30) * 0xBF58476D1CE4E5B9ull;
	mixed = (mixed ^ mixed >> 27) * 0x94D049BB133111EBull;
	return number ^ (int)(mixed >> 32);
}

static bool IsOfAddress(int character) { return character > 0 && character < 128 && (isalnum(character) || strchr(".-:[]%#", character)); }

bool PortTypeKey(int key)
{
	if (!s_typing || key == VK_RETURN || key == VK_ESCAPE || key == VK_UP || key == VK_DOWN || key == VK_LEFT || key == VK_RIGHT)
		return false;
	WORD characters[2] = {};
	if (key == VK_BACK || key == VK_DELETE)
		s_typed.push_back('\b');
	else if (key == 'V' && SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))
	{
		if (char *text = SDL_GetClipboardText())
		{
			int count = 0;
			for (const char *c = text; *c && count < MAX_ADDRESS_TEXT; c++)
			{
				if (IsOfAddress((unsigned char)*c))
				{
					s_typed.push_back(*c);
					count++;
				}
			}
			SDL_free(text);
		}
	}
	else if (ToAscii(key, 0, NULL, characters, 0) == 1 && IsOfAddress(characters[0]))
		s_typed.push_back((char)characters[0]);
	return true;
}

int PortGetTypedCharacter()
{
	if (s_typed.empty())
		return 0;
	char character = s_typed.front();
	s_typed.pop_front();
	return character;
}

bool SplitAddress(const std::string &text, std::string &host, int &port)
{
	host = text;
	size_t end = std::string::npos;		// the ":" before the port
	if (text[0] == '[')
	{
		size_t bracket = text.find(']');
		if (bracket == std::string::npos || (bracket + 1 < text.size() && text[bracket + 1] != ':'))
			return false;
		host = text.substr(1, bracket - 1);
		if (bracket + 1 < text.size())
			end = bracket + 1;
	}
	else if (text.find(':') == text.rfind(':'))		// more than one: IPv6 without a port
	{
		end = text.find(':');
		host = text.substr(0, end);
	}
	if (end != std::string::npos)
	{
		std::string number = text.substr(end + 1);
		if (number.empty() || number.size() > 5 || number.find_first_not_of("0123456789") != std::string::npos)
			return false;
		port = atoi(number.c_str());
	}
	return !host.empty() && port >= 1 && port <= 65535;
}

std::shared_ptr<AddressLookup> LookUpAddress(const std::string &host, int port)
{
	auto lookup = std::make_shared<AddressLookup>();
	lookup->m_port = htons(port);
	if (host.find_first_not_of("0123456789.") == std::string::npos)
	{
		lookup->m_address = inet_addr(host.c_str());
		if (lookup->m_address == INADDR_NONE || lookup->m_address == 0)
			return NULL;
		lookup->m_all.push_back(UdpAddress::FromIPv4(lookup->m_address));
		lookup->m_known = true;
	}
	else
		std::thread([lookup, host]() {
			UdpAddress addresses[8];
			int count = FindUdpAddresses(host.c_str(), addresses, 8);
			std::lock_guard<std::mutex> lock(lookup->m_lock);
			lookup->m_all.assign(addresses, addresses + count);
			for (int i = count - 1; i >= 0; i--)
			{
				if (addresses[i].IsIPv4())
				{
					lookup->m_address = addresses[i].GetIPv4();
					lookup->m_known = true;
				}
			}
		}).detach();
	return lookup;
}

// What is typed always goes through a tunnel, see Tunnel.h: no version without them has ever answered there
static uint32_t s_tunnel;		// 0: not open yet
static bool s_hasCode;
static uint8_t s_code[CODE_SIZE];

// Also with "#" and the code of the host
static bool SplitCode(const std::string &text, std::string &host, int &port, bool &hasCode, uint8_t *code)
{
	const size_t end = text.find('#');
	hasCode = end != std::string::npos;
	return (!hasCode || ReadCode(text.substr(end + 1), code)) && SplitAddress(text.substr(0, end), host, port);
}

uint32_t OpenTunnelTo(const char *text, int &port)
{
	std::string host;
	bool hasCode;
	uint8_t code[CODE_SIZE];
	UdpAddress addresses[8];
	if (!SplitCode(text, host, port, hasCode, code))
		return 0;
	const int count = FindUdpAddresses(host.c_str(), addresses, 8);
	return count > 0 ? OpenTunnel(std::vector<UdpAddress>(addresses, addresses + count), hasCode ? code : NULL) : 0;
}

bool PortSetSearchAddress(const char *text)
{
	s_search.reset();
	s_tunnel = 0;
	s_hasCode = false;
	if (!text[0])
		return true;
	std::string host;
	int port = g_settings.m_port;
	bool hasCode;
	if (!SplitCode(text, host, port, hasCode, s_code))
		return false;
	// The search has the port behind it
	int searchPort = port + g_settings.m_broadcastPort - g_settings.m_port;
	if (searchPort < 1 || searchPort > 65535)
		return false;
	s_search = LookUpAddress(host, port);
	if (!s_search)
		return false;
	s_hasCode = hasCode;
	SaveAddress(text);
	return true;
}

bool PortStartSearch()
{
	return s_search != NULL;
}

bool PortHasWrongCode() { return s_tunnel && GetTunnelState(s_tunnel) == TUNNEL_WRONG_CODE; }

bool PortNeedsCode() { return s_search && s_hasCode; }

bool PortGetSearchAddress(unsigned int *address, unsigned short *port)
{
	if (!s_search)
		return false;
	*port = s_search->m_port;
	if (!s_tunnel)
	{
		std::vector<UdpAddress> addresses = s_search->GetAll();
		if (addresses.empty())
			return false;
		s_tunnel = OpenTunnel(addresses, s_hasCode ? s_code : NULL);
	}
	*address = s_tunnel;
	return true;
}

// The key of this player as a host stays the same, and with it the code
static void ReadKey()
{
	uint8_t key[KEY_SIZE];
	const std::string name = FindPath((GetFolderOf("Savegame") + "Savegame/network.key").c_str());
	FILE *file = fopen(name.c_str(), "rb");
	bool isGood = file && fread(key, 1, KEY_SIZE, file) == (size_t)KEY_SIZE;
	if (file)
		fclose(file);
	if (!isGood)
	{
		FillRandom(key, KEY_SIZE);
		int created = open(name.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);		// only for this user
		if (created < 0 || write(created, key, KEY_SIZE) != KEY_SIZE)
			fprintf(stderr, "cannot write %s, the next start has another code for network games\n", name.c_str());
		if (created >= 0)
			close(created);
	}
	SetTunnelKey(key);
	memset(key, 0, sizeof(key));
}

void PortHostTunnels(bool isHost)
{
	static bool isRead;
	if (isHost && !isRead)
		ReadKey();
	isRead |= isHost;
	SetTunnelHost(isHost);
}

bool PortIsTunnel(unsigned int address) { return IsTunnel(address); }

const char *PortGetHostCode()
{
	static std::string code;
	code = GetTunnelCode();
	return code.c_str();
}

const char *PortGetSavedAddress() { return GetSavedAddress(); }

bool PortMayAnswerSearch()
{
	static unsigned int second;
	static int count;
	unsigned int now = GetClock() / 1000;
	if (now != second)
		count = 0;
	second = now;
	return count++ < 20;
}

const char *PortTranslate(const char *text) { return TranslateOption(text, g_settings.m_language); }
