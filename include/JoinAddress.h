// port: joining a network game by its address, for games that are not in the local network. The search asks this address too, so the game is in
// the list as all others are. Addresses and ports are in the byte order of the network.
#ifndef JOINADDRESS_H
#define JOINADDRESS_H

const int MAX_ADDRESS_TEXT = 72;

// The keyboard of the menu gets the keys that an address needs, and letters come from the real keyboard too
void PortTypeAddress(bool typing);
bool PortIsTypingAddress();
bool PortTypeKey(int virtualKey);		// a key was pressed. True: it was a letter for the address, the menu must not have it
int PortGetTypedCharacter();			// '\b' deletes, 0: there is none

// "1.2.3.4", "name.net", "2001:db8::1", also with ":PORT" ("[2001:db8::1]:PORT"), and with the code of the host behind it: "name.net#K7QM-2XPA-9RTD-4HWE". Empty: only the local network. False: this can be no address.
// A name is looked up in the background, PortGetSearchAddress returns false until then
bool PortSetSearchAddress(const char *text);
bool PortGetSearchAddress(unsigned int *address, unsigned short *port);		// the port is that of the game, not of the search
bool PortStartSearch();		// a new search. True: with a typed address
bool PortHasWrongCode();	// somebody answers there, but with another code
bool PortNeedsCode();		// a code was typed: only the game at this address counts
const char *PortGetSavedAddress();		// the last one that was typed

// Whether a search from outside may be answered: only a few each second, as anybody can send one in the name of somebody else
bool PortMayAnswerSearch();
// For the numbers of machines, players and games: the random numbers of the game begin with the second in which it was started. RETAIL BUG 20
int PortMixNumber(int number);
// Whether the files of the game have it, for numbers from the network
bool PortIsLevel(int level);
bool PortIsCar(int car, int skin);		// the car counted from 0
const char *PortTranslate(const char *text);	// into the language of the game

// Encrypted connections, also over IPv6 (port/src/Tunnel.h). They have addresses that exist nowhere, and mean nothing to other machines
bool PortIsTunnel(unsigned int address);
void PortHostTunnels(bool isHost);			// whether others may connect to this machine
const char *PortGetHostCode();				// "K7QM-2XPA-9RTD-4HWE", behind the address the others know with it that it is this machine
const unsigned int PORT_NOWHERE = 0xC0000201;	// 192.0.2.1, in the order of this machine: exists nowhere either, but every version can send there. The host relays

#endif
