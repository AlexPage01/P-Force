// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/AuthController.h
//  Ruolo    : Controller MVC per tutte le operazioni di autenticazione.
//             Espone tre metodi pubblici (registra, login, logout) che
//             orchestrano Validator → DatabaseManager → SessionManager
//             seguendo il flusso MVC unidirezionale:
//
//               View (GUI/JS)
//                    │  chiama
//                    ▼
//               AuthController          ← questo file
//                    │  usa
//                    ├── Validator        (validazione input, livello 1)
//                    ├── DatabaseManager  (persistenza, livello 2)
//                    ├── PasswordHasher   (crittografia password)
//                    └── SessionManager   (stato sessione, livello 3)
//
//  Architettura : MVC — Controller Layer (controllers/)
//  Standard     : C++17
//  Dipendenze   : DatabaseManager.h, SessionManager.h, PasswordHasher.h,
//                 Validator.h, AppException.h, Logger.h
//                 <string>, <string_view>
//
//  Responsabilità (SRP):
//    AuthController conosce SOLO il protocollo di autenticazione.
//    Non gestisce sessioni (SessionManager), non esegue query (DatabaseManager),
//    non calcola hash (PasswordHasher): li orchestra soltanto.
//
//  Struttura dati di registrazione:
//    Il DTO RegistrazioneInput raccoglie tutti i campi del form di registrazione
//    in un'unica struttura, evitando function signature con 7+ parametri e
//    rendendo l'interfaccia stabile all'aggiunta di nuovi campi.
//
//  Gestione errori:
//    Tutti i metodi pubblici possono lanciare eccezioni derivate da AppException.
//    La View deve wrappare ogni chiamata in try/catch e mostrare ex.userMessage()
//    nella UI e loggare ex.detail() per diagnostica.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include "../database/DatabaseManager.h"
#include "../services/SessionManager.h"
#include "../utils/AppException.h"
#include "../utils/Logger.h"
#include "../utils/PasswordHasher.h"
#include "../utils/Validator.h"

#include <optional>
#include <string>
#include <string_view>

namespace pforce {

// =============================================================================
// SEZIONE 1 — DTO: RegistrazioneInput
//
// Data Transfer Object per il form di registrazione.
// Raccoglie i dati grezzi dalla View prima che vengano validati e persistiti.
//
// Design rationale:
//   — Evita function signature sovraccariche (principio "Introduce Parameter Object").
//   — Disaccoppia la firma del metodo registra() dall'evoluzione del form:
//     aggiungere "telefono" o "data_nascita" non cambia la firma pubblica.
//   — I campi sono std::string (non string_view) perché il DTO viene
//     tipicamente costruito dalla View e vive più a lungo della chiamata.
// =============================================================================

struct RegistrazioneInput {
    std::string email;            ///< Indirizzo email (univoco nel sistema).
    std::string username;         ///< Username (univoco, 3-30 caratteri).
    std::string nome;             ///< Nome proprio dell'utente.
    std::string cognome;          ///< Cognome dell'utente.
    std::string password;         ///< Password in chiaro (mai persistita).
    std::string confermaPassword; ///< Conferma password per verifica form.
    std::string ruolo;            ///< "cliente", "trainer", "nutrizionista".
};

// =============================================================================
// SEZIONE 1b — DTO: ConfermaResetPasswordInput
//
// AGGIUNTA: DTO per il secondo passo del flusso "password dimenticata"
// (il primo passo, la richiesta via email, prende solo una stringa email
// e non necessita di un DTO dedicato — vedi richiediResetPassword()).
// =============================================================================

struct ConfermaResetPasswordInput {
    std::string token;            ///< Token ricevuto via (finto) link di reset.
    std::string nuovaPassword;    ///< Nuova password in chiaro (mai persistita).
    std::string confermaPassword; ///< Conferma della nuova password.
};

// =============================================================================
// SEZIONE 1c — DTO: CambiaPasswordInput
//
// AGGIUNTA: la pagina Profilo (gui/dashboard-cliente.html) permette a un
// utente già autenticato di cambiare la propria password conoscendo quella
// attuale — un flusso diverso da richiediResetPassword()/confermaResetPassword()
// (pensati per l'utente sloggato che l'ha dimenticata: lì la prova di identità
// è il token via email simulata). Qui la prova di identità è la password
// attuale stessa, verificata con PasswordHasher::verify() prima di procedere.
// =============================================================================

struct CambiaPasswordInput {
    std::string passwordAttuale;  ///< Password corrente in chiaro (per verifica).
    std::string nuovaPassword;    ///< Nuova password in chiaro (mai persistita).
    std::string confermaPassword; ///< Conferma della nuova password.
};

// =============================================================================
// SEZIONE 2 — CLASSE AuthController
//
// Controller non-Singleton: la View ne istanzia uno per finestra/sessione
// di registrazione/login. Non mantiene stato proprio: tutta la persistenza
// dello stato autenticato è nel SessionManager Singleton.
//
// Flusso registra():
//   1. Validazione semantica di tutti i campi (Validator).
//   2. Verifica univocità email e username nel DB.
//   3. Hashing password (PasswordHasher::hash).
//   4. INSERT in utenti + INSERT nel profilo specifico del ruolo.
//      (atomicamente dentro una transazione DatabaseManager::withTransaction).
//   5. Login automatico post-registrazione (opzionale, vedi overload).
//
// Flusso login():
//   1. Delegato interamente a SessionManager::login() che già implementa
//      validazione, lockout, verify e audit trail.
//   2. AuthController aggiunge solo il livello di logging Controller.
//
// Flusso logout():
//   1. Delegato a SessionManager::logout().
//   2. AuthController notifica la View del cambiamento di stato.
// =============================================================================

class AuthController {
public:
    // =========================================================================
    // SEZIONE 2.1 — Costruttore
    // =========================================================================

