#ifdef SWITCHU_MENU
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#ifndef _BSD_SOURCE
#define _BSD_SOURCE 1
#endif
#include "NxtifyAuth.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <curl/curl.h>
#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <mbedtls/bignum.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/version.h>
#include <minizip/unzip.h>
#include <nlohmann/json.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switch.h>
#include <switchu/tls_roots.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <vector>

namespace cards {
namespace {

constexpr const char* kConfigDir = "sdmc:/config/NXtify";
constexpr const char* kCredentialsFile = "sdmc:/config/NXtify/credentials.json";
constexpr const char* kNoMigrationFile = "sdmc:/config/NXtify/do-not-import-poc-credentials";
constexpr const char* kTempZipFile = "sdmc:/config/NXtify/overlay-install.zip";
constexpr const char* kServiceDir = "sdmc:/atmosphere/contents/4200000000535754";
constexpr const char* kServiceExefs = "sdmc:/atmosphere/contents/4200000000535754/exefs.nsp";
constexpr const char* kServiceFlagsDir = "sdmc:/atmosphere/contents/4200000000535754/flags";
constexpr const char* kServiceBoot2Flag = "sdmc:/atmosphere/contents/4200000000535754/flags/boot2.flag";
constexpr const char* kLatestReleaseApi = "https://api.github.com/repos/noesio582-boop/NXtify/releases/latest";

constexpr const char* kDeviceName = "Nintendo Switch";
constexpr const char* kMdnsHost = "switify.local";
constexpr const char* kMdnsServiceType = "_spotify-connect._tcp.local";
constexpr const char* kMdnsMulticastIp = "224.0.0.251";
constexpr int kMdnsPort = 5353;
constexpr int kZeroconfPort = 7864;

std::uint32_t currentIpNetOrder() {
    u32 ip = 0;
    if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        if (R_FAILED(nifmGetCurrentIpAddress(&ip))) ip = 0;
        nifmExit();
    }
    return ip;
}

bool validLocalIp(std::uint32_t ip) {
    return ip != 0 && ip != 0xFFFFFFFFu && ip != htonl(0x7F000001u);
}

constexpr std::size_t kDhKeySize = 96;
constexpr unsigned char kDhGenerator[1] = {2};
// Well-known RFC 2409 Group 1 (768-bit) prime used by Spotify Connect / cspot.
constexpr unsigned char kDhPrime[kDhKeySize] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xc9, 0x0f, 0xda, 0xa2,
    0x21, 0x68, 0xc2, 0x34, 0xc4, 0xc6, 0x62, 0x8b, 0x80, 0xdc, 0x1c, 0xd1,
    0x29, 0x02, 0x4e, 0x08, 0x8a, 0x67, 0xcc, 0x74, 0x02, 0x0b, 0xbe, 0xa6,
    0x3b, 0x13, 0x9b, 0x22, 0x51, 0x4a, 0x08, 0x79, 0x8e, 0x34, 0x04, 0xdd,
    0xef, 0x95, 0x19, 0xb3, 0xcd, 0x3a, 0x43, 0x1b, 0x30, 0x2b, 0x0a, 0x6d,
    0xf2, 0x5f, 0x14, 0x37, 0x4f, 0xe1, 0x35, 0x6d, 0x6d, 0x51, 0xc2, 0x45,
    0xe4, 0x85, 0xb5, 0x76, 0x62, 0x5e, 0x7e, 0xc6, 0xf4, 0x4c, 0x42, 0xe9,
    0xa6, 0x3a, 0x36, 0x20, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

bool fileExists(const char* path) {
    struct stat st{};
    return ::stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

void ensureDirRecursive(const std::string& path) {
    std::string cur;
    for (std::size_t i = 0; i < path.size(); ++i) {
        const char ch = path[i];
        cur.push_back(ch);
        if (ch == '/' && i > 0 && path[i - 1] != ':') {
            ::mkdir(cur.c_str(), 0777);
        }
    }
    if (!cur.empty() && cur.back() != '/' && cur.back() != ':') {
        ::mkdir(cur.c_str(), 0777);
    }
}

std::string normalizeZipPath(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/') s.erase(0, 2);
    while (!s.empty() && s[0] == '/') s.erase(0, 1);
    return s;
}

std::string base64Encode(const std::vector<std::uint8_t>& data) {
    if (data.empty()) return {};
    std::size_t needed = 0;
    mbedtls_base64_encode(nullptr, 0, &needed, data.data(), data.size());
    std::vector<unsigned char> out(needed + 1);
    std::size_t outLen = 0;
    if (mbedtls_base64_encode(out.data(), out.size(), &outLen, data.data(), data.size()) != 0)
        return {};
    return std::string(reinterpret_cast<const char*>(out.data()), outLen);
}

bool base64Decode(const std::string& input, std::vector<std::uint8_t>& output) {
    output.clear();
    if (input.empty()) return true;
    std::size_t needed = 0;
    const int probe = mbedtls_base64_decode(
        nullptr, 0, &needed,
        reinterpret_cast<const unsigned char*>(input.data()), input.size());
    if (probe != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL && probe != 0)
        return false;
    output.resize(needed);
    std::size_t outLen = 0;
    if (mbedtls_base64_decode(
            output.data(), output.size(), &outLen,
            reinterpret_cast<const unsigned char*>(input.data()), input.size()) != 0) {
        output.clear();
        return false;
    }
    output.resize(outLen);
    return true;
}

std::vector<std::uint8_t> sha1(const std::uint8_t* data, std::size_t len) {
    std::vector<std::uint8_t> digest(20);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);
    mbedtls_md(info, data, len, digest.data());
    return digest;
}

std::vector<std::uint8_t> hmacSha1(const std::vector<std::uint8_t>& key,
                                   const std::uint8_t* data, std::size_t len) {
    std::vector<std::uint8_t> digest(20);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);
    mbedtls_md_hmac(info, key.data(), key.size(), data, len, digest.data());
    return digest;
}

