// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/PasswordHasher.cpp
//  Ruolo    : Implementazione dell'hashing PBKDF2-HMAC-SHA256 tramite OpenSSL.
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//  Dipendenze   : PasswordHasher.h, <openssl/evp.h>, <openssl/rand.h>,
//                 <sstream>, <stdexcept>, <vector>
//
//  Note implementative:
//    — RAND_bytes() è il generatore casuale crittografico di OpenSSL, adatto
//      alla generazione del salt (a differenza di std::rand()).
//    — PKCS5_PBKDF2_HMAC() con EVP_sha256() implementa PBKDF2-HMAC-SHA256
//      secondo RFC 8018.
//    — Il confronto in verify() passa sempre per constantTimeEquals(): non
//      usiamo mai operator== su std::string per dati sensibili, per evitare
//      che il tempo di confronto riveli informazioni sul primo byte diverso.
//    — Base64 è implementato con EVP_EncodeBlock/EVP_DecodeBlock (già
//      disponibili con libcrypto, nessuna dipendenza aggiuntiva).
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "PasswordHasher.h"

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <sstream>
#include <stdexcept>
#include <vector>

namespace pforce {

// =============================================================================
// HashResult::serialize()
// =============================================================================

std::string HashResult::serialize() const {
    // Formato: "PBKDF2$SHA256$<iterazioni>$<salt_base64>$<hash_base64>"
    std::ostringstream oss;
    oss << "PBKDF2$SHA256$" << iterations << "$" << saltBase64 << "$" << hashBase64;
    return oss.str();
}

// =============================================================================
// SEZIONE 1 — BASE64 (wrapper su OpenSSL EVP_EncodeBlock/EVP_DecodeBlock)
// =============================================================================

std::string PasswordHasher::base64Encode(const std::string& raw) {
    // EVP_EncodeBlock richiede un buffer di output di almeno
    // 4 * ceil(n/3) + 1 byte (include il terminatore nullo interno).
    const int outLen = 4 * ((static_cast<int>(raw.size()) + 2) / 3) + 1;
    std::vector<unsigned char> buffer(static_cast<size_t>(outLen));

    const int written = EVP_EncodeBlock(
        buffer.data(),
        reinterpret_cast<const unsigned char*>(raw.data()),
        static_cast<int>(raw.size()));

    return std::string(reinterpret_cast<char*>(buffer.data()), static_cast<size_t>(written));
}

std::string PasswordHasher::base64Decode(const std::string& encoded) {
    // EVP_DecodeBlock richiede un buffer di output di almeno 3 * n/4 byte
    // e può introdurre fino a 2 byte di padding spurio che vanno rimossi
    // in base al numero di '=' finali nella stringa codificata.
    std::vector<unsigned char> buffer(encoded.size() / 4 * 3 + 3);

    const int written = EVP_DecodeBlock(
        buffer.data(),
        reinterpret_cast<const unsigned char*>(encoded.data()),
        static_cast<int>(encoded.size()));

    if (written < 0) {
        throw std::runtime_error("PasswordHasher::base64Decode: input Base64 non valido");
    }

    int padding = 0;
    if (encoded.size() >= 2) {
        if (encoded[encoded.size() - 1] == '=') ++padding;
        if (encoded[encoded.size() - 2] == '=') ++padding;
    }

    const size_t actualLen = static_cast<size_t>(written) - static_cast<size_t>(padding);
    return std::string(reinterpret_cast<char*>(buffer.data()), actualLen);
}

// =============================================================================
// SEZIONE 2 — CONFRONTO IN TEMPO COSTANTE
// =============================================================================

bool PasswordHasher::constantTimeEquals(const std::string& a, const std::string& b) noexcept {
    // Lunghezze diverse: falliamo subito. Questo non introduce un side-channel
    // significativo perché la lunghezza del digest è fissa (PASSWORD_HASH_LENGTH)
    // per ogni hash generato correttamente da questa stessa classe.
    if (a.size() != b.size()) return false;

    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    }
    return diff == 0;
}