    /**
     * @brief Costruisce il controller iniettando la dipendenza dal DB.
     *
     * Il DatabaseManager è passato per riferimento: AuthController non
     * possiede il DB (lifetime gestita dall'Application entry point).
     * SessionManager è acceduto come Singleton: non serve iniezione.
     *
     * @param db  DatabaseManager aperto e inizializzato.
     */
    explicit AuthController(DatabaseManager& db);

    // Non copiabile: il controller gestisce una risorsa condivisa (DB).
    AuthController(const AuthController&)            = delete;
    AuthController& operator=(const AuthController&) = delete;

    // Spostabile: consente move-semantics nei container della View.
    AuthController(AuthController&&)            = default;
    AuthController& operator=(AuthController&&) = default;

    ~AuthController() = default;

    // =========================================================================
    // SEZIONE 2.2 — Registrazione
    // =========================================================================

    /**
     * @brief Registra un nuovo utente nel sistema P-Force.
     *
     * Flusso completo (defense-in-depth):
     *
     *   [Livello 1 — Validator]
     *     • validateEmail(input.email)
     *     • validatePassword(input.password)
     *     • validatePasswordMatch(input.password, input.confermaPassword)
     *     • validateUsername(input.username)
     *     • Verifica nome e cognome non vuoti.
     *     • Verifica ruolo in whitelist {"cliente","trainer","nutrizionista"}.
     *
     *   [Livello 2 — DB: unicità]
     *     • EXISTS query su email (case-insensitive).
     *     • EXISTS query su username (case-insensitive).
     *
     *   [Livello 3 — Hashing]
     *     • PasswordHasher::hash(input.password) → HashResult serializzato.
     *
     *   [Livello 4 — Persistenza atomica in transazione]
     *     • INSERT INTO utenti (email, username, nome, cognome, ruolo, password_hash).
     *     • INSERT nel profilo specifico del ruolo:
     *         — profili_cliente  per ruolo = "cliente"
     *         — profili_professionista per "trainer" o "nutrizionista"
     *
     * @param input  DTO con tutti i dati del form di registrazione.
     *
     * @throws FieldValidationException      Se uno dei campi non supera la validazione.
     * @throws DuplicateEntryException       Se email o username già esistono nel DB.
     * @throws DatabaseException             Se la transazione DB fallisce.
     * @throws PasswordHashException         Se l'hashing fallisce (raro).
     */
    void registra(const RegistrazioneInput& input);

    // =========================================================================
    // SEZIONE 2.3 — Login
    // =========================================================================

