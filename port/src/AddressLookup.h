// An address that somebody has typed: "1.2.3.4", "name.net" or "2001:db8::1", also with ":PORT", which needs "[2001:db8::1]:PORT". Names are looked up in a thread, which can take seconds.
#ifndef PORT_ADDRESSLOOKUP_H
#define PORT_ADDRESSLOOKUP_H
#include <stdint.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "Udp.h"

struct AddressLookup
{
	std::mutex m_lock;
	std::vector<UdpAddress> m_all;	// both kinds, empty: not known yet
	uint16_t m_port = 0;			// as in the network, always known

	std::vector<UdpAddress> GetAll()
	{
		std::lock_guard<std::mutex> lock(m_lock);
		return m_all;
	}
};
bool SplitAddress(const std::string &text, std::string &host, int &port);	// false: it can be no address. The port stays as it is when there is none
bool SplitCode(const std::string &text, std::string &host, int &port, bool &hasCode, uint8_t *code);	// also with "#" and a code of Tunnel.h behind it
uint32_t OpenTunnelTo(const char *text, int &port);		// waits for the name, 0: it can be no address
std::shared_ptr<AddressLookup> LookUpAddress(const std::string &host, int port);	// NULL: it can be no address

#endif