// =============================================================================
// SEZIONE 3 — GENERAZIONE SALT E DERIVAZIONE PBKDF2
// =============================================================================

std::string PasswordHasher::generateSalt() {
    std::vector<unsigned char> salt(PASSWORD_SALT_LENGTH);

    if (RAND_bytes(salt.data(), PASSWORD_SALT_LENGTH) != 1) {
        throw std::runtime_error(
            "PasswordHasher::generateSalt: RAND_bytes fallito (generatore OpenSSL non disponibile)");
    }

    return std::string(reinterpret_cast<char*>(salt.data()), salt.size());
}

std::string PasswordHasher::derive(std::string_view plainPassword,
                                    const std::string& saltRaw,
                                    uint32_t iterations) {
    std::vector<unsigned char> digest(PASSWORD_HASH_LENGTH);

    const int ok = PKCS5_PBKDF2_HMAC(
        plainPassword.data(),
        static_cast<int>(plainPassword.size()),
        reinterpret_cast<const unsigned char*>(saltRaw.data()),
        static_cast<int>(saltRaw.size()),
        static_cast<int>(iterations),
        EVP_sha256(),
        PASSWORD_HASH_LENGTH,
        digest.data());

    if (ok != 1) {
        throw std::runtime_error(
            "PasswordHasher::derive: PKCS5_PBKDF2_HMAC fallito");
    }

    return std::string(reinterpret_cast<char*>(digest.data()), digest.size());
}

// =============================================================================
// SEZIONE 4 — PARSING DEL FORMATO SERIALIZZATO
// =============================================================================

HashResult PasswordHasher::parse(const std::string& storedHash) {
    // Formato atteso: "PBKDF2$SHA256$<iterazioni>$<salt_base64>$<hash_base64>"
    std::vector<std::string> parts;
    std::string current;
    for (char c : storedHash) {
        if (c == '$') {
            parts.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    parts.push_back(current);

    if (parts.size() != 5 || parts[0] != "PBKDF2" || parts[1] != "SHA256") {
        throw std::runtime_error(
            "PasswordHasher::parse: formato hash non riconosciuto (atteso PBKDF2$SHA256$...)");
    }

    HashResult result;
    try {
        result.iterations = static_cast<uint32_t>(std::stoul(parts[2]));
    } catch (const std::exception&) {
        throw std::runtime_error(
            "PasswordHasher::parse: numero di iterazioni non valido nell'hash memorizzato");
    }
    result.saltBase64 = parts[3];
    result.hashBase64 = parts[4];

    return result;
}

// =============================================================================
// SEZIONE 5 — API PUBBLICA
// =============================================================================

HashResult PasswordHasher::hash(std::string_view plainPassword) {
    const std::string saltRaw = generateSalt();
    const std::string digestRaw = derive(plainPassword, saltRaw, PASSWORD_HASH_ITERATIONS);

    HashResult result;
    result.iterations = PASSWORD_HASH_ITERATIONS;
    result.saltBase64  = base64Encode(saltRaw);
    result.hashBase64  = base64Encode(digestRaw);

    return result;
}

bool PasswordHasher::verify(std::string_view plainPassword, const std::string& storedHash) {
    const HashResult parsed = parse(storedHash);

    const std::string saltRaw = base64Decode(parsed.saltBase64);
    const std::string expectedDigestRaw = base64Decode(parsed.hashBase64);

    const std::string actualDigestRaw = derive(plainPassword, saltRaw, parsed.iterations);

    return constantTimeEquals(actualDigestRaw, expectedDigestRaw);
}

bool PasswordHasher::needsRehash(const std::string& storedHash) noexcept {
    try {
        const HashResult parsed = parse(storedHash);
        return parsed.iterations < PASSWORD_HASH_ITERATIONS;
    } catch (const std::exception&) {
        // Formato non riconosciuto: trattiamo come "necessita rehash" così che
        // un prossimo login riuscito lo rigeneri nel formato corrente, invece
        // di lasciare un hash illeggibile permanentemente nel DB.
        return true;
    }
}

} // namespace pforce
