// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/AuthController.cpp
//  Ruolo    : Implementazione del Controller MVC per autenticazione.
//             Orchestrazione di Validator → DatabaseManager → PasswordHasher
//             → SessionManager in sequenza difensiva (defense-in-depth).
//
//  Architettura : MVC — Controller Layer (controllers/)
//  Standard     : C++17
//  Dipendenze   : AuthController.h + dipendenze transitive dei service/utils
//
//  Flusso registra() in dettaglio:
//
//    validaInputRegistrazione()
//         │
//         ▼ Validator (livello 1: formato)
//    verificaUnicita()
//         │
//         ▼ DatabaseManager EXISTS (livello 2: dominio)
//    PasswordHasher::hash()
//         │
//         ▼ PBKDF2-HMAC-SHA256 (livello 3: crittografia)
//    DatabaseManager::withTransaction()
//         │
//         ├── inserisciUtente()       → INSERT INTO utenti
//         └── inserisciProfiloRuolo() → INSERT INTO profili_*
//
//  Flusso login() in dettaglio:
//    SessionManager::login()   (delega con logging Controller aggiuntivo)
//
//  Flusso logout() in dettaglio:
//    SessionManager::logout()  (delega con logging Controller aggiuntivo)
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "AuthController.h"

#include <openssl/rand.h> // RAND_bytes — generazione token di reset password

#include <algorithm>   // std::transform (normalizzazione lowercase)
#include <cctype>      // std::tolower
#include <stdexcept>   // std::logic_error