    /**
     * @brief Autentica un utente tramite email e password.
     *
     * Delega l'intera logica a SessionManager::login() che implementa:
     *   — Validazione formato (Validator).
     *   — Lockout dopo troppi tentativi falliti.
     *   — Ricerca utente per email nel DB.
     *   — Verifica account attivo.
     *   — Verify hash (constant-time, PasswordHasher).
     *   — Rehash silenzioso se necessario.
     *   — Aggiornamento last_login.
     *   — Audit trail completo nel log.
     *
     * AuthController aggiunge un livello di logging a livello Controller
     * (contesto "AuthController::login") per tracciare l'entry-point GUI.
     *
     * @param email          Email dell'utente.
     * @param plainPassword  Password in chiaro.
     *
     * @throws FieldValidationException    Formato email/password non valido.
     * @throws InvalidCredentialsException Credenziali errate.
     * @throws AuthenticationException     Account disabilitato o lockout attivo.
     * @throws DatabaseException           Errore DB durante la query.
     */
    void login(std::string_view email, std::string_view plainPassword);

    // =========================================================================
    // SEZIONE 2.4 — Logout
    // =========================================================================

    /**
     * @brief Termina la sessione dell'utente corrente.
     *
     * Delega a SessionManager::logout() (idempotente: no-op se nessuna
     * sessione è attiva). Logga l'evento a livello Controller.
     *
     * Non lancia eccezioni: il logout deve sempre riuscire, anche se
     * la sessione era già terminata per timeout.
     */
    void logout() noexcept;

    // =========================================================================
    // SEZIONE 2.4b — Recupero password ("password dimenticata")
    //
    // AGGIUNTA: il link "Dimenticata?" in gui/login.html puntava a una
    // pagina/endpoint mai implementati. Flusso a due passi standard
    // (token con scadenza, monouso), con l'unica differenza che l'invio
    // email è SIMULATO: non esiste un server SMTP configurato in questo
    // progetto, quindi richiediResetPassword() restituisce direttamente il
    // token al chiamante (che lo mostra a video / lo espone via HTTP) invece
    // di spedirlo per email. La logica applicativa (scadenza 30 minuti,
    // monouso, invalidazione dei token precedenti) è la stessa di un flusso
    // email reale.
    // =========================================================================

    /**
     * @brief Avvia il flusso di recupero password per l'indirizzo indicato.
     *
     * Per non rivelare quali email sono registrate (user enumeration),
     * questo metodo non lancia mai eccezioni per "email non trovata": in
     * quel caso restituisce semplicemente std::nullopt. Il chiamante HTTP
     * deve rispondere con lo stesso messaggio generico indipendentemente
     * dal risultato, mostrando il link solo se presente (vedi endpoint
     * POST /api/auth/password-reset/richiedi in src/main.cpp).
     *
     * Se l'email corrisponde a un account attivo:
     *   1. Invalida (utilizzato = 1) eventuali token precedenti ancora
     *      validi per quell'utente.
     *   2. Genera un nuovo token casuale (32 byte, RAND_bytes → 64 caratteri
     *      esadecimali) con scadenza a 30 minuti.
     *   3. Lo persiste in password_reset_tokens.
     *
     * @param email  Indirizzo email da verificare.
     * @return Il token generato, o std::nullopt se l'email non corrisponde
     *         a nessun account attivo.
     */
    [[nodiscard]] std::optional<std::string> richiediResetPassword(std::string_view email);

    /**
     * @brief Completa il flusso di recupero password validando il token.
     *
     * Verifica, in ordine: formato/robustezza della nuova password
     * (Validator, stessa policy della registrazione), corrispondenza con
     * la conferma, esistenza del token, che non sia già stato usato, che
     * non sia scaduto. Se tutto è valido, aggiorna l'hash della password
     * e marca il token come utilizzato, atomicamente in una transazione.
     *
     * @param input  DTO con token, nuova password e conferma.
     *
     * @throws FieldValidationException Se la nuova password non rispetta
     *         la policy di sicurezza o non coincide con la conferma.
     * @throws EntityNotFoundException  Se il token non esiste.
     * @throws BusinessRuleException    Se il token è già stato usato o è scaduto.
     * @throws DatabaseException        Se la transazione DB fallisce.
     */
    void confermaResetPassword(const ConfermaResetPasswordInput& input);

    // =========================================================================
    // SEZIONE 2.4c — Cambio password (utente autenticato)
    // =========================================================================

