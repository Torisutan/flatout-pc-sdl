// An address that somebody has typed: "1.2.3.4" or "name.net", both also with ":PORT". Names are looked up in a thread, which can take seconds.
#ifndef PORT_ADDRESSLOOKUP_H
#define PORT_ADDRESSLOOKUP_H
#include <stdint.h>
#include <memory>
#include <mutex>
#include <string>

struct AddressLookup
{
	std::mutex m_lock;
	bool m_known = false;		// the address, the port always is
	uint32_t m_address = 0;		// both as in the network
	uint16_t m_port = 0;

	bool Get(uint32_t &address, uint16_t &port)
	{
		std::lock_guard<std::mutex> lock(m_lock);
		address = m_address;
		port = m_port;
		return m_known;
	}
};
bool SplitAddress(const std::string &text, std::string &host, int &port);	// false: it can be no address. The port stays as it is when there is none
std::shared_ptr<AddressLookup> LookUpAddress(const std::string &host, int port);	// NULL: it can be no address

#endif