namespace pforce {

// =============================================================================
// SEZIONE 0 — COSTANTI LOCALI (anonymous namespace)
//
// Le query SQL e i nomi dei ruoli sono definiti qui come constexpr string_view
// per evitare magic string sparse nell'implementazione, consentendo modifiche
// centrali in caso di refactoring dello schema.
// =============================================================================

namespace {

// Contesto di logging: identifica il componente mittente in tutti i log.
constexpr std::string_view CTX = "AuthController";

// --------------------------------------------------------------------------
// Query — unicità
// --------------------------------------------------------------------------

/// Verifica se un'email esiste già (case-insensitive).
constexpr std::string_view SQL_EXISTS_EMAIL =
    "SELECT 1 FROM utenti WHERE LOWER(email) = LOWER(?) LIMIT 1";

/// Verifica se uno username esiste già (case-insensitive).
constexpr std::string_view SQL_EXISTS_USERNAME =
    "SELECT 1 FROM utenti WHERE LOWER(username) = LOWER(?) LIMIT 1";

// --------------------------------------------------------------------------
// Query — inserimento utente principale
// --------------------------------------------------------------------------

/// INSERT nella tabella utenti con tutti i campi obbligatori.
/// I valori opzionali (telefono, data_nascita, avatar_url) sono NULL di default.
constexpr std::string_view SQL_INSERT_UTENTE =
    "INSERT INTO utenti (email, username, nome, cognome, ruolo, password_hash, attivo) "
    "VALUES (LOWER(?), ?, ?, ?, ?, ?, 1)";

// --------------------------------------------------------------------------
// Query — inserimento profili specifici per ruolo
// --------------------------------------------------------------------------

/// Profilo cliente: record iniziale vuoto, dati biometrici aggiornati poi dal cliente.
constexpr std::string_view SQL_INSERT_PROFILO_CLIENTE =
    "INSERT INTO profili_cliente (id_utente) VALUES (?)";

/// Profilo professionista: record iniziale con specializzazione vuota.
/// Trainer e Nutrizionista condividono questa tabella (STI applicata su utenti).
constexpr std::string_view SQL_INSERT_PROFILO_PROFESSIONISTA =
    "INSERT INTO profili_professionista (id_utente, specializzazione) VALUES (?, '')";

// --------------------------------------------------------------------------
// Ruoli ammessi in registrazione (whitelist)
// --------------------------------------------------------------------------

constexpr std::string_view RUOLO_CLIENTE        = "cliente";
constexpr std::string_view RUOLO_TRAINER        = "trainer";
constexpr std::string_view RUOLO_NUTRIZIONISTA  = "nutrizionista";

// --------------------------------------------------------------------------
// Query — recupero password ("password dimenticata")
// --------------------------------------------------------------------------

/// Utente attivo per email (case-insensitive) — solo id, per il flusso di reset.
constexpr std::string_view SQL_UTENTE_ATTIVO_BY_EMAIL =
    "SELECT id FROM utenti WHERE LOWER(email) = LOWER(?) AND attivo = 1 LIMIT 1";

/// Invalida i token non ancora usati di un utente (una richiesta di reset
/// alla volta "attiva": evita più link validi in parallelo).
constexpr std::string_view SQL_INVALIDATE_OLD_TOKENS =
    "UPDATE password_reset_tokens SET utilizzato = 1 "
    "WHERE id_utente = ? AND utilizzato = 0";

/// Nuovo token con scadenza fissa a 30 minuti dalla creazione.
constexpr std::string_view SQL_INSERT_RESET_TOKEN =
    "INSERT INTO password_reset_tokens (id_utente, token, data_scadenza) "
    "VALUES (?, ?, datetime('now', '+30 minutes'))";

/// Lookup del token per la conferma del reset.
constexpr std::string_view SQL_SELECT_RESET_TOKEN =
    "SELECT id_utente, data_scadenza, utilizzato "
    "FROM password_reset_tokens WHERE token = ? LIMIT 1";

/// Verifica scadenza confrontando lato SQLite (evita drift di fuso orario
/// tra il clock del processo e quello usato da datetime('now') nel DB).
constexpr std::string_view SQL_TOKEN_SCADUTO =
    "SELECT 1 FROM password_reset_tokens "
    "WHERE token = ? AND data_scadenza < datetime('now')";

constexpr std::string_view SQL_MARK_TOKEN_USED =
    "UPDATE password_reset_tokens SET utilizzato = 1 WHERE token = ?";

constexpr std::string_view SQL_UPDATE_PASSWORD_HASH =
    "UPDATE utenti SET password_hash = ? WHERE id = ?";

/// Usata da cambiaPassword() (utente già autenticato) per verificare la
/// password attuale prima di sostituirla — a differenza del flusso di
/// reset via token, qui non c'è nessun token: la prova di identità è la
/// password corrente stessa.
constexpr std::string_view SQL_SELECT_PASSWORD_HASH_BY_ID =
    "SELECT password_hash FROM utenti WHERE id = ? LIMIT 1";

// --------------------------------------------------------------------------
// Helper: normalizzazione lowercase di una stringa
// --------------------------------------------------------------------------

[[nodiscard]] std::string toLower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return out;
}

} // namespace anonimo


// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

AuthController::AuthController(DatabaseManager& db)
    : m_db(db)
{
    PFORCE_LOG_INFO(CTX, "AuthController istanziato");
}


// =============================================================================
// SEZIONE 2 — REGISTRAZIONE
//
// Entry point pubblico: orchestra i quattro livelli del flusso di registrazione.
// L'intera persistenza è racchiusa in una transazione DB per garantire
// che utente e profilo vengano inseriti atomicamente.
// =============================================================================

