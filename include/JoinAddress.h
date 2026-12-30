// port: joining a network game by its address, for games that are not in the local network. The search asks this address too, so the game is in
// the list as all others are. Addresses and ports are in the byte order of the network.
#ifndef JOINADDRESS_H
#define JOINADDRESS_H

const int MAX_ADDRESS_TEXT = 40;

// The keyboard of the menu gets the keys that an address needs, and letters come from the real keyboard too
void PortTypeAddress(bool typing);
bool PortIsTypingAddress();
bool PortTypeKey(int virtualKey);		// a key was pressed. True: it was a letter for the address, the menu must not have it
int PortGetTypedCharacter();			// '\b' deletes, 0: there is none

// "1.2.3.4", "name.net", both also with ":PORT". Empty: only the local network. False: this can be no address.
// A name is looked up in the background, PortGetSearchAddress returns false until then
bool PortSetSearchAddress(const char *text);
bool PortGetSearchAddress(unsigned int *address, unsigned short *port);		// the port is that of the game, not of the search
const char *PortGetSavedAddress();		// the last one that was typed

// Whether a search from outside may be answered: only a few each second, as anybody can send one in the name of somebody else
bool PortMayAnswerSearch();
// For the numbers of machines, players and games: the random numbers of the game begin with the second in which it was started. RETAIL BUG 20
int PortMixNumber(int number);
// Whether the files of the game have it, for numbers from the network
bool PortIsLevel(int level);
bool PortIsCar(int car, int skin);		// the car counted from 0
const char *PortTranslate(const char *text);	// into the language of the game

#endif
