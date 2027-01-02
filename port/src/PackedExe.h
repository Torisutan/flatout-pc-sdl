// An exe that somebody has made smaller with UPX, as the one that GOG has sold since 2013. Its texts can only be found after unpacking.
#ifndef PORT_PACKEDEXE_H
#define PORT_PACKEDEXE_H
#include <string>

bool IsPackedExe(const std::string &exe);
std::string UnpackExe(const std::string &exe);	// what the program would find in its memory, except for the targets of jumps. Empty: it cannot be unpacked

#endif
