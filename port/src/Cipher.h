// The encryption between two copies of the game: the handshake Noise_NK_25519_ChaChaPoly_BLAKE2b of https://noiseprotocol.org/noise.html, with the calculations of
// third_party/monocypher. Nothing of it is of our own making, tools/tunneltest.cpp compares it with published values.
//
// The guest knows the public key of the host before. Only the owner of the secret one can answer, and both add a new key for each connection, so nobody can read
// later what was recorded, not even with the key of the host.
#ifndef PORT_CIPHER_H
#define PORT_CIPHER_H
#include <stdint.h>

const int KEY_SIZE = 32, TAG_SIZE = 16, HANDSHAKE_SIZE = KEY_SIZE + TAG_SIZE;	// what a message of the handshake has on top of its content

void MakePublicKey(uint8_t *publicKey, const uint8_t *secretKey);
void HashBytes(uint8_t *hash, int hashSize, const char *purpose, const void *data, int size);

// One direction. The same counter must never be used for two contents
struct Cipher
{
	uint8_t m_key[KEY_SIZE] = {};

	~Cipher();
	// TAG_SIZE bytes more come out. "open" can be read by everybody, but not changed
	void Seal(uint8_t *to, const void *content, int size, const void *open, int openSize, uint64_t counter) const;
	bool Open(uint8_t *to, const uint8_t *sealed, int size, const void *open, int openSize, uint64_t counter) const;	// the size has the tag in it
};

// The guest writes the first message, the host the second one, then both have the keys
class Handshake
{
public:
	Handshake(bool isGuest, const void *prologue, int prologueSize, const uint8_t *hostKey, const uint8_t *newKey);	// the guest has the public key of the host, the host its secret one
	~Handshake();
	bool Write(uint8_t *to, const void *content = nullptr, int size = 0);		// HANDSHAKE_SIZE bytes more
	bool Read(uint8_t *to, const uint8_t *message, int size);		// false: it is not what the other side should have sent, the handshake is over
	bool GetCiphers(Cipher &sending, Cipher &receiving) const;

private:
	void MixHash(const void *data, int size);
	bool MixKey(const uint8_t *secretKey, const uint8_t *publicKey);

	bool m_isGuest;
	int m_step = 0;
	uint8_t m_hostKey[KEY_SIZE], m_newKey[KEY_SIZE], m_otherKey[KEY_SIZE] = {}, m_chain[64] = {}, m_hash[64] = {};
	Cipher m_cipher;
};

#endif