void AuthController::registra(const RegistrazioneInput& input)
{
    PFORCE_LOG_INFO(CTX, "Richiesta registrazione",
                    "email=" + input.email + " ruolo=" + input.ruolo);

    // -------------------------------------------------------------------------
    // 2a. Livello 1 — Validazione formato (Validator, nessuna query DB)
    // -------------------------------------------------------------------------
    validaInputRegistrazione(input);

    // -------------------------------------------------------------------------
    // 2b. Livello 2 — Unicità email e username (due query EXISTS separate)
    // -------------------------------------------------------------------------
    verificaUnicita(input.email, input.username);

    // -------------------------------------------------------------------------
    // 2c. Livello 3 — Hashing password (PBKDF2-HMAC-SHA256 via PasswordHasher)
    //
    // PasswordHasher::hash() genera un salt casuale via RAND_bytes (OpenSSL),
    // esegue PBKDF2 con 600.000 iterazioni e restituisce un HashResult che
    // serialize() converte in stringa memorizzabile nel DB nel formato:
    //   "PBKDF2$SHA256$600000$<base64_salt>$<base64_hash>"
    // -------------------------------------------------------------------------
    const std::string passwordHash =
        PasswordHasher::hash(input.password).serialize();

    // -------------------------------------------------------------------------
    // 2d. Livello 4 — Persistenza atomica in transazione
    //
    // withTransaction() esegue BEGIN → lambda → COMMIT.
    // In caso di eccezione dentro la lambda, esegue ROLLBACK e rilancia.
    // Garantisce: o l'utente esiste con il suo profilo, o non esiste affatto.
    // -------------------------------------------------------------------------
    int64_t nuovoId = 0;

    m_db.withTransaction([&]() {
        nuovoId = inserisciUtente(input, passwordHash);
        inserisciProfiloRuolo(nuovoId, toLower(input.ruolo));
    });

    PFORCE_LOG_INFO(CTX, "Registrazione completata",
                    "user_id=" + std::to_string(nuovoId) +
                    " email=" + input.email +
                    " ruolo=" + toLower(input.ruolo));
}


// =============================================================================
// SEZIONE 3 — LOGIN
//
// La logica di autenticazione completa (validazione, lockout, verify,
// rehash, update last_login, audit) è implementata nel SessionManager.
// AuthController aggiunge solo il livello di logging Controller per
// tracciare l'entry-point GUI e mantiene il single point of control
// sul flusso d'uso da parte della View.
// =============================================================================

void AuthController::login(std::string_view email, std::string_view plainPassword)
{
    PFORCE_LOG_INFO(CTX, "Richiesta login", "email=" + std::string(email));

    // SessionManager::login() lancia AppException in caso di errore.
    // La View cattura l'eccezione e mostra ex.userMessage() all'utente.
    SessionManager::instance().login(email, plainPassword);

    // Raggiunto solo se il login è andato a buon fine.
    const auto& session = SessionManager::instance().currentSession();
    PFORCE_LOG_INFO(CTX, "Login riuscito — sessione aperta",
                    "user_id=" + std::to_string(session.id) +
                    " ruolo=" + session.username);
}


// =============================================================================
// SEZIONE 4 — LOGOUT
//
// Delega a SessionManager::logout() (idempotente).
// noexcept: il logout non deve mai bloccare la chiusura dell'applicazione.
// =============================================================================

void AuthController::logout() noexcept
{
    // Recuperiamo l'ID prima del logout per il log (dopo la sessione è vuota).
    std::string userInfo = "nessuna sessione attiva";
    if (SessionManager::instance().isAuthenticated()) {
        try {
            const auto& session = SessionManager::instance().currentSession();
            userInfo = "user_id=" + std::to_string(session.id);
        } catch (...) { /* non bloccante */ }
    }

    SessionManager::instance().logout();
    PFORCE_LOG_INFO(CTX, "Logout eseguito", userInfo);
}


// =============================================================================
// SEZIONE 4b — RECUPERO PASSWORD ("password dimenticata")
//
// Vedi il commento in AuthController.h (Sezione 2.4b) per il razionale
// completo del flusso simulato (nessun server SMTP disponibile).
// =============================================================================

