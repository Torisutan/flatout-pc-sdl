// No network yet.
#include "../src/Udp.h"

int OpenUdp() { return -1; }
void CloseUdp(int) {}
bool BindUdp(int, uint32_t, uint16_t) { return false; }
bool ShareUdp(int) { return false; }
bool SendUdp(int, const void *, int, uint32_t, uint16_t) { return false; }
int ReceiveUdp(int, void *, int, uint32_t &, uint16_t &) { return -1; }
bool WaitUdp(const int *, int, int) { return false; }
int GetUdpAddresses(uint32_t *, int) { return 0; }