bool pbkdf2Sha1(const std::vector<std::uint8_t>& password,
                const std::string& salt,
                unsigned int iterations,
                std::vector<std::uint8_t>& out) {
    out.assign(20, 0);
#if MBEDTLS_VERSION_NUMBER >= 0x03030000
    return mbedtls_pkcs5_pbkdf2_hmac_ext(
               MBEDTLS_MD_SHA1,
               password.data(), password.size(),
               reinterpret_cast<const unsigned char*>(salt.data()), salt.size(),
               iterations, static_cast<std::uint32_t>(out.size()), out.data()) == 0;
#else
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);
    int rc = mbedtls_md_setup(&ctx, info, 1);
    if (rc == 0) {
        rc = mbedtls_pkcs5_pbkdf2_hmac(
            &ctx,
            password.data(), password.size(),
            reinterpret_cast<const unsigned char*>(salt.data()), salt.size(),
            iterations, static_cast<std::uint32_t>(out.size()), out.data());
    }
    mbedtls_md_free(&ctx);
    return rc == 0;
#endif
}

std::string makeDeviceId() {
    char hash[32];
    std::snprintf(hash, sizeof(hash), "%016zu", std::hash<std::string>{}(kDeviceName));
    return std::string("142137fd329622137a149016") + hash;
}

bool generateDhKeyPair(std::vector<std::uint8_t>& privKey, std::vector<std::uint8_t>& pubKey) {
    privKey.assign(kDhKeySize, 0);
    randomGet(privKey.data(), privKey.size());

    mbedtls_mpi p, g, x, y;
    mbedtls_mpi_init(&p);
    mbedtls_mpi_init(&g);
    mbedtls_mpi_init(&x);
    mbedtls_mpi_init(&y);

    int rc = mbedtls_mpi_read_binary(&p, kDhPrime, sizeof(kDhPrime));
    if (rc == 0) rc = mbedtls_mpi_read_binary(&g, kDhGenerator, sizeof(kDhGenerator));
    if (rc == 0) rc = mbedtls_mpi_read_binary(&x, privKey.data(), privKey.size());
    if (rc == 0) rc = mbedtls_mpi_exp_mod(&y, &g, &x, &p, nullptr);
    if (rc == 0) {
        pubKey.assign(kDhKeySize, 0);
        rc = mbedtls_mpi_write_binary(&y, pubKey.data(), pubKey.size());
    }

    mbedtls_mpi_free(&p);
    mbedtls_mpi_free(&g);
    mbedtls_mpi_free(&x);
    mbedtls_mpi_free(&y);
    return rc == 0;
}

bool computeDhShared(const std::vector<std::uint8_t>& privKey,
                     const std::vector<std::uint8_t>& remoteKey,
                     std::vector<std::uint8_t>& sharedKey) {
    if (privKey.empty() || remoteKey.empty()) return false;

    mbedtls_mpi p, r, x, s;
    mbedtls_mpi_init(&p);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&x);
    mbedtls_mpi_init(&s);

    int rc = mbedtls_mpi_read_binary(&p, kDhPrime, sizeof(kDhPrime));
    if (rc == 0) rc = mbedtls_mpi_read_binary(&r, remoteKey.data(), remoteKey.size());
    if (rc == 0) rc = mbedtls_mpi_read_binary(&x, privKey.data(), privKey.size());
    if (rc == 0) rc = mbedtls_mpi_exp_mod(&s, &r, &x, &p, nullptr);
    if (rc == 0) {
        sharedKey.assign(kDhKeySize, 0);
        rc = mbedtls_mpi_write_binary(&s, sharedKey.data(), sharedKey.size());
    }

    mbedtls_mpi_free(&p);
    mbedtls_mpi_free(&r);
    mbedtls_mpi_free(&x);
    mbedtls_mpi_free(&s);
    return rc == 0;
}

bool readBlobInt(const std::vector<std::uint8_t>& data, std::size_t& pos, std::uint32_t& out) {
    if (pos >= data.size()) return false;
    const std::uint8_t lo = data[pos];
    if ((lo & 0x80) == 0) {
        pos += 1;
        out = lo;
        return true;
    }
    if (pos + 1 >= data.size()) return false;
    const std::uint8_t hi = data[pos + 1];
    pos += 2;
    out = static_cast<std::uint32_t>((lo & 0x7f) | (hi << 7));
    return true;
}