std::optional<std::string> AuthController::richiediResetPassword(std::string_view email)
{
    PFORCE_LOG_INFO(CTX, "Richiesta reset password", "email=" + std::string(email));

    const Row row = m_db.queryOne(std::string(SQL_UTENTE_ATTIVO_BY_EMAIL), { std::string(email) });

    if (row.empty()) {
        // Nessuna eccezione: non vogliamo rivelare al chiamante se l'email
        // è registrata o meno (mitigazione user enumeration). L'endpoint
        // HTTP risponde comunque con esito "generico" in entrambi i casi.
        PFORCE_LOG_INFO(CTX, "Reset password — email non registrata o account disattivato",
                        "email=" + std::string(email));
        return std::nullopt;
    }

    const std::string idUtente = row.at("id");

    // Invalida eventuali token precedenti ancora validi per questo utente,
    // così resta al più un link di reset attivo alla volta.
    m_db.execute(std::string(SQL_INVALIDATE_OLD_TOKENS), { idUtente });

    const std::string token = generateResetToken();
    m_db.insert(std::string(SQL_INSERT_RESET_TOKEN), { idUtente, token });

    // "Invio email" simulato: il token viene restituito al chiamante HTTP,
    // che lo mostra a video al posto di una vera email (nessun server SMTP
    // configurato in questo progetto universitario). Stessa logica
    // applicativa di un flusso email reale (token con scadenza, monouso),
    // solo senza il layer di invio.
    PFORCE_LOG_INFO(CTX, "Token di reset generato — invio email simulato",
                    "user_id=" + idUtente + " token=" + token);

    return token;
}

void AuthController::confermaResetPassword(const ConfermaResetPasswordInput& input)
{
    PFORCE_LOG_INFO(CTX, "Richiesta conferma reset password",
                    "token=" + input.token.substr(0, 8) + "…"); // solo prefisso nel log

    // -------------------------------------------------------------------------
    // 4b.1 — Validazione formato nuova password (stessa policy della registrazione)
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validatePassword(input.nuovaPassword); !res) {
        throw makeValidationException(
            ValidationErrorCode::WeakPassword,
            res.error,
            "nuovaPassword",
            std::string(CTX) + "::confermaResetPassword");
    }

    if (const auto res = Validator::validatePasswordMatch(
            input.nuovaPassword, input.confermaPassword); !res) {
        throw makeValidationException(
            ValidationErrorCode::PasswordMismatch,
            res.error,
            "confermaPassword",
            std::string(CTX) + "::confermaResetPassword");
    }

    // -------------------------------------------------------------------------
    // 4b.2 — Validazione del token: esiste, non ancora usato, non scaduto
    // -------------------------------------------------------------------------
    const Row row = m_db.queryOne(std::string(SQL_SELECT_RESET_TOKEN), { input.token });

    if (row.empty()) {
        throw EntityNotFoundException(
            "Il link di reset non è valido. Richiedine uno nuovo dalla pagina di recupero password.",
            "token non trovato",
            std::string(CTX) + "::confermaResetPassword");
    }

    if (row.at("utilizzato") == "1") {
        throw BusinessRuleException(
            "Questo link di reset è già stato utilizzato. Richiedine uno nuovo se necessario.",
            "TOKEN_GIA_UTILIZZATO",
            std::string(CTX) + "::confermaResetPassword");
    }

    if (m_db.exists(std::string(SQL_TOKEN_SCADUTO), { input.token })) {
        throw BusinessRuleException(
            "Il link di reset è scaduto (validità: 30 minuti). Richiedine uno nuovo.",
            "TOKEN_SCADUTO",
            std::string(CTX) + "::confermaResetPassword");
    }

    // -------------------------------------------------------------------------
    // 4b.3 — Hashing della nuova password (stesso algoritmo della registrazione)
    // -------------------------------------------------------------------------
    const std::string nuovoHash = PasswordHasher::hash(input.nuovaPassword).serialize();
    const std::string idUtente  = row.at("id_utente");

    // -------------------------------------------------------------------------
    // 4b.4 — Persistenza atomica: aggiorna la password e marca il token usato
    // -------------------------------------------------------------------------
    m_db.withTransaction([&]() {
        m_db.execute(std::string(SQL_UPDATE_PASSWORD_HASH), { nuovoHash, idUtente });
        m_db.execute(std::string(SQL_MARK_TOKEN_USED), { input.token });
    });

    PFORCE_LOG_INFO(CTX, "Password reimpostata con successo tramite token di reset",
                    "user_id=" + idUtente);
}


