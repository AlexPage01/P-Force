// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : services/SessionManager.h
//  Ruolo    : Gestione centralizzata della sessione utente attiva.
//             Responsabile di login, logout, accesso all'utente corrente
//             e verifica dei permessi per ruolo.
//             È il punto di ingresso del Service layer per qualsiasi
//             operazione che richieda autenticazione.
//
//  Architettura : MVC — Service Layer (services/)
//  Standard     : C++17
//  Dipendenze   : DatabaseManager.h, PasswordHasher.h, AppException.h,
//                 Logger.h, Validator.h
//                 <chrono>, <optional>, <string>, <string_view>
//
//  Posizione nella gerarchia MVC:
//
//    Controller (GUI)
//         │  chiama
//         ▼
//    SessionManager          ← questo file
//         │  usa
//         ├── DatabaseManager   (query utenti)
//         ├── PasswordHasher    (verifica hash)
//         ├── Validator         (sanity check input)
//         └── Logger            (audit trail login/logout)
//
//  Struttura dati in memoria:
//
//    SessionManager tiene in memoria un oggetto UserSession che contiene
//    tutti i campi dell'utente autenticato letti dal DB al momento del login.
//    Nessuna password è mai mantenuta in memoria dopo la verifica.
//
//  Sicurezza:
//    — Contatore tentativi falliti con lockout temporaneo (MAX_FAILED_ATTEMPTS).
//    — Timeout di sessione configurabile (SESSION_TIMEOUT_MINUTES).
//    — Rehash automatico della password se il numero di iterazioni è obsoleto.
//    — Audit trail completo su file di log per ogni evento di autenticazione.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include "../database/DatabaseManager.h"
#include "../utils/AppException.h"
#include "../utils/Logger.h"
#include "../utils/PasswordHasher.h"
#include "../utils/Validator.h"

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace pforce {

// =============================================================================
// SEZIONE 1 — ENUM UserRole
//
// Rappresenta i ruoli applicativi di P-Force.
// Usato per il controllo degli accessi (RBAC) nel Service layer.
// Corrisponde ai valori della colonna 'ruolo' nella tabella utenti.
// =============================================================================

enum class UserRole {
    Cliente,        ///< Utente finale che fruisce dei servizi della palestra.
    Trainer,        ///< Personal trainer che crea e assegna programmi.
    Nutrizionista,  ///< Nutrizionista che crea e assegna piani alimentari.
    Unknown         ///< Valore di fallback per ruoli non riconosciuti.
};

// =============================================================================
// SEZIONE 2 — STRUCT UserSession
//
// Snapshot immutabile dell'utente autenticato, popolato al momento del login
// dalla riga del database. Nessun dato sensibile (password) è incluso.
//
// Immutabile by design: i campi sono const dopo la costruzione.
// Per aggiornare i dati dell'utente occorre fare logout e login.
// (Alternativa v2.0: metodo refreshCurrentUser() che rilegge il DB.)
// =============================================================================

struct UserSession {
    // -------------------------------------------------------------------------
    // Dati identità (letti dalla tabella 'utenti')
    // -------------------------------------------------------------------------
    int         id;           ///< PK dell'utente nel DB.
    std::string email;        ///< Email univoca (usata come login identifier).
    std::string username;     ///< Username visualizzato nell'UI.
    std::string nome;         ///< Nome proprio.
    std::string cognome;      ///< Cognome.
    UserRole    ruolo;        ///< Ruolo applicativo (Cliente/Trainer/Nutrizionista).
    bool        attivo;       ///< false se l'account è stato disabilitato.

    // -------------------------------------------------------------------------
    // Metadati di sessione (impostati dal SessionManager al momento del login)
    // -------------------------------------------------------------------------
    std::chrono::system_clock::time_point loginTime;    ///< Timestamp del login.
    std::chrono::system_clock::time_point lastActivity; ///< Ultimo accesso registrato.

    // -------------------------------------------------------------------------
    // Metodi di convenienza
    // -------------------------------------------------------------------------

    /** @return Nome completo "Nome Cognome" per visualizzazione UI. */
    [[nodiscard]] std::string fullName() const {
        return nome + " " + cognome;
    }

    /** @return true se il ruolo è Trainer. */
    [[nodiscard]] bool isTrainer() const noexcept {
        return ruolo == UserRole::Trainer;
    }

    /** @return true se il ruolo è Nutrizionista. */
    [[nodiscard]] bool isNutrizionista() const noexcept {
        return ruolo == UserRole::Nutrizionista;
    }

    /** @return true se il ruolo è Cliente. */
    [[nodiscard]] bool isCliente() const noexcept {
        return ruolo == UserRole::Cliente;
    }
};

// =============================================================================
// SEZIONE 3 — CLASSE SessionManager
//
// Singleton che gestisce l'unica sessione attiva dell'applicazione desktop.
// (Un'istanza per processo: un utente alla volta, architettura mono-utente.)
//
// Il Singleton è giustificato qui perché:
//   — Lo stato "chi è loggato" è unico e globale per l'applicazione.
//   — Tutti i Controller devono accedervi senza dover ricevere un riferimento
//     via dependency injection (che in un'app desktop con Qt sarebbe verbose).
//   — La dipendenza da DatabaseManager è iniettata via init(), non nel
//     costruttore, per consentire l'inizializzazione lazy dopo l'apertura del DB.
//
// Per v2.0 multi-utente (client-server) questo diventa un SessionRegistry
// con una mappa token → UserSession.
// =============================================================================

class SessionManager {
public:
    // =========================================================================
    // Accesso Singleton
    // =========================================================================

    /**
     * @brief Restituisce l'istanza unica del SessionManager (magic static).
     */
    static SessionManager& instance();

    // =========================================================================
    // Non copiabile / non spostabile — invariante Singleton
    // =========================================================================
    SessionManager(const SessionManager&)            = delete;
    SessionManager& operator=(const SessionManager&) = delete;
    SessionManager(SessionManager&&)                 = delete;
    SessionManager& operator=(SessionManager&&)      = delete;

    // =========================================================================
    // SEZIONE 3.1 — Inizializzazione
    // =========================================================================

    /**
     * @brief Inietta la dipendenza dal DatabaseManager.
     *
     * Deve essere chiamato una volta sola all'avvio dell'applicazione,
     * dopo che DatabaseManager è stato inizializzato con successo.
     * Separare init() dal costruttore evita dipendenze circolari tra
     * i Singleton e permette il testing con un DB in-memory.
     *
     * @param db  Riferimento al DatabaseManager aperto e funzionante.
     *
     * @throws std::logic_error  Se chiamato più di una volta.
     */
    void init(DatabaseManager& db);

    // =========================================================================
    // SEZIONE 3.2 — Autenticazione
    // =========================================================================

    /**
     * @brief Autentica un utente tramite email e password in chiaro.
     *
     * Flusso completo:
     *   1. Validazione formato email e password non vuota (Validator).
     *   2. Verifica lockout: se i tentativi falliti superano MAX_FAILED_ATTEMPTS
     *      e il lockout non è scaduto, lancia TooManyAttemptsException.
     *   3. Ricerca utente per email nel DB (query parametrizzata).
     *   4. Verifica che l'account sia attivo (campo 'attivo' = 1).
     *   5. Verifica password via PasswordHasher::verify() (constant-time).
     *   6. Rehash silenzioso se PasswordHasher::needsRehash() è true.
     *   7. Popolamento UserSession e aggiornamento timestamp last_login nel DB.
     *   8. Reset contatore tentativi falliti.
     *   9. Log audit dell'evento.
     *
     * @param email          Email dell'utente (case-insensitive: normalizzata a lowercase).
     * @param plainPassword  Password in chiaro (mai persistita).
     *
     * @throws FieldValidationException    Se email o password sono malformate.
     * @throws InvalidCredentialsException Se email non trovata o password errata.
     * @throws AuthenticationException     Se account disabilitato.
     * @throws AuthenticationException     Se troppi tentativi falliti (lockout).
     * @throws DatabaseException           Se la query DB fallisce.
     */
    void login(std::string_view email, std::string_view plainPassword);

    /**
     * @brief Termina la sessione dell'utente corrente.
     *
     * Azzera la UserSession in memoria, resetta il contatore tentativi
     * e scrive l'evento nel log di audit.
     * Se non c'è una sessione attiva la chiamata è no-op (idempotente).
     */
    void logout() noexcept;

    // =========================================================================
    // SEZIONE 3.3 — Stato sessione e utente corrente
    // =========================================================================

    /**
     * @brief Verifica se c'è una sessione attiva e non scaduta.
     *
     * Controlla:
     *   — Presenza di una UserSession in memoria.
     *   — Timeout: se l'ultima attività supera SESSION_TIMEOUT_MINUTES,
     *     la sessione è considerata scaduta e viene terminata automaticamente.
     *
     * @return true se l'utente è autenticato e la sessione è valida.
     */
    [[nodiscard]] bool isAuthenticated() noexcept;

    /**
     * @brief Restituisce la sessione dell'utente corrente se attiva.
     *
     * @return std::optional<UserSession> con valore se autenticato,
     *         std::nullopt se non c'è sessione attiva.
     */
    [[nodiscard]] std::optional<UserSession> currentUser() const noexcept;

    /**
     * @brief Restituisce la sessione corrente, lanciando se non autenticato.
     *
     * Convenience method per i Service che presuppongono autenticazione:
     * evita il boilerplate di controllare l'optional a ogni chiamata.
     *
     * @return Riferimento const alla UserSession attiva.
     *
     * @throws SessionExpiredException  Se non c'è sessione attiva o è scaduta.
     */
    [[nodiscard]] const UserSession& requireCurrentUser() const;

    /**
     * @brief Alias di requireCurrentUser(), usato dai Controller per accesso
     *        diretto ai campi della sessione attiva (es. session.id).
     *
     * AGGIUNTA: tutti e 5 i Controller chiamano
     * `SessionManager::instance().currentSession()` aspettandosi lo stesso
     * comportamento di requireCurrentUser() (riferimento diretto, non
     * optional). Alcuni commenti nei Controller affermavano che questo
     * metodo lanciasse std::logic_error: scelta deliberatamente NON
     * replicata qui, perché romperebbe l'uniformità della gerarchia
     * AppException (i Controller catturano AppException/SessionExpiredException
     * per mostrare un messaggio localizzato in UI — un std::logic_error
     * grezzo non avrebbe userMessage() e verrebbe trattato come bug interno
     * anziché come normale richiesta di login).
     *
     * @return Riferimento const alla UserSession attiva.
     * @throws SessionExpiredException  Se non c'è sessione attiva o è scaduta.
     */
    [[nodiscard]] const UserSession& currentSession() const { return requireCurrentUser(); }

    /**
     * @brief Aggiorna il timestamp di ultima attività (keep-alive).
     *
     * Chiamato dai Controller ogni volta che l'utente esegue un'operazione,
     * per prevenire il timeout di sessione durante uso attivo.
     * No-op se non c'è sessione attiva.
     */
    void touchActivity() noexcept;

    // =========================================================================
    // SEZIONE 3.4 — Controllo permessi (RBAC)
    // =========================================================================

    /**
     * @brief Verifica che l'utente corrente abbia il ruolo richiesto.
     *
     * Da chiamare all'inizio dei metodi di Service che richiedono un ruolo
     * specifico, prima di qualsiasi operazione sul DB.
     *
     * @param required  Ruolo richiesto per l'operazione.
     *
     * @throws SessionExpiredException  Se non c'è sessione attiva.
     * @throws UnauthorizedException    Se il ruolo corrente non corrisponde.
     */
    void requireRole(UserRole required) const;

    /**
     * @brief Verifica che l'utente corrente abbia uno dei ruoli indicati.
     *
     * Variante multi-ruolo per operazioni condivise tra profili diversi
     * (es. sia Trainer che Nutrizionista possono leggere i progressi del cliente).
     *
     * @param roles  Initializer list dei ruoli accettati.
     *
     * @throws SessionExpiredException  Se non c'è sessione attiva.
     * @throws UnauthorizedException    Se il ruolo corrente non è nella lista.
     */
    void requireAnyRole(std::initializer_list<UserRole> roles) const;

    /**
     * @brief Verifica che l'utente corrente sia il proprietario della risorsa
     *        o abbia un ruolo privilegiato (Trainer / Nutrizionista).
     *
     * Pattern comune: un Cliente può accedere solo alle proprie risorse,
     * mentre Trainer e Nutrizionista possono accedere alle risorse dei
     * propri clienti assegnati.
     *
     * @param resourceOwnerId  ID utente proprietario della risorsa.
     *
     * @throws SessionExpiredException  Se non c'è sessione attiva.
     * @throws UnauthorizedException    Se l'utente non è il proprietario
     *                                  né ha un ruolo privilegiato.
     */
    void requireOwnerOrPrivileged(int resourceOwnerId) const;

    // =========================================================================
    // SEZIONE 3.5 — Configurazione
    // =========================================================================

    /**
     * @brief Imposta il timeout di sessione in minuti.
     *
     * Default: SESSION_TIMEOUT_MINUTES (30 minuti).
     * Un valore di 0 disabilita il timeout (solo per sviluppo/debug).
     *
     * @param minutes  Minuti di inattività prima della scadenza automatica.
     */
    void setSessionTimeout(int minutes) noexcept;

    /**
     * @brief Restituisce il numero di tentativi di login falliti consecutivi.
     *        Utile per mostrare un avviso progressivo nell'UI.
     */
    [[nodiscard]] int failedAttempts() const noexcept;

    /**
     * @brief Converte una stringa ruolo (dal DB) in enum UserRole.
     *
     * Esposto pubblicamente per uso nei DAO che leggono la colonna 'ruolo'.
     *
     * @param roleStr  Valore stringa: "cliente", "trainer", "nutrizionista".
     * @return UserRole corrispondente, UserRole::Unknown se non riconosciuto.
     */
    [[nodiscard]] static UserRole parseRole(std::string_view roleStr) noexcept;

    /**
     * @brief Converte un UserRole in stringa (per log e UI).
     *
     * @param role  Ruolo da convertire.
     * @return Stringa leggibile: "Cliente", "Trainer", "Nutrizionista", "Sconosciuto".
     */
    [[nodiscard]] static std::string_view roleToString(UserRole role) noexcept;

private:
    // =========================================================================
    // Costruttore / Distruttore privati (Singleton)
    // =========================================================================
    SessionManager()  = default;
    ~SessionManager() = default;

    // =========================================================================
    // SEZIONE 3.6 — Costanti di configurazione
    // =========================================================================

    /// Minuti di inattività prima della scadenza automatica della sessione.
    static constexpr int SESSION_TIMEOUT_MINUTES = 30;

    /// Numero massimo di tentativi falliti prima del lockout temporaneo.
    static constexpr int MAX_FAILED_ATTEMPTS = 5;

    /// Durata del lockout in secondi dopo MAX_FAILED_ATTEMPTS fallimenti.
    static constexpr int LOCKOUT_DURATION_SECONDS = 300; // 5 minuti

    // =========================================================================
    // SEZIONE 3.7 — Metodi privati di supporto
    // =========================================================================

    /**
     * @brief Controlla se il lockout è attivo e lancia se necessario.
     *
     * @throws AuthenticationException  Se troppi tentativi falliti e lockout non scaduto.
     */
    void checkLockout() const;

    /**
     * @brief Registra un tentativo fallito e imposta il lockout se necessario.
     */
    void recordFailedAttempt() noexcept;

    /**
     * @brief Resetta il contatore tentativi falliti dopo un login riuscito.
     */
    void resetFailedAttempts() noexcept;

    /**
     * @brief Costruisce una UserSession dai campi di una Row del DB.
     *
     * @param row  Riga della query SELECT su 'utenti'.
     * @return UserSession popolata.
     *
     * @throws std::runtime_error  Se campi obbligatori sono mancanti o malformati.
     */
    [[nodiscard]] UserSession buildSession(const Row& row) const;

    /**
     * @brief Aggiorna last_login nel DB per l'utente specificato.
     *
     * Chiamato dopo un login riuscito. Errori non bloccanti: loggati ma
     * non rilanciano (il login è già avvenuto con successo).
     *
     * @param userId  ID utente da aggiornare.
     */
    void updateLastLogin(int userId) noexcept;

    /**
     * @brief Effettua il rehash della password e aggiorna il DB silenziosamente.
     *
     * Chiamato dopo un login riuscito se PasswordHasher::needsRehash() è true.
     * Errori non bloccanti: loggati ma non rilanciano.
     *
     * @param userId        ID utente.
     * @param plainPassword Password in chiaro appena verificata.
     */
    void rehashPasswordIfNeeded(int              userId,
                                std::string_view plainPassword) noexcept;

    // =========================================================================
    // SEZIONE 3.8 — Attributi privati
    // =========================================================================

    DatabaseManager*                        m_db{ nullptr };   ///< Dipendenza iniettata via init().
    std::optional<UserSession>              m_session;         ///< Sessione utente attiva (nullopt = nessuna).
    int                                     m_failedAttempts{ 0 }; ///< Contatore tentativi falliti.
    std::chrono::system_clock::time_point   m_lockoutUntil{};  ///< Scadenza lockout.
    int                                     m_timeoutMinutes{ SESSION_TIMEOUT_MINUTES }; ///< Timeout configurabile.
    bool                                    m_initialized{ false }; ///< true dopo init().
};

} // namespace pforce