// Matches cspot::LoginBlob::loadZeroconf byte-for-byte.
bool decodeZeroconfCredentials(const std::vector<std::uint8_t>& blob,
                               const std::vector<std::uint8_t>& sharedKey,
                               const std::string& deviceId,
                               const std::string& username,
                               std::uint32_t& authTypeOut,
                               std::vector<std::uint8_t>& authDataOut,
                               std::string& errOut) {
    if (blob.size() <= 36) {
        errOut = "Pairing payload is too short.";
        return false;
    }

    // Primary decrypt: IV (16) | ciphertext | HMAC-SHA1 checksum (20)
    std::vector<std::uint8_t> iv(blob.begin(), blob.begin() + 16);
    std::vector<std::uint8_t> encrypted(blob.begin() + 16, blob.end() - 20);
    std::vector<std::uint8_t> checksum(blob.end() - 20, blob.end());

    std::vector<std::uint8_t> baseKey = sha1(sharedKey.data(), sharedKey.size());
    baseKey.resize(16);

    const char* kChecksumMsg = "checksum";
    const char* kEncryptMsg = "encryption";
    auto checksumKey = hmacSha1(baseKey, reinterpret_cast<const std::uint8_t*>(kChecksumMsg), 8);
    auto encKey = hmacSha1(baseKey, reinterpret_cast<const std::uint8_t*>(kEncryptMsg), 10);
    encKey.resize(16);

    auto mac = hmacSha1(checksumKey, encrypted.data(), encrypted.size());
    if (mac != checksum) {
        errOut = "Pairing checksum mismatch.";
        return false;
    }

    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    std::size_t ncOff = 0;
    unsigned char streamBlock[16] = {};
    int rc = mbedtls_aes_setkey_enc(&aes, encKey.data(), 128);
    if (rc == 0) {
        rc = mbedtls_aes_crypt_ctr(&aes, encrypted.size(), &ncOff, iv.data(), streamBlock,
                                   encrypted.data(), encrypted.data());
    }
    mbedtls_aes_free(&aes);
    if (rc != 0) {
        errOut = "Failed to decrypt pairing blob.";
        return false;
    }

    // Secondary decrypt: base64 -> AES-192-ECB -> XOR unchain
    std::string innerB64(encrypted.begin(), encrypted.end());
    std::vector<std::uint8_t> blobData;
    if (!base64Decode(innerB64, blobData) || blobData.size() < 16 || (blobData.size() % 16) != 0) {
        errOut = "Invalid inner pairing data.";
        return false;
    }

    auto secret = sha1(reinterpret_cast<const std::uint8_t*>(deviceId.data()), deviceId.size());
    std::vector<std::uint8_t> pkBaseKey;
    if (!pbkdf2Sha1(secret, username, 256, pkBaseKey)) {
        errOut = "Key derivation failed.";
        return false;
    }

    std::vector<std::uint8_t> key24 = sha1(pkBaseKey.data(), pkBaseKey.size());
    key24.push_back(0x00);
    key24.push_back(0x00);
    key24.push_back(0x00);
    key24.push_back(0x14);

    mbedtls_aes_init(&aes);
    rc = mbedtls_aes_setkey_dec(&aes, key24.data(), 192);
    if (rc == 0) {
        for (std::size_t off = 0; off + 16 <= blobData.size(); off += 16) {
            unsigned char blockOut[16];
            rc = mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_DECRYPT, blobData.data() + off, blockOut);
            if (rc != 0) break;
            std::memcpy(blobData.data() + off, blockOut, 16);
        }
    }
    mbedtls_aes_free(&aes);
    if (rc != 0) {
        errOut = "Failed to decrypt login credentials.";
        return false;
    }

    const std::size_t l = blobData.size();
    for (std::size_t i = 0; i + 16 < l; ++i) {
        blobData[l - i - 1] ^= blobData[l - i - 17];
    }

    // Parse varint-framed credentials
    std::size_t pos = 1;
    std::uint32_t skipLen = 0, authType = 0, authSize = 0;
    if (!readBlobInt(blobData, pos, skipLen)) {
        errOut = "Malformed credential header.";
        return false;
    }
    pos += skipLen + 1;
    if (!readBlobInt(blobData, pos, authType)) {
        errOut = "Malformed credential type.";
        return false;
    }
    pos += 1;
    if (!readBlobInt(blobData, pos, authSize) || pos + authSize > blobData.size() || authSize == 0) {
        errOut = "Malformed credential payload.";
        return false;
    }

    authTypeOut = authType;
    authDataOut.assign(blobData.begin() + static_cast<std::ptrdiff_t>(pos),
                       blobData.begin() + static_cast<std::ptrdiff_t>(pos + authSize));
    return true;
}

std::string urlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            char hex[3] = {s[i + 1], s[i + 2], '\0'};
            char* end = nullptr;
            const long v = std::strtol(hex, &end, 16);
            if (end == hex + 2) {
                out.push_back(static_cast<char>(v));
                i += 2;
                continue;
            }
        }
        out.push_back(s[i] == '+' ? ' ' : s[i]);
    }
    return out;
}

