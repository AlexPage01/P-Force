// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : services/SessionManager.cpp
//  Ruolo    : Implementazione della gestione sessione utente.
//             Login con PBKDF2 verify + rehash automatico, logout,
//             controllo timeout, RBAC, audit trail su Logger.
//
//  Architettura : MVC — Service Layer (services/)
//  Standard     : C++17
//  Dipendenze   : SessionManager.h, AppException.h, PasswordHasher.h,
//                 Validator.h, Logger.h, DatabaseManager.h
//
//  Note implementative:
//    — La password in chiaro è mantenuta in un std::string locale per
//      il solo tempo necessario alla verifica; non finisce in nessun
//      attributo della classe né in UserSession.
//    — checkLockout() è chiamata PRIMA della query DB: evita di effettuare
//      I/O inutile quando il client è già in stato di lockout.
//    — buildSession() converte i valori stringa del DB nei tipi C++ corretti
//      (int per id, bool per attivo, UserRole per ruolo). È l'unico punto
//      in cui avviene questa conversione per le entità utente.
//    — updateLastLogin() e rehashPasswordIfNeeded() sono noexcept: errori
//      non bloccanti loggati ma non rilanciati (il login è già avvenuto).
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "SessionManager.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>

namespace pforce {

// =============================================================================
// COSTANTI LOCALI
// =============================================================================

namespace {

/// Contesto Logger per tutti i messaggi di questo file.
constexpr std::string_view CTX = "SessionManager";

/// Query di login: recupera tutti i campi necessari per UserSession
/// più il password_hash per la verifica. Filtra per email normalizzata.
constexpr std::string_view SQL_LOGIN =
    "SELECT id, email, username, nome, cognome, ruolo, attivo, password_hash "
    "FROM utenti "
    "WHERE LOWER(email) = LOWER(?) AND attivo = 1 "
    "LIMIT 1";

/// Query per recuperare l'utente anche se disabilitato (per il messaggio
/// "account disabilitato" distinto da "credenziali errate").
constexpr std::string_view SQL_FIND_BY_EMAIL =
    "SELECT id, email, username, nome, cognome, ruolo, attivo, password_hash "
    "FROM utenti "
    "WHERE LOWER(email) = LOWER(?) "
    "LIMIT 1";

/// Aggiornamento timestamp last_login dopo autenticazione riuscita.
constexpr std::string_view SQL_UPDATE_LAST_LOGIN =
    "UPDATE utenti SET last_login = CURRENT_TIMESTAMP WHERE id = ?";

/// Aggiornamento password_hash per rehash silenzioso.
constexpr std::string_view SQL_UPDATE_PASSWORD_HASH =
    "UPDATE utenti SET password_hash = ? WHERE id = ?";

} // namespace anonimo

// =============================================================================
// SEZIONE 1 — SINGLETON
// =============================================================================

SessionManager& SessionManager::instance() {
    static SessionManager inst;
    return inst;
}

// =============================================================================
// SEZIONE 2 — INIZIALIZZAZIONE
// =============================================================================

void SessionManager::init(DatabaseManager& db) {
    if (m_initialized) {
        PFORCE_LOG_WARNING(CTX, "init() chiamato più di una volta — ignorato");
        return;
    }
    m_db          = &db;
    m_initialized = true;
    PFORCE_LOG_INFO(CTX, "SessionManager inizializzato");
}

// =============================================================================
// SEZIONE 3 — LOGIN
// =============================================================================

void SessionManager::login(std::string_view email, std::string_view plainPassword) {

    // -------------------------------------------------------------------------
    // 3a. Precondizione: init() deve essere stato chiamato
    // -------------------------------------------------------------------------
    if (!m_initialized || !m_db) {
        throw std::logic_error(
            "SessionManager::login — init() non è stato chiamato. "
            "Inizializzare il SessionManager prima di usarlo.");
    }

    // -------------------------------------------------------------------------
    // 3b. Validazione formato input (Validator — nessuna query DB ancora)
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validateEmail(email); !res) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            res.error,
            "email",
            std::string(CTX) + "::login");
    }

    if (plainPassword.empty()) {
        throw makeValidationException(
            ValidationErrorCode::EmptyField,
            "La password non può essere vuota.",
            "password",
            std::string(CTX) + "::login");
    }

    // -------------------------------------------------------------------------
    // 3c. Controllo lockout (PRIMA della query DB)
    // -------------------------------------------------------------------------
    checkLockout();

    // -------------------------------------------------------------------------
    // 3d. Normalizzazione email a lowercase per confronto case-insensitive
    //     (il DB usa LOWER() ma normalizziamo anche lato C++ per coerenza)
    // -------------------------------------------------------------------------
    std::string normalizedEmail(email);
    std::transform(normalizedEmail.begin(), normalizedEmail.end(),
                   normalizedEmail.begin(),
                   [](unsigned char c) { return std::tolower(c); });

    // -------------------------------------------------------------------------
    // 3e. Ricerca utente nel DB (inclusi account disabilitati, per dare
    //     un messaggio appropriato invece di "credenziali errate")
    // -------------------------------------------------------------------------
    const Row userRow = m_db->queryOne(std::string(SQL_FIND_BY_EMAIL),
                                        { normalizedEmail });

    if (userRow.empty()) {
        // Email non trovata: incrementa contatore e lancia credenziali errate.
        // NON rivelare che l'email non esiste (user enumeration prevention).
        PFORCE_LOG_WARNING(CTX, "Login fallito: email non trovata",
                           "email=" + normalizedEmail);
        recordFailedAttempt();
        throw InvalidCredentialsException(std::string(CTX) + "::login");
    }

    // -------------------------------------------------------------------------
    // 3f. Verifica account attivo
    //     Controllo separato dalla query per dare un messaggio UI specifico.
    // -------------------------------------------------------------------------
    const bool attivo = (userRow.at("attivo") == "1");
    if (!attivo) {
        // Account disabilitato: non incrementiamo il contatore tentativi
        // (non è un tentativo di brute force, è un account bloccato).
        PFORCE_LOG_WARNING(CTX, "Login fallito: account disabilitato",
                           "email=" + normalizedEmail);
        throw AuthenticationException(
            AuthErrorCode::AccountDisabled,
            "Il tuo account è stato disabilitato. "
            "Contattare l'amministratore per maggiori informazioni.",
            "Account disabilitato per email=" + normalizedEmail,
            std::string(CTX) + "::login");
    }

    // -------------------------------------------------------------------------
    // 3g. Verifica password con PBKDF2 constant-time
    // -------------------------------------------------------------------------
    const std::string& storedHash = userRow.at("password_hash");

    bool passwordOk = false;
    try {
        passwordOk = PasswordHasher::verify(plainPassword, storedHash);
    } catch (const std::exception& e) {
        // Hash corrotto nel DB: errore tecnico, non credenziali errate
        PFORCE_LOG_ERROR(CTX, "Verifica password fallita per errore tecnico", e.what());
        throw DatabaseException(
            DbErrorCode::QueryFailed,
            "Errore durante la verifica delle credenziali. Riprovare.",
            std::string("PasswordHasher::verify: ") + e.what(),
            std::string(CTX) + "::login");
    }

    if (!passwordOk) {
        PFORCE_LOG_WARNING(CTX, "Login fallito: password errata",
                           "email=" + normalizedEmail);
        recordFailedAttempt();
        throw InvalidCredentialsException(std::string(CTX) + "::login");
    }

    // -------------------------------------------------------------------------
    // 3h. Login riuscito — reset contatore tentativi falliti
    // -------------------------------------------------------------------------
    resetFailedAttempts();

    // -------------------------------------------------------------------------
    // 3i. Costruzione UserSession dalla riga DB
    // -------------------------------------------------------------------------
    try {
        m_session = buildSession(userRow);
    } catch (const std::exception& e) {
        PFORCE_LOG_ERROR(CTX, "buildSession fallito dopo login riuscito", e.what());
        throw std::runtime_error(
            "Errore interno durante la creazione della sessione. Riprovare.");
    }

    // -------------------------------------------------------------------------
    // 3j. Aggiornamenti post-login (non bloccanti)
    // -------------------------------------------------------------------------
    const int userId = m_session->id;

    updateLastLogin(userId);
    rehashPasswordIfNeeded(userId, plainPassword);

    // -------------------------------------------------------------------------
    // 3k. Audit log
    // -------------------------------------------------------------------------
    PFORCE_LOG_INFO(CTX, "Login riuscito",
                    "user_id=" + std::to_string(userId) +
                    " email="  + normalizedEmail +
                    " ruolo="  + std::string(roleToString(m_session->ruolo)));
}

