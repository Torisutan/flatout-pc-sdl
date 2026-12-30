// Joining a network game by its address, see include/JoinAddress.h.
#include <ctype.h>
#include <string.h>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <windows.h>
#include <SDL3/SDL.h>
#include "../../include/JoinAddress.h"
#include "../../include/Settings.h"
#include "OptionList.h"
#include "Port.h"
#include "Udp.h"

static bool s_typing;
static std::deque<char> s_typed;

struct SearchAddress
{
	std::mutex m_lock;
	bool m_known = false;
	uint32_t m_address = 0;
	uint16_t m_port = 0;
};
static std::shared_ptr<SearchAddress> s_search;		// the thread that looks up a name keeps its own, a newer one replaces it here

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

bool PortSetSearchAddress(const char *text)
{
	s_search.reset();
	std::string host = text;
	if (host.empty())
		return true;
	int port = g_settings.m_port;
	size_t colon = host.find(':');
	if (colon != std::string::npos)
	{
		std::string number = host.substr(colon + 1);
		if (number.empty() || number.size() > 5 || number.find_first_not_of("0123456789") != std::string::npos)
			return false;
		port = atoi(number.c_str());
		host.resize(colon);
	}
	// The search has the port behind it
	int searchPort = port + g_settings.m_broadcastPort - g_settings.m_port;
	if (host.empty() || port < 1 || port > 65535 || searchPort < 1 || searchPort > 65535)
		return false;
	auto search = std::make_shared<SearchAddress>();
	search->m_port = htons(port);
	if (host.find_first_not_of("0123456789.") == std::string::npos)
	{
		search->m_address = inet_addr(host.c_str());
		if (search->m_address == INADDR_NONE || search->m_address == 0)
			return false;
		search->m_known = true;
	}
	else
		std::thread([search, host]() {
			uint32_t address;
			if (!FindUdpAddress(host.c_str(), address))
				return;
			std::lock_guard<std::mutex> lock(search->m_lock);
			search->m_address = address;
			search->m_known = true;
		}).detach();
	s_search = search;
	SaveAddress(text);
	return true;
}

bool PortGetSearchAddress(unsigned int *address, unsigned short *port)
{
	if (!s_search)
		return false;
	std::lock_guard<std::mutex> lock(s_search->m_lock);
	*address = s_search->m_address;
	*port = s_search->m_port;
	return s_search->m_known;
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
