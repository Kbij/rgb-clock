/*
 * Sha256.h
 *
 * SHA-256 (FIPS 180-4) and HMAC-SHA256 (RFC 2104), for the remote control
 */

#ifndef SHA256_H_
#define SHA256_H_
#include <string>

namespace Hardware
{
// Both return the 32 binary bytes
std::string sha256(const std::string& data);
std::string hmacSha256(const std::string& key, const std::string& data);

std::string toHex(const std::string& data);

// Takes the same time for each wrong value, so the time does not tell how much was right
bool equalConstantTime(const std::string& a, const std::string& b);
}

#endif /* SHA256_H_ */