// =============================================================================
// SEZIONE 4 — LOGOUT
// =============================================================================

void SessionManager::logout() noexcept {
    if (!m_session.has_value()) {
        // Nessuna sessione attiva: no-op idempotente
        return;
    }

    // Audit log prima di azzerare la sessione
    PFORCE_LOG_INFO(CTX, "Logout",
                    "user_id=" + std::to_string(m_session->id) +
                    " email="  + m_session->email);

    // Azzeramento completo della sessione in memoria
    m_session.reset();
    resetFailedAttempts();
}

// =============================================================================
// SEZIONE 5 — STATO SESSIONE
// =============================================================================

bool SessionManager::isAuthenticated() noexcept {
    if (!m_session.has_value()) return false;

    // Controllo timeout: se m_timeoutMinutes == 0 il timeout è disabilitato
    if (m_timeoutMinutes > 0) {
        const auto now     = std::chrono::system_clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::minutes>(
                                 now - m_session->lastActivity).count();

        if (elapsed >= m_timeoutMinutes) {
            PFORCE_LOG_INFO(CTX, "Sessione scaduta per inattività",
                            "user_id=" + std::to_string(m_session->id) +
                            " inattiva_da=" + std::to_string(elapsed) + " minuti");
            // Logout automatico per timeout
            logout();
            return false;
        }
    }

    return true;
}

