#include "winstaller/guid.h"

#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace winstaller {

namespace {

// Made for this tool. FROZEN, see guid.h.
constexpr Guid kNamespace{{0x4e, 0x0b, 0x6d, 0x1f, 0x93, 0x52, 0x4c, 0x7a,
                           0xa8, 0x3d, 0x5b, 0x61, 0xf2, 0x0c, 0x97, 0xe4}};

std::uint32_t rotateLeft(std::uint32_t value, unsigned bits) {
    return (value << bits) | (value >> (32 - bits));
}

// SHA-1 is here for identity (RFC 4122 requires it), not for security.
std::array<std::uint8_t, 20> sha1(std::vector<std::uint8_t> data) {
    const std::uint64_t bitLength = static_cast<std::uint64_t>(data.size()) * 8;
    data.push_back(0x80);
    while (data.size() % 64 != 56) {
        data.push_back(0);
    }
    for (std::size_t i = 0; i < 8; ++i) {
        data.push_back(static_cast<std::uint8_t>(bitLength >> (56 - 8 * i)));
    }

    std::array<std::uint32_t, 5> state{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    for (std::size_t block = 0; block < data.size(); block += 64) {
        std::array<std::uint32_t, 80> words{};
        for (std::size_t i = 0; i < 16; ++i) {
            const std::size_t at = block + i * 4;
            words[i] = (static_cast<std::uint32_t>(data[at]) << 24) |
                       (static_cast<std::uint32_t>(data[at + 1]) << 16) |
                       (static_cast<std::uint32_t>(data[at + 2]) << 8) |
                       static_cast<std::uint32_t>(data[at + 3]);
        }
        for (std::size_t i = 16; i < 80; ++i) {
            words[i] = rotateLeft(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
        }

        std::uint32_t a = state[0];
        std::uint32_t b = state[1];
        std::uint32_t c = state[2];
        std::uint32_t d = state[3];
        std::uint32_t e = state[4];
        for (std::size_t i = 0; i < 80; ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            const std::uint32_t next = rotateLeft(a, 5) + f + e + k + words[i];
            e = d;
            d = c;
            c = rotateLeft(b, 30);
            b = a;
            a = next;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    }

    std::array<std::uint8_t, 20> digest{};
    for (std::size_t i = 0; i < digest.size(); ++i) {
        digest[i] = static_cast<std::uint8_t>(state[i / 4] >> (24 - 8 * (i % 4)));
    }
    return digest;
}

const char* scopeName(Scope scope) {
    switch (scope) {
        case Scope::User: return "user";
        case Scope::Machine: return "machine";
    }
    throw std::runtime_error("scopeName: unknown scope");
}

std::string normalizedPath(std::string_view path) {
    std::string out(path);
    for (char& c : out) {
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

}  // namespace

std::string Guid::toString() const {
    static const char digits[] = "0123456789ABCDEF";
    std::string out = "{";
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) {
            out += '-';
        }
        out += digits[bytes[i] >> 4];
        out += digits[bytes[i] & 0x0F];
    }
    out += '}';
    return out;
}

Guid nameBasedGuid(const Guid& nameSpace, std::string_view name) {
    std::vector<std::uint8_t> data(nameSpace.bytes.begin(), nameSpace.bytes.end());
    data.insert(data.end(), name.begin(), name.end());
    const std::array<std::uint8_t, 20> digest = sha1(std::move(data));

    Guid guid;
    for (std::size_t i = 0; i < guid.bytes.size(); ++i) {
        guid.bytes[i] = digest[i];
    }
    guid.bytes[6] = static_cast<std::uint8_t>((guid.bytes[6] & 0x0F) | 0x50);   // version 5
    guid.bytes[8] = static_cast<std::uint8_t>((guid.bytes[8] & 0x3F) | 0x80);   // RFC 4122 variant
    return guid;
}

Guid upgradeCode(std::string_view productId) {
    return nameBasedGuid(kNamespace, "upgrade\n" + std::string(productId));
}

Guid componentCode(std::string_view productId, Scope scope, std::string_view installedPath) {
    std::string name = "component\n";
    name += productId;
    name += '\n';
    name += scopeName(scope);
    name += '\n';
    name += normalizedPath(installedPath);
    return nameBasedGuid(kNamespace, name);
}

}  // namespace winstaller