std::map<std::string, std::string> parseUrlEncoded(const std::string& body) {
    std::map<std::string, std::string> out;
    std::size_t at = 0;
    while (at < body.size()) {
        const std::size_t amp = body.find('&', at);
        const std::string pair = body.substr(at, amp == std::string::npos ? std::string::npos : amp - at);
        const std::size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            out[urlDecode(pair.substr(0, eq))] = urlDecode(pair.substr(eq + 1));
        }
        if (amp == std::string::npos) break;
        at = amp + 1;
    }
    return out;
}

void sendAll(int fd, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
        if (n <= 0) break;
        sent += static_cast<std::size_t>(n);
    }
}

void sendHttpJson(int fd, const std::string& json) {
    char hdr[256];
    std::snprintf(hdr, sizeof(hdr),
                  "HTTP/1.1 200 OK\r\n"
                  "Content-Type: application/json\r\n"
                  "Content-Length: %zu\r\n"
                  "Connection: close\r\n\r\n",
                  json.size());
    sendAll(fd, hdr);
    sendAll(fd, json);
}

// ---- Minimal mDNS DNS packet builder (uncompressed labels) ----
void appendU16(std::vector<std::uint8_t>& p, std::uint16_t v) {
    p.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    p.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

void appendU32(std::vector<std::uint8_t>& p, std::uint32_t v) {
    p.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
    p.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    p.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    p.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

void appendDnsName(std::vector<std::uint8_t>& p, const std::string& name) {
    std::size_t at = 0;
    while (at < name.size()) {
        const std::size_t dot = name.find('.', at);
        const std::size_t end = dot == std::string::npos ? name.size() : dot;
        const std::size_t len = std::min<std::size_t>(63, end - at);
        if (len > 0) {
            p.push_back(static_cast<std::uint8_t>(len));
            p.insert(p.end(), name.begin() + static_cast<std::ptrdiff_t>(at),
                     name.begin() + static_cast<std::ptrdiff_t>(at + len));
        }
        if (dot == std::string::npos) break;
        at = dot + 1;
    }
    p.push_back(0);
}

std::vector<std::uint8_t> buildMdnsResponse(std::uint32_t ipNetOrder, std::uint32_t ttl) {
    const std::string instance = std::string(kDeviceName) + "." + kMdnsServiceType;
    std::vector<std::uint8_t> pkt;
    pkt.reserve(256);

    // DNS header: ID=0, Flags=0x8400 (response, authoritative), QD=0, AN=4, NS=0, AR=0
    appendU16(pkt, 0x0000);
    appendU16(pkt, 0x8400);
    appendU16(pkt, 0);
    appendU16(pkt, 4);
    appendU16(pkt, 0);
    appendU16(pkt, 0);

    // 1. PTR: _spotify-connect._tcp.local -> Nintendo Switch._spotify-connect._tcp.local
    {
        std::vector<std::uint8_t> rdata;
        appendDnsName(rdata, instance);
        appendDnsName(pkt, kMdnsServiceType);
        appendU16(pkt, 12);     // PTR
        appendU16(pkt, 0x0001); // IN (shared)
        appendU32(pkt, ttl);
        appendU16(pkt, static_cast<std::uint16_t>(rdata.size()));
        pkt.insert(pkt.end(), rdata.begin(), rdata.end());
    }

    // 2. SRV: instance -> switify.local:7864
    {
        std::vector<std::uint8_t> rdata;
        appendU16(rdata, 0); // priority
        appendU16(rdata, 0); // weight
        appendU16(rdata, static_cast<std::uint16_t>(kZeroconfPort));
        appendDnsName(rdata, kMdnsHost);
        appendDnsName(pkt, instance);
        appendU16(pkt, 33);     // SRV
        appendU16(pkt, 0x8001); // IN + cache-flush
        appendU32(pkt, ttl);
        appendU16(pkt, static_cast<std::uint16_t>(rdata.size()));
        pkt.insert(pkt.end(), rdata.begin(), rdata.end());
    }

    // 3. TXT: instance -> VERSION=1.0, CPath=/spotify_info, Stack=SP
    {
        const char* txtItems[] = {"VERSION=1.0", "CPath=/spotify_info", "Stack=SP"};
        std::vector<std::uint8_t> rdata;
        for (const char* item : txtItems) {
            const std::size_t n = std::strlen(item);
            rdata.push_back(static_cast<std::uint8_t>(n));
            rdata.insert(rdata.end(), item, item + n);
        }
        appendDnsName(pkt, instance);
        appendU16(pkt, 16);     // TXT
        appendU16(pkt, 0x8001); // IN + cache-flush
        appendU32(pkt, ttl);
        appendU16(pkt, static_cast<std::uint16_t>(rdata.size()));
        pkt.insert(pkt.end(), rdata.begin(), rdata.end());
    }

    // 4. A: switify.local -> console IPv4
    {
        appendDnsName(pkt, kMdnsHost);
        appendU16(pkt, 1);      // A
        appendU16(pkt, 0x8001); // IN + cache-flush
        appendU32(pkt, ttl);
        appendU16(pkt, 4);
        const auto* ipBytes = reinterpret_cast<const std::uint8_t*>(&ipNetOrder);
        pkt.insert(pkt.end(), ipBytes, ipBytes + 4);
    }

    return pkt;
}

bool dnsPacketMentions(const std::uint8_t* data, std::size_t len, const char* needle) {
    const std::size_t nlen = std::strlen(needle);
    if (len < 12 || nlen == 0) return false;
    for (std::size_t i = 12; i + nlen <= len; ++i) {
        bool match = true;
        for (std::size_t j = 0; j < nlen; ++j) {
            if (std::tolower(data[i + j]) != std::tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

size_t writeToString(char* p, size_t size, size_t n, void* out) {
    static_cast<std::string*>(out)->append(p, size * n);
    return size * n;
}

size_t writeToFile(char* p, size_t size, size_t n, void* out) {
    return std::fwrite(p, size, n, static_cast<std::FILE*>(out));
}

long httpGetString(const std::string& url, std::string& out) {
    out.clear();
    CURL* c = curl_easy_init();
    if (!c) return 0;
    curl_slist* hdrs = curl_slist_append(nullptr, "Accept: application/vnd.github+json");
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "CardsNX");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, writeToString);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
    const CURLcode rc = switchu::tls::perform(c, url, switchu::tls::kHomeCerts, [&out]() { out.clear(); });
    long status = 0;
    if (rc == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(c);
    return status;
}

long httpDownloadFile(const std::string& url, const char* path, std::atomic<bool>& stop) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return 0;
    CURL* c = curl_easy_init();
    if (!c) {
        std::fclose(f);
        return 0;
    }
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "CardsNX");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, writeToFile);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    auto xfer = [](void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
        return static_cast<std::atomic<bool>*>(clientp)->load() ? 1 : 0;
    };
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, +xfer);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &stop);

    const CURLcode rc = switchu::tls::perform(c, url, switchu::tls::kHomeCerts, [&f, path]() {
        std::fclose(f);
        f = std::fopen(path, "wb");
    });
    long status = 0;
    if (rc == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);
    if (f) std::fclose(f);
    if (rc != CURLE_OK || status < 200 || status >= 300) {
        std::remove(path);
    }
    return status;
}