std::optional<UserSession> SessionManager::currentUser() const noexcept {
    return m_session;
}

const UserSession& SessionManager::requireCurrentUser() const {
    if (!m_session.has_value()) {
        throw SessionExpiredException(std::string(CTX) + "::requireCurrentUser");
    }
    return *m_session;
}

void SessionManager::touchActivity() noexcept {
    if (m_session.has_value()) {
        m_session->lastActivity = std::chrono::system_clock::now();
    }
}

// =============================================================================
// SEZIONE 6 — CONTROLLO PERMESSI (RBAC)
// =============================================================================

void SessionManager::requireRole(UserRole required) const {
    const UserSession& user = requireCurrentUser(); // lancia se no sessione

    if (user.ruolo != required) {
        PFORCE_LOG_WARNING(CTX, "Accesso negato: ruolo insufficiente",
                           "user_id=" + std::to_string(user.id) +
                           " ruolo_corrente=" + std::string(roleToString(user.ruolo)) +
                           " ruolo_richiesto=" + std::string(roleToString(required)));

        throw UnauthorizedException(
            std::string(roleToString(required)),
            std::string(CTX) + "::requireRole");
    }
}

void SessionManager::requireAnyRole(std::initializer_list<UserRole> roles) const {
    const UserSession& user = requireCurrentUser();

    const bool hasRole = std::any_of(roles.begin(), roles.end(),
        [&user](UserRole r) { return user.ruolo == r; });

    if (!hasRole) {
        PFORCE_LOG_WARNING(CTX, "Accesso negato: nessuno dei ruoli richiesti",
                           "user_id=" + std::to_string(user.id) +
                           " ruolo_corrente=" + std::string(roleToString(user.ruolo)));

        throw UnauthorizedException(
            "Trainer o Nutrizionista",
            std::string(CTX) + "::requireAnyRole");
    }
}