// =============================================================================
// SEZIONE 4c — CAMBIO PASSWORD (utente autenticato)
// =============================================================================

void AuthController::cambiaPassword(const CambiaPasswordInput& input)
{
    // -------------------------------------------------------------------------
    // 4c.1 — Richiede una sessione attiva (niente token qui: la prova di
    // identità è la password attuale stessa, verificata al punto 4c.3).
    // -------------------------------------------------------------------------
    if (!SessionManager::instance().isAuthenticated()) {
        throw makeAuthenticationException(
            "Devi effettuare l'accesso per cambiare la password.",
            std::string(CTX) + "::cambiaPassword");
    }
    const auto& session   = SessionManager::instance().currentSession();
    const std::string idUtente = std::to_string(session.id);

    // -------------------------------------------------------------------------
    // 4c.2 — Validazione formato nuova password (stessa policy della
    // registrazione) e corrispondenza con la conferma.
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validatePassword(input.nuovaPassword); !res) {
        throw makeValidationException(
            ValidationErrorCode::WeakPassword,
            res.error,
            "nuovaPassword",
            std::string(CTX) + "::cambiaPassword");
    }

    if (const auto res = Validator::validatePasswordMatch(
            input.nuovaPassword, input.confermaPassword); !res) {
        throw makeValidationException(
            ValidationErrorCode::PasswordMismatch,
            res.error,
            "confermaPassword",
            std::string(CTX) + "::cambiaPassword");
    }

    // -------------------------------------------------------------------------
    // 4c.3 — Verifica la password attuale contro l'hash memorizzato.
    // -------------------------------------------------------------------------
    const Row row = m_db.queryOne(std::string(SQL_SELECT_PASSWORD_HASH_BY_ID), { idUtente });
    if (row.empty()) {
        // Non dovrebbe accadere (l'utente in sessione esiste per definizione),
        // ma per difesa in profondità evitiamo un dereference su riga vuota.
        throw makeAuthenticationException(
            "Sessione non valida. Effettua nuovamente l'accesso.",
            std::string(CTX) + "::cambiaPassword");
    }
    const std::string hashAttuale = row.at("password_hash");

    if (!PasswordHasher::verify(input.passwordAttuale, hashAttuale)) {
        throw BusinessRuleException(
            "La password attuale inserita non è corretta.",
            "PASSWORD_ATTUALE_ERRATA",
            std::string(CTX) + "::cambiaPassword");
    }

    // -------------------------------------------------------------------------
    // 4c.4 — La nuova password deve differire da quella attuale.
    // -------------------------------------------------------------------------
    if (PasswordHasher::verify(input.nuovaPassword, hashAttuale)) {
        throw BusinessRuleException(
            "La nuova password deve essere diversa da quella attuale.",
            "PASSWORD_INVARIATA",
            std::string(CTX) + "::cambiaPassword");
    }

    // -------------------------------------------------------------------------
    // 4c.5 — Hashing e persistenza (stesso algoritmo di registra()/
    // confermaResetPassword()).
    // -------------------------------------------------------------------------
    const std::string nuovoHash = PasswordHasher::hash(input.nuovaPassword).serialize();
    m_db.execute(std::string(SQL_UPDATE_PASSWORD_HASH), { nuovoHash, idUtente });

    PFORCE_LOG_INFO(CTX, "Password cambiata dall'utente autenticato", "user_id=" + idUtente);
}


// =============================================================================
// SEZIONE 5 — QUERY DI STATO SESSIONE
// =============================================================================

bool AuthController::isAuthenticated() const noexcept
{
    return SessionManager::instance().isAuthenticated();
}

const UserSession& AuthController::sessioneCorrente() const
{
    // currentSession() lancia std::logic_error se nessuna sessione è attiva.
    // La View deve chiamare isAuthenticated() prima di usare questo metodo.
    return SessionManager::instance().currentSession();
}