bool extractServiceFromZip(const char* zipPath, std::string& errOut) {
    unzFile z = unzOpen(zipPath);
    if (!z) {
        errOut = "Could not open downloaded Spotify package.";
        return false;
    }

    const std::string prefix = "atmosphere/contents/4200000000535754/";
    bool extractedExefs = false;
    bool ok = true;

    int rc = unzGoToFirstFile(z);
    while (rc == UNZ_OK) {
        unz_file_info info{};
        char rawName[512] = {};
        if (unzGetCurrentFileInfo(z, &info, rawName, sizeof(rawName) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
            ok = false;
            errOut = "Failed to read package entry.";
            break;
        }
        const std::string name = normalizeZipPath(rawName);
        if (name.rfind(prefix, 0) == 0 && !name.empty() && name.back() != '/') {
            const std::string rel = name.substr(prefix.size());
            if (!rel.empty() && rel.find("..") == std::string::npos) {
                const std::string dest = std::string(kServiceDir) + "/" + rel;
                const std::size_t slash = dest.find_last_of('/');
                if (slash != std::string::npos) {
                    ensureDirRecursive(dest.substr(0, slash));
                }
                if (unzOpenCurrentFile(z) == UNZ_OK) {
                    std::FILE* out = std::fopen(dest.c_str(), "wb");
                    if (!out) {
                        unzCloseCurrentFile(z);
                        ok = false;
                        errOut = "Failed to write Spotify service file.";
                        break;
                    }
                    std::vector<char> buf(32768);
                    int n = 0;
                    while ((n = unzReadCurrentFile(z, buf.data(), static_cast<unsigned int>(buf.size()))) > 0) {
                        if (std::fwrite(buf.data(), 1, static_cast<std::size_t>(n), out) != static_cast<std::size_t>(n)) {
                            ok = false;
                            errOut = "Write error while installing Spotify service.";
                            break;
                        }
                    }
                    std::fclose(out);
                    unzCloseCurrentFile(z);
                    if (n < 0 || !ok) {
                        ok = false;
                        if (errOut.empty()) errOut = "Corrupt Spotify service archive.";
                        break;
                    }
                    if (rel == "exefs.nsp") extractedExefs = true;
                } else {
                    ok = false;
                    errOut = "Failed to extract Spotify service entry.";
                    break;
                }
            }
        }
        rc = unzGoToNextFile(z);
    }

    unzClose(z);
    if (!ok) return false;
    if (!extractedExefs) {
        errOut = "Package did not contain the Spotify background service.";
        return false;
    }

    ensureDirRecursive(kServiceFlagsDir);
    if (std::FILE* flag = std::fopen(kServiceBoot2Flag, "wb")) {
        std::fclose(flag);
    }
    return true;
}

} // namespace

bool NxtifyAuth::serviceInstalled() const {
    return fileExists(kServiceExefs);
}

bool NxtifyAuth::signedIn() const {
    std::lock_guard<std::mutex> lock(m_mu);
    if (!m_metaLoaded) {
        m_metaLoaded = true;
        m_signedIn = false;
        m_username.clear();
        std::ifstream f(kCredentialsFile);
        if (f.is_open()) {
            try {
                const nlohmann::json j = nlohmann::json::parse(f);
                const std::string user = j.value("username", "");
                const std::string data = j.value("authData", "");
                if (!user.empty() && !data.empty()) {
                    m_signedIn = true;
                    m_username = user;
                }
            } catch (...) {}
        }
    }
    return m_signedIn;
}