void SessionManager::requireOwnerOrPrivileged(int resourceOwnerId) const {
    const UserSession& user = requireCurrentUser();

    // I ruoli privilegiati (Trainer, Nutrizionista) possono accedere
    // alle risorse di qualsiasi cliente. I Clienti solo alle proprie.
    const bool isPrivileged = (user.ruolo == UserRole::Trainer ||
                               user.ruolo == UserRole::Nutrizionista);
    const bool isOwner      = (user.id == resourceOwnerId);

    if (!isOwner && !isPrivileged) {
        PFORCE_LOG_WARNING(CTX, "Accesso negato: risorsa di altro utente",
                           "user_id=" + std::to_string(user.id) +
                           " owner_id=" + std::to_string(resourceOwnerId));

        throw UnauthorizedException(
            {},
            std::string(CTX) + "::requireOwnerOrPrivileged");
    }
}

// =============================================================================
// SEZIONE 7 — CONFIGURAZIONE
// =============================================================================

void SessionManager::setSessionTimeout(int minutes) noexcept {
    m_timeoutMinutes = (minutes >= 0) ? minutes : SESSION_TIMEOUT_MINUTES;
    PFORCE_LOG_INFO(CTX, "Timeout sessione aggiornato",
                    std::to_string(m_timeoutMinutes) + " minuti");
}

int SessionManager::failedAttempts() const noexcept {
    return m_failedAttempts;
}

// =============================================================================
// SEZIONE 8 — CONVERSIONI RUOLO
// =============================================================================

UserRole SessionManager::parseRole(std::string_view roleStr) noexcept {
    // Confronto case-insensitive tramite lowercase manuale
    std::string lower(roleStr);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return std::tolower(c); });

    if (lower == "cliente")       return UserRole::Cliente;
    if (lower == "trainer")       return UserRole::Trainer;
    if (lower == "nutrizionista") return UserRole::Nutrizionista;

    return UserRole::Unknown;
}

std::string_view SessionManager::roleToString(UserRole role) noexcept {
    switch (role) {
        case UserRole::Cliente:       return "Cliente";
        case UserRole::Trainer:       return "Trainer";
        case UserRole::Nutrizionista: return "Nutrizionista";
        default:                      return "Sconosciuto";
    }
}

// =============================================================================
// SEZIONE 9 — METODI PRIVATI
// =============================================================================

// -----------------------------------------------------------------------------
// 9a. checkLockout
// -----------------------------------------------------------------------------
void SessionManager::checkLockout() const {
    if (m_failedAttempts < MAX_FAILED_ATTEMPTS) return;

    const auto now = std::chrono::system_clock::now();
    if (now < m_lockoutUntil) {
        const auto secondsLeft = std::chrono::duration_cast<std::chrono::seconds>(
                                     m_lockoutUntil - now).count();

        PFORCE_LOG_WARNING(CTX, "Login bloccato: troppi tentativi falliti",
                           "secondi_rimanenti=" + std::to_string(secondsLeft));

        throw AuthenticationException(
            AuthErrorCode::TooManyAttempts,
            "Troppi tentativi di accesso falliti. "
            "Riprovare tra " + std::to_string(secondsLeft) + " secondi.",
            "Lockout attivo: " + std::to_string(secondsLeft) + "s rimanenti",
            std::string(CTX) + "::checkLockout");
    }
}

// -----------------------------------------------------------------------------
// 9b. recordFailedAttempt
// -----------------------------------------------------------------------------
void SessionManager::recordFailedAttempt() noexcept {
    ++m_failedAttempts;

    if (m_failedAttempts >= MAX_FAILED_ATTEMPTS) {
        m_lockoutUntil = std::chrono::system_clock::now() +
                         std::chrono::seconds(LOCKOUT_DURATION_SECONDS);

        PFORCE_LOG_WARNING(CTX, "Lockout attivato",
                           "tentativi=" + std::to_string(m_failedAttempts) +
                           " durata=" + std::to_string(LOCKOUT_DURATION_SECONDS) + "s");
    }
}

