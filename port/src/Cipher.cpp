// See Cipher.h. The short names in the comments are those of the Noise specification.
#include <string.h>
#include "Cipher.h"
#include "../../third_party/monocypher/monocypher.h"

void MakePublicKey(uint8_t *publicKey, const uint8_t *secretKey) { crypto_x25519_public_key(publicKey, secretKey); }

void HashBytes(uint8_t *hash, int hashSize, const char *purpose, const void *data, int size)
{
	crypto_blake2b_keyed(hash, hashSize, (const uint8_t *)purpose, strlen(purpose), (const uint8_t *)data, size);
}

Cipher::~Cipher() { crypto_wipe(m_key, sizeof(m_key)); }

// RFC 8439, the nonce is 4 zeros and the counter
static void Start(crypto_aead_ctx &context, const uint8_t *key, uint64_t counter)
{
	uint8_t nonce[12] = {};
	for (int i = 0; i < 8; i++)
		nonce[4 + i] = (uint8_t)(counter >> 8 * i);
	crypto_aead_init_ietf(&context, key, nonce);
}

void Cipher::Seal(uint8_t *to, const void *content, int size, const void *open, int openSize, uint64_t counter) const
{
	crypto_aead_ctx context;
	Start(context, m_key, counter);
	crypto_aead_write(&context, to, to + size, (const uint8_t *)open, openSize, (const uint8_t *)content, size);
	crypto_wipe(&context, sizeof(context));
}

bool Cipher::Open(uint8_t *to, const uint8_t *sealed, int size, const void *open, int openSize, uint64_t counter) const
{
	if (size < TAG_SIZE)
		return false;
	crypto_aead_ctx context;
	Start(context, m_key, counter);
	const int result = crypto_aead_read(&context, to, sealed + size - TAG_SIZE, (const uint8_t *)open, openSize, sealed, size - TAG_SIZE);
	crypto_wipe(&context, sizeof(context));
	return result == 0;
}

// HMAC-BLAKE2b
static void KeyedHash(uint8_t *hash, const uint8_t *key, const void *first, int firstSize, const void *second = NULL, int secondSize = 0)
{
	uint8_t block[128], inner[64];
	crypto_blake2b_ctx context;
	for (int i = 0; i < 128; i++)
		block[i] = (i < 64 ? key[i] : 0) ^ 0x36;
	crypto_blake2b_init(&context, 64);
	crypto_blake2b_update(&context, block, 128);
	crypto_blake2b_update(&context, (const uint8_t *)first, firstSize);
	crypto_blake2b_update(&context, (const uint8_t *)second, secondSize);
	crypto_blake2b_final(&context, inner);
	for (uint8_t &byte : block)
		byte ^= 0x36 ^ 0x5C;
	crypto_blake2b_init(&context, 64);
	crypto_blake2b_update(&context, block, 128);
	crypto_blake2b_update(&context, inner, 64);
	crypto_blake2b_final(&context, hash);
	crypto_wipe(block, sizeof(block));
	crypto_wipe(inner, sizeof(inner));
}

// HKDF with two results of 64 bytes
static void DeriveKeys(uint8_t *first, uint8_t *second, const uint8_t *chain, const void *input, int size)
{
	const uint8_t one = 1, two = 2;
	uint8_t key[64];
	KeyedHash(key, chain, input, size);
	KeyedHash(first, key, &one, 1);
	KeyedHash(second, key, first, 64, &two, 1);
	crypto_wipe(key, sizeof(key));
}

Handshake::Handshake(bool isGuest, const void *prologue, int prologueSize, const uint8_t *hostKey, const uint8_t *newKey) : m_isGuest(isGuest)
{
	static const char NAME[] = "Noise_NK_25519_ChaChaPoly_BLAKE2b";
	uint8_t publicKey[KEY_SIZE];
	memcpy(m_hostKey, hostKey, KEY_SIZE);
	memcpy(m_newKey, newKey, KEY_SIZE);
	if (isGuest)
		memcpy(publicKey, hostKey, KEY_SIZE);
	else
		MakePublicKey(publicKey, hostKey);
	memcpy(m_hash, NAME, sizeof(NAME) - 1);
	memcpy(m_chain, m_hash, sizeof(m_chain));
	MixHash(prologue, prologueSize);
	MixHash(publicKey, KEY_SIZE);
}

Handshake::~Handshake()
{
	crypto_wipe(m_hostKey, sizeof(m_hostKey));
	crypto_wipe(m_newKey, sizeof(m_newKey));
	crypto_wipe(m_chain, sizeof(m_chain));
}

void Handshake::MixHash(const void *data, int size)
{
	crypto_blake2b_ctx context;
	crypto_blake2b_init(&context, 64);
	crypto_blake2b_update(&context, m_hash, 64);
	crypto_blake2b_update(&context, (const uint8_t *)data, size);
	crypto_blake2b_final(&context, m_hash);
}

bool Handshake::MixKey(const uint8_t *secretKey, const uint8_t *publicKey)
{
	const uint8_t nothing[KEY_SIZE] = {};
	uint8_t shared[KEY_SIZE], key[64];
	crypto_x25519(shared, secretKey, publicKey);
	const bool isGood = crypto_verify32(shared, nothing) != 0;		// some false public keys give 0 with every secret one
	DeriveKeys(m_chain, key, m_chain, shared, KEY_SIZE);
	memcpy(m_cipher.m_key, key, KEY_SIZE);
	crypto_wipe(shared, sizeof(shared));
	crypto_wipe(key, sizeof(key));
	return isGood;
}

bool Handshake::Write(uint8_t *to, const void *content, int size)
{
	if (m_step != (m_isGuest ? 0 : 1))
		return false;
	m_step = -1;
	MakePublicKey(to, m_newKey);		// e
	MixHash(to, KEY_SIZE);
	if (!MixKey(m_newKey, m_isGuest ? m_hostKey : m_otherKey))		// es, ee
		return false;
	m_cipher.Seal(to + KEY_SIZE, content, size, m_hash, 64, 0);
	MixHash(to + KEY_SIZE, size + TAG_SIZE);
	m_step = m_isGuest ? 1 : 2;
	return true;
}

bool Handshake::Read(uint8_t *to, const uint8_t *message, int size)
{
	if (m_step != (m_isGuest ? 1 : 0))
		return false;
	m_step = -1;
	if (size < HANDSHAKE_SIZE)
		return false;
	memcpy(m_otherKey, message, KEY_SIZE);		// e
	MixHash(message, KEY_SIZE);
	if (!MixKey(m_isGuest ? m_newKey : m_hostKey, m_otherKey) || !m_cipher.Open(to, message + KEY_SIZE, size - KEY_SIZE, m_hash, 64, 0))	// ee, es
		return false;
	MixHash(message + KEY_SIZE, size - KEY_SIZE);
	m_step = m_isGuest ? 2 : 1;
	return true;
}

bool Handshake::GetCiphers(Cipher &sending, Cipher &receiving) const
{
	if (m_step != 2)
		return false;
	uint8_t guest[64], host[64];
	DeriveKeys(guest, host, m_chain, NULL, 0);
	memcpy(sending.m_key, m_isGuest ? guest : host, KEY_SIZE);
	memcpy(receiving.m_key, m_isGuest ? host : guest, KEY_SIZE);
	crypto_wipe(guest, sizeof(guest));
	crypto_wipe(host, sizeof(host));
	return true;
}
