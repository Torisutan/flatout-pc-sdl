// Joining a network game by its address, see include/JoinAddress.h.
#include <ctype.h>
#include <string.h>
#include <deque>
#include <thread>
#include <windows.h>
#include <SDL3/SDL.h>
#include "../../include/JoinAddress.h"
#include "../../include/Settings.h"
#include "AddressLookup.h"
#include "OptionList.h"
#include "Port.h"
#include "Udp.h"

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

static bool IsOfAddress(int character) { return character < 128 && (isalnum(character) || character == '.' || character == '-' || character == ':'); }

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
	size_t colon = host.find(':');
	if (colon != std::string::npos)
	{
		std::string number = host.substr(colon + 1);
		if (number.empty() || number.size() > 5 || number.find_first_not_of("0123456789") != std::string::npos)
			return false;
		port = atoi(number.c_str());
		host.resize(colon);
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
		lookup->m_known = true;
	}
	else
		std::thread([lookup, host]() {
			uint32_t address;
			if (!FindUdpAddress(host.c_str(), address))
				return;
			std::lock_guard<std::mutex> lock(lookup->m_lock);
			lookup->m_address = address;
			lookup->m_known = true;
		}).detach();
	return lookup;
}

bool PortSetSearchAddress(const char *text)
{
	s_search.reset();
	if (!text[0])
		return true;
	std::string host;
	int port = g_settings.m_port;
	if (!SplitAddress(text, host, port))
		return false;
	// The search has the port behind it
	int searchPort = port + g_settings.m_broadcastPort - g_settings.m_port;
	if (searchPort < 1 || searchPort > 65535)
		return false;
	s_search = LookUpAddress(host, port);
	if (!s_search)
		return false;
	SaveAddress(text);
	return true;
}

bool PortGetSearchAddress(unsigned int *address, unsigned short *port) { return s_search && s_search->Get(*address, *port); }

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