// -----------------------------------------------------------------------------
// 9c. resetFailedAttempts
// -----------------------------------------------------------------------------
void SessionManager::resetFailedAttempts() noexcept {
    m_failedAttempts = 0;
    m_lockoutUntil   = {};
}

// -----------------------------------------------------------------------------
// 9d. buildSession
//
// Converte i valori stringa del DB (colonna → stringa) nei tipi C++ corretti.
// È l'unico punto in cui avviene questa conversione per le entità utente.
// -----------------------------------------------------------------------------
UserSession SessionManager::buildSession(const Row& row) const {
    UserSession session;

    // --- id (int) ---
    try {
        session.id = std::stoi(row.at("id"));
    } catch (const std::exception&) {
        throw std::runtime_error("buildSession: campo 'id' mancante o non numerico.");
    }

    // --- Campi stringa obbligatori ---
    auto getField = [&](const std::string& key) -> const std::string& {
        auto it = row.find(key);
        if (it == row.end() || it->second.empty()) {
            throw std::runtime_error(
                "buildSession: campo obbligatorio '" + key + "' mancante.");
        }
        return it->second;
    };

    session.email    = getField("email");
    session.username = getField("username");
    session.nome     = getField("nome");
    session.cognome  = getField("cognome");

    // --- ruolo (enum) ---
    session.ruolo = parseRole(getField("ruolo"));
    if (session.ruolo == UserRole::Unknown) {
        throw std::runtime_error(
            "buildSession: ruolo non riconosciuto '" + row.at("ruolo") + "'.");
    }

    // --- attivo (bool) ---
    // Il valore "1" dal DB corrisponde a true; qualsiasi altro valore è false.
    const auto attivoIt = row.find("attivo");
    session.attivo = (attivoIt != row.end() && attivoIt->second == "1");

    // --- Timestamp di sessione (impostati adesso, non dal DB) ---
    const auto now      = std::chrono::system_clock::now();
    session.loginTime    = now;
    session.lastActivity = now;

    return session;
}

// -----------------------------------------------------------------------------
// 9e. updateLastLogin
// -----------------------------------------------------------------------------
void SessionManager::updateLastLogin(int userId) noexcept {
    try {
        m_db->execute(std::string(SQL_UPDATE_LAST_LOGIN),
                      { std::to_string(userId) });
        PFORCE_LOG_INFO(CTX, "last_login aggiornato",
                        "user_id=" + std::to_string(userId));
    } catch (const std::exception& e) {
        // Non bloccante: il login è già avvenuto con successo
        PFORCE_LOG_WARNING(CTX, "Aggiornamento last_login fallito", e.what());
    }
}

// -----------------------------------------------------------------------------
// 9f. rehashPasswordIfNeeded
// -----------------------------------------------------------------------------
void SessionManager::rehashPasswordIfNeeded(int              userId,
                                             std::string_view plainPassword) noexcept
{
    try {
        const Row row = m_db->queryOne(
            "SELECT password_hash FROM utenti WHERE id = ?",
            { std::to_string(userId) });

        if (row.empty()) return;

        const std::string& storedHash = row.at("password_hash");

        if (!PasswordHasher::needsRehash(storedHash)) return;

        // Il hash è obsoleto: rigeneriamo con i parametri correnti
        const std::string newHash = PasswordHasher::hash(plainPassword).serialize();

        m_db->execute(std::string(SQL_UPDATE_PASSWORD_HASH),
                      { newHash, std::to_string(userId) });

        PFORCE_LOG_INFO(CTX, "Rehash password eseguito silenziosamente",
                        "user_id=" + std::to_string(userId));

    } catch (const std::exception& e) {
        // Non bloccante: il login è già avvenuto con successo
        PFORCE_LOG_WARNING(CTX, "Rehash password fallito", e.what());
    }
}

} // namespace pforce