    /**
     * @brief Cambia la password dell'utente in sessione, verificando quella attuale.
     *
     * Flusso:
     *   1. Richiede una sessione attiva (a differenza del flusso di reset,
     *      qui l'utente è già loggato: niente token).
     *   2. Valida formato/robustezza della nuova password (stessa policy
     *      della registrazione) e corrispondenza con la conferma.
     *   3. Verifica passwordAttuale contro l'hash memorizzato
     *      (PasswordHasher::verify, tempo costante).
     *   4. Rifiuta se la nuova password coincide con quella attuale.
     *   5. Sostituisce l'hash in utenti.password_hash.
     *
     * @param input  DTO con password attuale, nuova password e conferma.
     *
     * @throws AuthenticationException  Se non c'è una sessione attiva.
     * @throws FieldValidationException Se la nuova password non rispetta
     *         la policy di sicurezza o non coincide con la conferma.
     * @throws BusinessRuleException    Se passwordAttuale è errata, o se
     *         la nuova password coincide con quella attuale.
     * @throws DatabaseException        Se la query fallisce.
     */
    void cambiaPassword(const CambiaPasswordInput& input);

    // =========================================================================
    // SEZIONE 2.5 — Query di stato sessione
    // =========================================================================

    /**
     * @brief Verifica se c'è una sessione attiva e non scaduta.
     *
     * Proxy diretto a SessionManager::isAuthenticated().
     * Usato dalla View per decidere quale schermata mostrare all'avvio.
     *
     * @return true se l'utente è autenticato e la sessione non è scaduta.
     */
    [[nodiscard]] bool isAuthenticated() const noexcept;

    /**
     * @brief Restituisce la sessione utente attiva.
     *
     * Proxy diretto a SessionManager::currentSession().
     * La View usa questo metodo per personalizzare la dashboard
     * (nome utente, ruolo, avatar ecc.).
     *
     * @return Riferimento const alla UserSession attiva.
     * @throws std::logic_error Se nessuna sessione è attiva.
     */
    [[nodiscard]] const UserSession& sessioneCorrente() const;

private:
    // =========================================================================
    // SEZIONE 2.6 — Metodi privati di supporto
    // =========================================================================

    /**
     * @brief Valida semanticamente tutti i campi del DTO di registrazione.
     *
     * Separato da registra() per leggibilità e testabilità.
     * Lancia FieldValidationException al primo campo non valido.
     *
     * @param input  DTO da validare.
     * @throws FieldValidationException Se un campo non supera la validazione.
     */
    void validaInputRegistrazione(const RegistrazioneInput& input) const;

    /**
     * @brief Verifica l'unicità di email e username nel database.
     *
     * Due EXISTS query separate (non combinate) per produrre messaggi d'errore
     * distinti: "Email già registrata" vs "Username già in uso".
     *
     * @param email     Email da controllare.
     * @param username  Username da controllare.
     * @throws DuplicateEntryException Se email o username sono già presenti.
     */
    void verificaUnicita(std::string_view email, std::string_view username) const;

    /**
     * @brief Esegue l'INSERT nella tabella utenti e nel profilo specifico.
     *
     * Chiamato all'interno di DatabaseManager::withTransaction() per
     * garantire atomicità: o entrambi gli INSERT riescono o nessuno.
     *
     * @param input         DTO con i dati validati.
     * @param passwordHash  Hash serializzato prodotto da PasswordHasher.
     * @return ID del nuovo utente inserito (last_insert_rowid).
     */
    int64_t inserisciUtente(const RegistrazioneInput& input,
                             const std::string&        passwordHash);

    /**
     * @brief Inserisce il record nel profilo specifico per ruolo.
     *
     * Basato su Single Table Inheritance: ruolo "cliente" → profili_cliente,
     * "trainer" o "nutrizionista" → profili_professionista.
     *
     * @param userId  ID utente appena inserito.
     * @param ruolo   Ruolo dell'utente (normalizzato lowercase).
     */
    void inserisciProfiloRuolo(int64_t userId, const std::string& ruolo);

    /**
     * @brief Genera un token di reset casuale, crittograficamente sicuro.
     *
     * 32 byte da RAND_bytes (OpenSSL, stessa fonte di entropia usata da
     * PasswordHasher per i salt) codificati come 64 caratteri esadecimali.
     *
     * @return Token pronto per essere persistito e incluso nel link di reset.
     * @throws std::runtime_error Se RAND_bytes fallisce.
     */
    [[nodiscard]] static std::string generateResetToken();

    // =========================================================================
    // SEZIONE 2.7 — Attributi privati
    // =========================================================================

    DatabaseManager& m_db;  ///< Riferimento al DatabaseManager (non owned).
};

} // namespace pforce