// =============================================================================
// SEZIONE 6 — VALIDAZIONE INPUT REGISTRAZIONE (privato)
//
// Raccoglie tutte le validazioni di formato in un unico metodo.
// Lancia FieldValidationException al primo campo non valido con il nome
// del campo come contesto (utile per evidenziare il campo nel form).
// =============================================================================

void AuthController::validaInputRegistrazione(const RegistrazioneInput& input) const
{
    // -------------------------------------------------------------------------
    // 6a. Email
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validateEmail(input.email); !res) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            res.error,
            "email",
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 6b. Password
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validatePassword(input.password); !res) {
        throw makeValidationException(
            ValidationErrorCode::WeakPassword,
            res.error,
            "password",
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 6c. Conferma password
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validatePasswordMatch(
            input.password, input.confermaPassword); !res) {
        throw makeValidationException(
            ValidationErrorCode::PasswordMismatch,
            res.error,
            "confermaPassword",
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 6d. Username
    // -------------------------------------------------------------------------
    if (const auto res = Validator::validateUsername(input.username); !res) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            res.error,
            "username",
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 6e. Nome (non vuoto, max 100 caratteri)
    // -------------------------------------------------------------------------
    const std::string nome = input.nome;
    if (nome.empty() || nome.size() > 100) {
        throw makeValidationException(
            ValidationErrorCode::EmptyField,
            nome.empty()
                ? "Il nome non può essere vuoto."
                : "Il nome non può superare 100 caratteri.",
            "nome",
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 6f. Cognome (non vuoto, max 100 caratteri)
    // -------------------------------------------------------------------------
    const std::string cognome = input.cognome;
    if (cognome.empty() || cognome.size() > 100) {
        throw makeValidationException(
            ValidationErrorCode::EmptyField,
            cognome.empty()
                ? "Il cognome non può essere vuoto."
                : "Il cognome non può superare 100 caratteri.",
            "cognome",
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 6g. Ruolo — whitelist esplicita
    //
    // Il ruolo è normalizzato in lowercase prima del confronto.
    // Questo evita che "Cliente" o "CLIENTE" vengano rifiutati per
    // differenze di casing nel form HTML.
    // -------------------------------------------------------------------------
    const std::string ruoloNorm = toLower(input.ruolo);
    if (ruoloNorm != RUOLO_CLIENTE &&
        ruoloNorm != RUOLO_TRAINER &&
        ruoloNorm != RUOLO_NUTRIZIONISTA)
    {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            "Il ruolo selezionato non è valido. "
            "Valori ammessi: cliente, trainer, nutrizionista.",
            "ruolo",
            std::string(CTX) + "::registra");
    }
}


// =============================================================================
// SEZIONE 7 — VERIFICA UNICITÀ (privato)
//
// Due EXISTS query separate per messaggi d'errore distinti.
// Case-insensitive: LOWER(email) = LOWER(?) per uniformità con il login.
// =============================================================================

void AuthController::verificaUnicita(std::string_view email,
                                      std::string_view username) const
{
    // -------------------------------------------------------------------------
    // 7a. Email — unicità
    // -------------------------------------------------------------------------
    if (m_db.exists(std::string(SQL_EXISTS_EMAIL), { std::string(email) })) {
        // DuplicateEntryException: codice HTTP-409 semantico per la View.
        throw DuplicateEntryException(
            "L'indirizzo email è già registrato nel sistema. "
            "Accedi con le tue credenziali o utilizza 'Password dimenticata'.",
            "email=" + std::string(email),
            std::string(CTX) + "::registra");
    }

    // -------------------------------------------------------------------------
    // 7b. Username — unicità
    // -------------------------------------------------------------------------
    if (m_db.exists(std::string(SQL_EXISTS_USERNAME), { std::string(username) })) {
        throw DuplicateEntryException(
            "Lo username scelto è già in uso. Prova con un altro username.",
            "username=" + std::string(username),
            std::string(CTX) + "::registra");
    }
}


// =============================================================================
// SEZIONE 8 — INSERIMENTO UTENTE (privato)
//
// Esegue l'INSERT nella tabella principale 'utenti'.
// Chiamato all'interno della transazione avviata da registra().
// Restituisce il rowid dell'utente creato per l'INSERT del profilo.
// =============================================================================

int64_t AuthController::inserisciUtente(const RegistrazioneInput& input,
                                         const std::string&        passwordHash)
{
    // La email viene memorizzata in lowercase (LOWER(?) nell'INSERT SQL)
    // per coerenza con le query di login (LOWER(email) = LOWER(?)).
    const int64_t newId = m_db.insert(
        std::string(SQL_INSERT_UTENTE),
        {
            input.email,            // LOWER(?) applicato dalla query
            input.username,
            input.nome,
            input.cognome,
            toLower(input.ruolo),   // normalizzato — es. "cliente"
            passwordHash            // "PBKDF2$SHA256$600000$<salt>$<hash>"
        }
    );

    if (newId <= 0) {
        // Questo non dovrebbe accadere: insert() lancia su errore SQLite.
        // Difesa extra contro comportamenti inattesi del driver.
        throw DatabaseQueryException(
            "Inserimento utente fallito: rowid non valido.",
            "rowid=" + std::to_string(newId));
    }

    return newId;
}


// =============================================================================
// SEZIONE 9 — INSERIMENTO PROFILO PER RUOLO (privato)
//
// Single Table Inheritance (STI) sul campo 'ruolo' della tabella utenti:
//   — "cliente"       → profili_cliente        (dati biometrici)
//   — "trainer"       → profili_professionista (specializzazione, tariffa)
//   — "nutrizionista" → profili_professionista (specializzazione, tariffa)
//
// Il record viene inserito con valori iniziali vuoti/default.
// L'utente completerà il profilo nel primo accesso alla dashboard.
// =============================================================================

void AuthController::inserisciProfiloRuolo(int64_t            userId,
                                            const std::string& ruolo)
{
    const std::string idStr = std::to_string(userId);

    if (ruolo == RUOLO_CLIENTE) {
        m_db.execute(std::string(SQL_INSERT_PROFILO_CLIENTE), { idStr });
        PFORCE_LOG_INFO(CTX, "Profilo cliente creato", "user_id=" + idStr);

    } else if (ruolo == RUOLO_TRAINER || ruolo == RUOLO_NUTRIZIONISTA) {
        m_db.execute(std::string(SQL_INSERT_PROFILO_PROFESSIONISTA), { idStr });
        PFORCE_LOG_INFO(CTX, "Profilo professionista creato",
                        "user_id=" + idStr + " ruolo=" + ruolo);

    } else {
        // Difesa contro ruoli non gestiti passati alle query: non dovrebbe
        // mai accadere perché validaInputRegistrazione() ha già filtrato.
        throw std::logic_error(
            "AuthController::inserisciProfiloRuolo — ruolo non gestito: " + ruolo);
    }
}


// =============================================================================
// SEZIONE 10 — GENERAZIONE TOKEN DI RESET (privato)
//
// 32 byte casuali crittograficamente sicuri (RAND_bytes, stessa fonte di
// entropia usata da PasswordHasher::generateSalt()) codificati in 64
// caratteri esadecimali — coerente col CHECK (LENGTH(token) = 64) dello
// schema (database/pforce_schema_v2.sql).
// =============================================================================

std::string AuthController::generateResetToken()
{
    constexpr int TOKEN_BYTES = 32;
    unsigned char buf[TOKEN_BYTES];

    if (RAND_bytes(buf, TOKEN_BYTES) != 1) {
        throw std::runtime_error(
            "AuthController::generateResetToken — RAND_bytes fallito (entropia OpenSSL non disponibile).");
    }

    static constexpr char HEX_DIGITS[] = "0123456789abcdef";
    std::string token;
    token.reserve(TOKEN_BYTES * 2);
    for (unsigned char byte : buf) {
        token.push_back(HEX_DIGITS[byte >> 4]);
        token.push_back(HEX_DIGITS[byte & 0x0F]);
    }
    return token;
}

} // namespace pforce
