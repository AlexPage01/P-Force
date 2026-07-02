// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/PasswordHasher.h
//  Ruolo    : Hashing e verifica sicura delle password tramite PBKDF2-HMAC-SHA256
//             (OpenSSL). Espone metodi statici usati da AuthController (registra)
//             e SessionManager (login, rehash silenzioso).
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Dipendenza   : OpenSSL (libcrypto: <openssl/evp.h>, <openssl/rand.h>)
//  Standard     : C++17
//
//  RICOSTRUITO: questo file era referenziato in AuthController.h/.cpp,
//  SessionManager.h/.cpp e Admin.cpp ma risultava assente dal progetto
//  originale. L'interfaccia sottostante è stata dedotta interamente dalle
//  call-site esistenti e dalle specifiche nel piano di test (BE-05) e nella
//  simulazione d'esame (Q33-Q37):
//    — PasswordHasher::hash(password).serialize()
//    — PasswordHasher::verify(plainPassword, storedHash)
//    — PasswordHasher::needsRehash(storedHash)
//  Nessuna funzionalità nuova: solo l'implementazione di un contratto già
//  fissato dal resto del codice.
//
//  Formato hash serializzato (compatibile con la colonna password_hash):
//    "PBKDF2$SHA256$<iterazioni>$<salt_base64>$<hash_base64>"
//
//  Parametri di sicurezza (OWASP 2023+ per PBKDF2-HMAC-SHA256):
//    — Iterazioni : 600.000
//    — Salt       : 16 byte casuali (RAND_bytes, per-password)
//    — Output     : 32 byte (256 bit)
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace pforce {

// =============================================================================
// COSTANTI DI CONFIGURAZIONE
// =============================================================================

/// Numero di iterazioni PBKDF2 correnti. Usato sia per l'hashing di nuove
/// password sia come soglia di confronto in needsRehash().
inline constexpr uint32_t PASSWORD_HASH_ITERATIONS = 600000;

/// Lunghezza del salt casuale in byte.
inline constexpr int PASSWORD_SALT_LENGTH = 16;

/// Lunghezza dell'output derivato (digest) in byte.
inline constexpr int PASSWORD_HASH_LENGTH = 32;

// =============================================================================
// STRUCT HashResult
//
// Contenitore per il risultato di un'operazione di hashing. Mantiene
// algoritmo, iterazioni, salt e digest separati fino al momento della
// serializzazione, per facilitare eventuali test unitari sui singoli campi.
// =============================================================================

struct HashResult {
    uint32_t    iterations;   ///< Numero di iterazioni PBKDF2 usate.
    std::string saltBase64;   ///< Salt casuale, codificato in Base64.
    std::string hashBase64;   ///< Digest derivato, codificato in Base64.

    /**
     * @brief Serializza il risultato nel formato memorizzabile a DB.
     * @return Stringa nel formato "PBKDF2$SHA256$<iter>$<salt>$<hash>".
     */
    [[nodiscard]] std::string serialize() const;
};

// =============================================================================
// CLASSE PasswordHasher
//
// Classe puramente statica (nessuno stato, nessuna istanza). Incapsula
// l'algoritmo PBKDF2-HMAC-SHA256 fornito da OpenSSL dietro un'interfaccia
// minimale pensata per essere chiamata direttamente dal Service layer
// (AuthController, SessionManager), senza esporre dettagli crittografici
// al resto dell'applicazione.
// =============================================================================

class PasswordHasher {
public:
    PasswordHasher() = delete; ///< Classe non istanziabile: solo metodi statici.

    /**
     * @brief Genera un hash sicuro per una password in chiaro.
     *
     * Genera un salt casuale (RAND_bytes) e applica PBKDF2-HMAC-SHA256 con
     * PASSWORD_HASH_ITERATIONS iterazioni. Il salt è diverso ad ogni
     * chiamata: due hash della stessa password sono sempre diversi tra loro.
     *
     * @param plainPassword Password in chiaro.
     * @return HashResult pronto per essere serializzato e salvato nel DB.
     * @throws std::runtime_error Se OpenSSL fallisce (RAND_bytes o PBKDF2).
     */
    [[nodiscard]] static HashResult hash(std::string_view plainPassword);

    /**
     * @brief Verifica una password in chiaro contro un hash memorizzato.
     *
     * Effettua il confronto in tempo costante (senza early-return sul primo
     * byte diverso) per mitigare attacchi a canale laterale basati sul
     * tempo di risposta.
     *
     * @param plainPassword Password in chiaro fornita dall'utente.
     * @param storedHash    Hash serializzato letto dalla colonna password_hash.
     * @return true se la password corrisponde, false altrimenti.
     * @throws std::runtime_error Se storedHash non è nel formato atteso
     *         (hash corrotto nel DB) o se OpenSSL fallisce.
     */
    [[nodiscard]] static bool verify(std::string_view plainPassword,
                                      const std::string& storedHash);

    /**
     * @brief Determina se un hash memorizzato va rigenerato.
     *
     * Confronta il numero di iterazioni codificato nell'hash con lo
     * standard corrente (PASSWORD_HASH_ITERATIONS). Usato da
     * SessionManager::rehashPasswordIfNeeded() per alzare gradualmente
     * lo standard di sicurezza sulla base utenti, senza forzare un reset
     * password collettivo.
     *
     * @param storedHash Hash serializzato letto dal DB.
     * @return true se le iterazioni memorizzate sono inferiori allo standard
     *         corrente (o se il formato non è riconosciuto).
     */
    [[nodiscard]] static bool needsRehash(const std::string& storedHash) noexcept;

private:
    /// Deriva PASSWORD_HASH_LENGTH byte da (password, salt) via PBKDF2-HMAC-SHA256.
    static std::string derive(std::string_view plainPassword,
                               const std::string& saltRaw,
                               uint32_t iterations);

    /// Genera PASSWORD_SALT_LENGTH byte casuali crittograficamente sicuri.
    static std::string generateSalt();

    /// Parsing del formato serializzato in componenti (iterazioni, salt, hash).
    /// Lancia std::runtime_error se il formato non è "PBKDF2$SHA256$...".
    static HashResult parse(const std::string& storedHash);

    /// Codifica/decodifica Base64 (wrapper su EVP_EncodeBlock/EVP_DecodeBlock).
    static std::string base64Encode(const std::string& raw);
    static std::string base64Decode(const std::string& encoded);

    /// Confronto in tempo costante tra due buffer di uguale lunghezza attesa.
    static bool constantTimeEquals(const std::string& a, const std::string& b) noexcept;
};

} // namespace pforce