std::string NxtifyAuth::username() const {
    (void)signedIn();
    std::lock_guard<std::mutex> lock(m_mu);
    return m_username;
}

void NxtifyAuth::refreshStatus() {
    std::lock_guard<std::mutex> lock(m_mu);
    m_metaLoaded = false;
}

void NxtifyAuth::signOut() {
    ensureDirRecursive(kConfigDir);
    std::remove(kCredentialsFile);
    if (std::FILE* f = std::fopen(kNoMigrationFile, "wb")) {
        std::fclose(f);
    }
    std::lock_guard<std::mutex> lock(m_mu);
    m_metaLoaded = true;
    m_signedIn = false;
    m_username.clear();
    m_state = State::Idle;
    m_statusText.clear();
    m_error.clear();
}

NxtifyAuth::State NxtifyAuth::state() const {
    std::lock_guard<std::mutex> lock(m_mu);
    return m_state;
}

std::string NxtifyAuth::statusText() const {
    std::lock_guard<std::mutex> lock(m_mu);
    return m_statusText;
}

std::string NxtifyAuth::error() const {
    std::lock_guard<std::mutex> lock(m_mu);
    return m_error;
}

void NxtifyAuth::setStatus(State s, std::string text, std::string err) {
    std::lock_guard<std::mutex> lock(m_mu);
    m_state = s;
    m_statusText = std::move(text);
    m_error = std::move(err);
}

void NxtifyAuth::closeSockets() {
    const int h = m_httpFd.exchange(-1);
    if (h >= 0) {
        ::shutdown(h, SHUT_RDWR);
        ::close(h);
    }
    const int m = m_mdnsFd.exchange(-1);
    if (m >= 0) {
        ::close(m);
    }
}

void NxtifyAuth::cancel() {
    m_stop = true;
    closeSockets();
    if (m_thread.joinable()) m_thread.join();
    m_stop = false;
    std::lock_guard<std::mutex> lock(m_mu);
    if (m_state == State::Pairing || m_state == State::Saving || m_state == State::Installing) {
        m_state = State::Idle;
        m_statusText.clear();
        m_error.clear();
    }
}

bool NxtifyAuth::beginPairing(std::string& error) {
    cancel();
    if (!validLocalIp(currentIpNetOrder())) {
        error = "Connect to Wi-Fi first.";
        return false;
    }
    m_stop = false;
    setStatus(State::Pairing, "Waiting for Spotify on this Wi-Fi...");
    m_thread = std::thread([this]() { runPairing(); });
    return true;
}

bool NxtifyAuth::beginInstallService(std::string& error) {
    cancel();
    if (!validLocalIp(currentIpNetOrder())) {
        error = "Connect to Wi-Fi first.";
        return false;
    }
    m_stop = false;
    setStatus(State::Installing, "Checking latest Spotify release...");
    m_thread = std::thread([this]() { runInstallService(); });
    return true;
}

