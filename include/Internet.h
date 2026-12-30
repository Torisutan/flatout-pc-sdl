// port: the list of internet games, which comes from a server that the player has chosen ("server = " in Savegame/port.cfg or --server). Without one no packet
// goes anywhere. All packets go through the socket of the race, because the routers open the way for that one. Addresses and ports are as in the network.
#ifndef INTERNET_H
#define INTERNET_H

bool PortHasServer();
void PortSetInternetSearch(bool on);	// the menu shows the games of the server too
bool PortIsServerSilent();				// the server has not answered this search
void PortAskInternet();					// asks the server, if that was chosen
void PortOpenToInternet(bool open);		// whether the next game that this machine hosts shall be in the list

// Of the host, in every picture: what the others see of the game, 0: there is none that can be joined
void PortTellInternet(const void *info, int size);
// The next game that has come from the server. False: there is no other
bool PortTakeInternetGame(void *info, int size, unsigned int *address, unsigned short *port);
bool PortIsInternetGame(unsigned int address, unsigned short port);
void PortJoinInternetGame(unsigned int address, unsigned short port);	// if it is one: its host shall open the way

// The next packet to send, returns its size or 0
int PortGetInternetPacket(const void **data, unsigned int *address, unsigned short *port);
// From the thread of the network. True: the packet belongs to the list and not to the race
bool PortReceiveInternet(const void *data, int size, unsigned int address, unsigned short port);

unsigned int PortGetCarNumber();		// the same for all whose cars break and collide alike

#endif