void NxtifyAuth::runPairing() {
    const std::uint32_t ip = currentIpNetOrder();
    if (!validLocalIp(ip)) {
        setStatus(State::Failed, {}, "Connect to Wi-Fi first.");
        return;
    }

    std::vector<std::uint8_t> privKey, pubKey;
    if (!generateDhKeyPair(privKey, pubKey)) {
        setStatus(State::Failed, {}, "Failed to initialize pairing keys.");
        return;
    }
    const std::string deviceId = makeDeviceId();
    const std::string pubKeyB64 = base64Encode(pubKey);

    // TCP Zeroconf HTTP listener on port 7864.
    int httpFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (httpFd < 0) {
        setStatus(State::Failed, {}, "Could not open pairing socket.");
        return;
    }
    int one = 1;
    ::setsockopt(httpFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in httpAddr{};
    httpAddr.sin_family = AF_INET;
    httpAddr.sin_addr.s_addr = INADDR_ANY;
    httpAddr.sin_port = htons(kZeroconfPort);
    if (::bind(httpFd, reinterpret_cast<sockaddr*>(&httpAddr), sizeof(httpAddr)) < 0 ||
        ::listen(httpFd, 4) < 0) {
        ::close(httpFd);
        setStatus(State::Failed, {}, "Pairing port 7864 is busy.");
        return;
    }
    m_httpFd = httpFd;

    // UDP mDNS socket on 224.0.0.251:5353 (best effort; continues if multicast fails).
    sockaddr_in mcastDest{};
    mcastDest.sin_family = AF_INET;
    mcastDest.sin_port = htons(kMdnsPort);
    ::inet_pton(AF_INET, kMdnsMulticastIp, &mcastDest.sin_addr);

    int mdnsFd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (mdnsFd >= 0) {
        ::setsockopt(mdnsFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#ifdef SO_REUSEPORT
        ::setsockopt(mdnsFd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
#endif
        sockaddr_in mdnsBind{};
        mdnsBind.sin_family = AF_INET;
        mdnsBind.sin_addr.s_addr = INADDR_ANY;
        mdnsBind.sin_port = htons(kMdnsPort);
        if (::bind(mdnsFd, reinterpret_cast<sockaddr*>(&mdnsBind), sizeof(mdnsBind)) == 0) {
            ip_mreq mreq{};
            mreq.imr_multiaddr = mcastDest.sin_addr;
            mreq.imr_interface.s_addr = ip;
            ::setsockopt(mdnsFd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));
            unsigned char ttl = 255;
            ::setsockopt(mdnsFd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
            in_addr iface{};
            iface.s_addr = ip;
            ::setsockopt(mdnsFd, IPPROTO_IP, IP_MULTICAST_IF, &iface, sizeof(iface));
            m_mdnsFd = mdnsFd;
        } else {
            ::close(mdnsFd);
            mdnsFd = -1;
        }
    }

    const std::vector<std::uint8_t> announcePkt = buildMdnsResponse(ip, 120);
    auto sendAnnounce = [&]() {
        if (m_mdnsFd.load() >= 0) {
            ::sendto(m_mdnsFd.load(), announcePkt.data(), announcePkt.size(), 0,
                     reinterpret_cast<const sockaddr*>(&mcastDest), sizeof(mcastDest));
        }
    };
    sendAnnounce();
    auto nextAnnounce = std::chrono::steady_clock::now() + std::chrono::seconds(2);

    bool paired = false;
    std::string pairErr;

    while (!m_stop.load() && !paired) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextAnnounce) {
            sendAnnounce();
            nextAnnounce = now + std::chrono::seconds(2);
        }

        pollfd pfds[2]{};
        nfds_t count = 0;
        const int curHttp = m_httpFd.load();
        const int curMdns = m_mdnsFd.load();
        if (curHttp < 0) break;
        pfds[count].fd = curHttp;
        pfds[count].events = POLLIN;
        ++count;
        int mdnsIdx = -1;
        if (curMdns >= 0) {
            mdnsIdx = static_cast<int>(count);
            pfds[count].fd = curMdns;
            pfds[count].events = POLLIN;
            ++count;
        }

        const int ready = ::poll(pfds, count, 200);
        if (ready <= 0 || m_stop.load()) continue;

        if (mdnsIdx >= 0 && (pfds[mdnsIdx].revents & POLLIN)) {
            std::uint8_t qbuf[1500];
            sockaddr_in from{};
            socklen_t fromLen = sizeof(from);
            const ssize_t qn = ::recvfrom(curMdns, qbuf, sizeof(qbuf), 0,
                                          reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (qn > 12 &&
                (dnsPacketMentions(qbuf, static_cast<std::size_t>(qn), "_spotify-connect") ||
                 dnsPacketMentions(qbuf, static_cast<std::size_t>(qn), "switify"))) {
                sendAnnounce();
            }
        }

        if (pfds[0].revents & POLLIN) {
            sockaddr_in client{};
            socklen_t clientLen = sizeof(client);
            const int fd = ::accept(curHttp, reinterpret_cast<sockaddr*>(&client), &clientLen);
            if (fd < 0) continue;

            std::string req;
            char buf[2048];
            std::size_t headerEnd = std::string::npos;
            while (headerEnd == std::string::npos && req.size() < 32768) {
                const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
                if (n <= 0) break;
                req.append(buf, static_cast<std::size_t>(n));
                headerEnd = req.find("\r\n\r\n");
            }

            if (headerEnd != std::string::npos) {
                const std::size_t lineEnd = req.find("\r\n");
                const std::string line = req.substr(0, lineEnd);
                const std::size_t sp1 = line.find(' ');
                const std::size_t sp2 = sp1 == std::string::npos ? std::string::npos : line.find(' ', sp1 + 1);
                if (sp1 != std::string::npos && sp2 != std::string::npos) {
                    const std::string method = line.substr(0, sp1);
                    std::string path = line.substr(sp1 + 1, sp2 - sp1 - 1);
                    const std::size_t q = path.find('?');
                    if (q != std::string::npos) path.resize(q);

                    std::size_t contentLength = 0;
                    std::string lowerHdrs = req.substr(0, headerEnd);
                    for (char& ch : lowerHdrs) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    const std::size_t clPos = lowerHdrs.find("content-length:");
                    if (clPos != std::string::npos) {
                        contentLength = std::strtoul(lowerHdrs.c_str() + clPos + 15, nullptr, 10);
                    }
                    contentLength = std::min<std::size_t>(contentLength, 65536);

                    std::string body = req.substr(headerEnd + 4);
                    while (body.size() < contentLength) {
                        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
                        if (n <= 0) break;
                        body.append(buf, static_cast<std::size_t>(n));
                    }

                    if (path == "/spotify_info" && method == "GET") {
                        nlohmann::json info = {
                            {"status", 101},
                            {"statusString", "OK"},
                            {"spotifyError", 0},
                            {"version", "2.7.1"},
                            {"libraryVersion", "1.0.0"},
                            {"accountReq", "PREMIUM"},
                            {"brandDisplayName", "Nintendo"},
                            {"modelDisplayName", kDeviceName},
                            {"voiceSupport", "NO"},
                            {"availability", ""},
                            {"productID", 0},
                            {"tokenType", "default"},
                            {"groupStatus", "NONE"},
                            {"resolverVersion", "0"},
                            {"scope", "streaming,client-authorization-universal"},
                            {"activeUser", ""},
                            {"deviceID", deviceId},
                            {"remoteName", kDeviceName},
                            {"publicKey", pubKeyB64},
                            {"deviceType", "SPEAKER"},
                        };
                        sendHttpJson(fd, info.dump());
                    } else if (path == "/spotify_info" && method == "POST") {
                        setStatus(State::Saving, "Saving Spotify credentials...");
                        auto params = parseUrlEncoded(body);
                        const std::string user = params["userName"];
                        const std::string blobB64 = params["blob"];
                        const std::string clientKeyB64 = params["clientKey"];

                        std::vector<std::uint8_t> clientKeyBytes, blobBytes, sharedKey, authData;
                        std::uint32_t authType = 0;

                        if (user.empty() || blobB64.empty() || clientKeyB64.empty()) {
                            pairErr = "Incomplete pairing data from Spotify.";
                        } else if (!base64Decode(clientKeyB64, clientKeyBytes) ||
                                   !base64Decode(blobB64, blobBytes)) {
                            pairErr = "Failed to decode Spotify pairing data.";
                        } else if (!computeDhShared(privKey, clientKeyBytes, sharedKey)) {
                            pairErr = "Failed to compute pairing key.";
                        } else if (decodeZeroconfCredentials(blobBytes, sharedKey, deviceId, user,
                                                             authType, authData, pairErr)) {
                            ensureDirRecursive(kConfigDir);
                            nlohmann::json creds = {
                                {"authData", base64Encode(authData)},
                                {"authType", authType},
                                {"username", user},
                            };
                            std::ofstream out(kCredentialsFile, std::ios::binary | std::ios::trunc);
                            if (out.is_open()) {
                                out << creds.dump();
                                out.close();
                                std::remove(kNoMigrationFile);
                                {
                                    std::lock_guard<std::mutex> lock(m_mu);
                                    m_metaLoaded = true;
                                    m_signedIn = true;
                                    m_username = user;
                                }
                                paired = true;
                                sendHttpJson(fd, "{\"status\":101,\"spotifyError\":0,\"statusString\":\"ERROR-OK\"}");
                            } else {
                                pairErr = "Could not write credentials.json.";
                            }
                        }
                        if (!paired) {
                            sendHttpJson(fd, "{\"status\":101,\"spotifyError\":1,\"statusString\":\"ERROR-GENERIC\"}");
                            ::close(fd);
                            break;
                        }
                    } else {
                        sendHttpJson(fd, "{}");
                    }
                }
            }
            ::close(fd);
        }
    }

    // Send mDNS goodbye packet (TTL=0) before closing sockets.
    if (m_mdnsFd.load() >= 0) {
        const std::vector<std::uint8_t> goodbye = buildMdnsResponse(ip, 0);
        ::sendto(m_mdnsFd.load(), goodbye.data(), goodbye.size(), 0,
                 reinterpret_cast<const sockaddr*>(&mcastDest), sizeof(mcastDest));
    }
    closeSockets();

    if (m_stop.load()) return;
    if (paired) {
        setStatus(State::Done, "Paired with Spotify!");
    } else if (!pairErr.empty()) {
        setStatus(State::Failed, {}, pairErr);
    }
}

void NxtifyAuth::runInstallService() {
    std::string body;
    const long status = httpGetString(kLatestReleaseApi, body);
    if (m_stop.load()) return;
    if (status != 200 || body.empty()) {
        setStatus(State::Failed, {}, "Could not reach GitHub for Spotify release.");
        return;
    }

    std::string downloadUrl;
    try {
        const nlohmann::json rel = nlohmann::json::parse(body);
        if (rel.contains("assets") && rel["assets"].is_array()) {
            for (const auto& asset : rel["assets"]) {
                const std::string name = asset.value("name", "");
                if (name.rfind("NXtify-Overlay-", 0) == 0 &&
                    name.size() > 4 && name.substr(name.size() - 4) == ".zip") {
                    downloadUrl = asset.value("browser_download_url", "");
                    break;
                }
            }
        }
    } catch (...) {
        setStatus(State::Failed, {}, "Invalid release metadata from GitHub.");
        return;
    }

    if (downloadUrl.empty()) {
        setStatus(State::Failed, {}, "No Spotify service package found in latest release.");
        return;
    }

    setStatus(State::Installing, "Downloading Spotify background service...");
    ensureDirRecursive(kConfigDir);
    const long dlStatus = httpDownloadFile(downloadUrl, kTempZipFile, m_stop);
    if (m_stop.load()) {
        std::remove(kTempZipFile);
        return;
    }
    if (dlStatus < 200 || dlStatus >= 300 || !fileExists(kTempZipFile)) {
        setStatus(State::Failed, {}, "Failed to download Spotify service package.");
        return;
    }

    setStatus(State::Installing, "Installing Spotify background service...");
    std::string extractErr;
    const bool ok = extractServiceFromZip(kTempZipFile, extractErr);
    std::remove(kTempZipFile);
    if (!ok) {
        setStatus(State::Failed, {}, extractErr);
        return;
    }

    setStatus(State::Installed, "Spotify service installed!");
}

} // namespace cards
#endif
