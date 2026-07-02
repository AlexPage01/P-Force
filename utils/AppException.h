// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/AppException.h
//  Ruolo    : Gerarchia centralizzata di eccezioni applicative.
//             Definisce una radice comune AppException e tre rami
//             specializzati: DatabaseException, ValidationException,
//             AuthenticationException.
//             Ogni eccezione porta un codice enum tipizzato, il messaggio
//             utente (localizzato), il dettaglio tecnico (per i log) e
//             il contesto (classe/metodo mittente).
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//  Dipendenze   : <stdexcept>, <string>, <string_view>, <optional>
//
//  Gerarchia:
//
//    std::exception
//    └── AppException                (base — codice + contesto + dettaglio)
//        ├── DatabaseException       (errori layer DAO / SQLite)
//        │   ├── DatabaseConnectionException
//        │   ├── DatabaseQueryException
//        │   └── DatabaseConstraintException
//        ├── ValidationException     (input utente non valido)
//        │   ├── FieldValidationException
//        │   └── BusinessRuleException
//        └── AuthenticationException (sicurezza / accesso)
//            ├── InvalidCredentialsException
//            ├── UnauthorizedException
//            └── SessionExpiredException
//
//  Pattern di uso nel Service layer:
//
//    try {
//        authService.login(email, password);
//    } catch (const InvalidCredentialsException& e) {
//        ui.showError(e.userMessage());          // messaggio localizzato
//        logger.error(e.context(), e.detail());  // dettaglio tecnico
//    } catch (const AppException& e) {
//        ui.showGenericError();
//        logger.error(e.context(), e.what());
//    }
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pforce {

// =============================================================================
// SEZIONE 1 — CODICI ERRORE TIPIZZATI
//
// Ogni ramo della gerarchia ha il proprio enum class.
// Permette al Controller di fare switch sul codice senza confrontare stringhe.
// =============================================================================

// -----------------------------------------------------------------------------
// 1a. Codici Database
// -----------------------------------------------------------------------------
enum class DbErrorCode {
    Unknown            = 0,
    ConnectionFailed   = 1,   ///< Impossibile aprire/connettersi al file DB.
    FileMissing        = 2,   ///< File .sqlite non trovato.
    QueryFailed        = 3,   ///< Statement SQL malformato o step fallito.
    BindFailed         = 4,   ///< Errore nel bind dei parametri.
    TransactionFailed  = 5,   ///< BEGIN / COMMIT / ROLLBACK falliti.
    ConstraintViolated = 6,   ///< Violazione UNIQUE, FK, CHECK.
    TriggerRaised      = 7,   ///< Trigger RAISE(ABORT,'CODICE') attivato.
    SchemaMissing      = 8,   ///< File schema SQL non trovato o vuoto.
};

// -----------------------------------------------------------------------------
// 1b. Codici Validazione
// -----------------------------------------------------------------------------
enum class ValidationErrorCode {
    Unknown           = 0,
    EmptyField        = 1,   ///< Campo obbligatorio vuoto.
    InvalidFormat     = 2,   ///< Formato non valido (email, telefono, …).
    TooShort          = 3,   ///< Valore inferiore alla lunghezza/soglia minima.
    TooLong           = 4,   ///< Valore superiore alla lunghezza/soglia massima.
    OutOfRange        = 5,   ///< Numero fuori dall'intervallo ammesso.
    InvalidCharacters = 6,   ///< Caratteri non consentiti nel campo.
    PasswordMismatch  = 7,   ///< Password e conferma non coincidono.
    WeakPassword      = 8,   ///< Password non soddisfa la policy di sicurezza.
    BusinessRule      = 9,   ///< Regola di business violata (non legata a formato).
    DuplicateEntry    = 10,  ///< Valore già presente (es. email già registrata).
    EntityNotFound    = 11,  ///< Entità referenziata per ID inesistente nel DB.
};

// -----------------------------------------------------------------------------
// 1c. Codici Autenticazione
// -----------------------------------------------------------------------------
enum class AuthErrorCode {
    Unknown              = 0,
    InvalidCredentials   = 1,  ///< Email o password errati.
    AccountNotFound      = 2,  ///< Nessun account con quella email.
    AccountDisabled      = 3,  ///< Account sospeso o disattivato.
    Unauthorized         = 4,  ///< Ruolo non autorizzato per l'operazione.
    SessionExpired       = 5,  ///< Token / sessione scaduta.
    SessionNotFound      = 6,  ///< Nessuna sessione attiva.
    TooManyAttempts      = 7,  ///< Troppi tentativi di login falliti.
    PasswordResetRequired= 8,  ///< Cambio password obbligatorio.
};

// =============================================================================
// SEZIONE 2 — BASE: AppException
//
// Radice della gerarchia. Ogni eccezione applicativa deriva da questa classe.
// Estende std::runtime_error per compatibilità con catch (std::exception&).
//
// Campi:
//   m_userMessage  — messaggio localizzato per l'UI (es. "Email non valida")
//   m_detail       — dettaglio tecnico per il log  (es. SQL fallito, stack)
//   m_context      — componente mittente            (es. "AuthService::login")
// =============================================================================

class AppException : public std::runtime_error {
public:
    /**
     * @brief Costruisce un'eccezione applicativa con tutti i campi.
     *
     * @param userMessage  Messaggio mostrato all'utente (UI-friendly).
     * @param detail       Dettaglio tecnico per il log (può essere vuoto).
     * @param context      Classe/metodo mittente (es. "AuthService::login").
     */
    explicit AppException(std::string userMessage,
                          std::string detail  = {},
                          std::string context = {})
        : std::runtime_error(userMessage),
          m_userMessage(std::move(userMessage)),
          m_detail(std::move(detail)),
          m_context(std::move(context))
    {}

    // =========================================================================
    // Accessori
    // =========================================================================

    /**
     * @brief Messaggio localizzato da mostrare nell'interfaccia utente.
     * @return Stringa leggibile dall'utente finale.
     */
    [[nodiscard]] const std::string& userMessage() const noexcept {
        return m_userMessage;
    }

    /**
     * @brief Dettaglio tecnico per i log di sistema.
     *
     * Può contenere: messaggio SQLite, stack trace parziale, parametri
     * della query fallita, codice trigger RAISE.
     *
     * @return Stringa tecnica (vuota se non disponibile).
     */
    [[nodiscard]] const std::string& detail() const noexcept {
        return m_detail;
    }

    /**
     * @brief Componente o metodo che ha generato l'eccezione.
     * @return Stringa tipo "DatabaseManager::execute" (vuota se non impostata).
     */
    [[nodiscard]] const std::string& context() const noexcept {
        return m_context;
    }

    /**
     * @brief Restituisce una stringa diagnostica completa per il logging.
     *
     * Formato: "[context] userMessage — detail: ..."
     * Se context o detail sono vuoti vengono omessi.
     */
    [[nodiscard]] std::string fullDiagnostic() const;

    // Distruttore virtuale obbligatorio in una gerarchia polimorfica
    ~AppException() override = default;

private:
    std::string m_userMessage;
    std::string m_detail;
    std::string m_context;
};

// =============================================================================
// SEZIONE 3 — RAMO DATABASE: DatabaseException
// =============================================================================

/**
 * @brief Eccezione base per tutti gli errori del layer DAO / SQLite.
 *
 * Porta il codice DbErrorCode per switch nel Controller e il codice
 * numerico SQLite originale per diagnostica avanzata.
 */
class DatabaseException : public AppException {
public:
    explicit DatabaseException(DbErrorCode        code,
                               std::string        userMessage,
                               std::string        detail     = {},
                               std::string        context    = {},
                               int                sqliteCode = 0)
        : AppException(std::move(userMessage), std::move(detail), std::move(context)),
          m_code(code),
          m_sqliteCode(sqliteCode)
    {}

    [[nodiscard]] DbErrorCode code()       const noexcept { return m_code;       }
    [[nodiscard]] int         sqliteCode() const noexcept { return m_sqliteCode; }

    ~DatabaseException() override = default;

private:
    DbErrorCode m_code;
    int         m_sqliteCode;
};

// -----------------------------------------------------------------------------
// 3a. Errore di connessione al database
// -----------------------------------------------------------------------------
class DatabaseConnectionException final : public DatabaseException {
public:
    explicit DatabaseConnectionException(std::string detail  = {},
                                   std::string context = {},
                                   int         sqliteCode = 0)
        : DatabaseException(
              DbErrorCode::ConnectionFailed,
              "Impossibile connettersi al database. "
              "Verificare che il file esista e sia accessibile.",
              std::move(detail),
              std::move(context),
              sqliteCode)
    {}
};

// -----------------------------------------------------------------------------
// 3b. Errore di esecuzione query
// -----------------------------------------------------------------------------
class DatabaseQueryException final : public DatabaseException {
public:
    explicit DatabaseQueryException(std::string userMessage = "Errore durante l'elaborazione dei dati.",
                              std::string detail      = {},
                              std::string context     = {},
                              int         sqliteCode  = 0)
        : DatabaseException(
              DbErrorCode::QueryFailed,
              std::move(userMessage),
              std::move(detail),
              std::move(context),
              sqliteCode)
    {}
};

// -----------------------------------------------------------------------------
// 3c. Violazione di vincolo (UNIQUE, FK, CHECK, trigger RAISE)
//
// triggerCode: codice stringa estratto da RAISE(ABORT,'CODICE').
//              Vuoto per violazioni di vincoli standard (UNIQUE, FK).
// -----------------------------------------------------------------------------
class DatabaseConstraintException final : public DatabaseException {
public:
    explicit DatabaseConstraintException(std::string userMessage,
                                   std::string triggerCode = {},
                                   std::string detail      = {},
                                   std::string context     = {},
                                   int         sqliteCode  = 0)
        : DatabaseException(
              triggerCode.empty() ? DbErrorCode::ConstraintViolated
                                  : DbErrorCode::TriggerRaised,
              std::move(userMessage),
              std::move(detail),
              std::move(context),
              sqliteCode),
          m_triggerCode(std::move(triggerCode))
    {}

    /**
     * @brief Codice stringa del trigger RAISE (es. "EMAIL_GIA_REGISTRATA").
     * @return Stringa vuota se la violazione è un vincolo standard.
     */
    [[nodiscard]] const std::string& triggerCode() const noexcept {
        return m_triggerCode;
    }

private:
    std::string m_triggerCode;
};

// =============================================================================
// SEZIONE 4 — RAMO VALIDAZIONE: ValidationException
// =============================================================================

/**
 * @brief Eccezione base per input utente non valido.
 *
 * Porta il codice ValidationErrorCode e il nome del campo che ha fallito
 * la validazione, per consentire all'UI di evidenziare il campo specifico.
 */
class ValidationException : public AppException {
public:
    explicit ValidationException(ValidationErrorCode code,
                                 std::string         userMessage,
                                 std::string         fieldName = {},
                                 std::string         detail    = {},
                                 std::string         context   = {})
        : AppException(std::move(userMessage), std::move(detail), std::move(context)),
          m_code(code),
          m_fieldName(std::move(fieldName))
    {}

    [[nodiscard]] ValidationErrorCode code()      const noexcept { return m_code;      }

    /**
     * @brief Nome del campo che ha fallito la validazione (es. "email", "password").
     * @return Stringa vuota se non applicabile.
     */
    [[nodiscard]] const std::string&  fieldName() const noexcept { return m_fieldName; }

    ~ValidationException() override = default;

private:
    ValidationErrorCode m_code;
    std::string         m_fieldName;
};

// -----------------------------------------------------------------------------
// 4a. Validazione di singolo campo (formato, lunghezza, caratteri)
// -----------------------------------------------------------------------------
class FieldValidationException final : public ValidationException {
public:
    explicit FieldValidationException(ValidationErrorCode code,
                                      std::string         userMessage,
                                      std::string         fieldName = {},
                                      std::string         context   = {})
        : ValidationException(
              code,
              std::move(userMessage),
              std::move(fieldName),
              {},
              std::move(context))
    {}
};

// -----------------------------------------------------------------------------
// 4b. Violazione di regola di business (non legata al formato del campo)
//
// Esempi: "Il trainer è già assegnato al massimo di clienti consentiti",
//          "Impossibile eliminare un programma con sessioni in corso".
// -----------------------------------------------------------------------------
class BusinessRuleException final : public ValidationException {
public:
    explicit BusinessRuleException(std::string userMessage,
                                   std::string ruleCode  = {},
                                   std::string context   = {})
        : ValidationException(
              ValidationErrorCode::BusinessRule,
              std::move(userMessage),
              {},
              std::move(ruleCode),
              std::move(context))
    {}

    /**
     * @brief Codice identificativo della regola violata (es. "MAX_CLIENTI_TRAINER").
     * @return Il campo detail() della classe base riusato come ruleCode.
     */
    [[nodiscard]] const std::string& ruleCode() const noexcept { return detail(); }
};

// -----------------------------------------------------------------------------
// 4c. Valore duplicato (violazione di unicità applicativa, es. email/username)
//
// AGGIUNTA: usata sistematicamente da AuthController, UserController e
// FeedbackController (verifica unicità prima dell'INSERT, o come traduzione
// del constraint UNIQUE lato DB) ma mai dichiarata nella gerarchia originale.
// Segue lo stesso pattern di BusinessRuleException: eredita da
// ValidationException con il codice DuplicateEntry già esistente nell'enum.
// -----------------------------------------------------------------------------
class DuplicateEntryException final : public ValidationException {
public:
    explicit DuplicateEntryException(std::string userMessage,
                                     std::string detail  = {},
                                     std::string context = {})
        : ValidationException(
              ValidationErrorCode::DuplicateEntry,
              std::move(userMessage),
              {},                    // fieldName non applicabile qui
              std::move(detail),
              std::move(context))
    {}
};

// -----------------------------------------------------------------------------
// 4d. Entità referenziata non trovata (ID inesistente)
//
// AGGIUNTA: usata sistematicamente da tutti e 5 i Controller per segnalare
// che un ID passato dalla View (programma, cliente, esercizio, pasto, …)
// non corrisponde a nessuna riga nel DB. Stesso pattern delle altre due
// eccezioni di questa sezione.
// -----------------------------------------------------------------------------
class EntityNotFoundException final : public ValidationException {
public:
    explicit EntityNotFoundException(std::string userMessage,
                                     std::string detail  = {},
                                     std::string context = {})
        : ValidationException(
              ValidationErrorCode::EntityNotFound,
              std::move(userMessage),
              {},                    // fieldName non applicabile qui
              std::move(detail),
              std::move(context))
    {}
};

// =============================================================================
// SEZIONE 5 — RAMO AUTENTICAZIONE: AuthenticationException
// =============================================================================

/**
 * @brief Eccezione base per errori di sicurezza e accesso.
 *
 * Porta il codice AuthErrorCode. Il campo detail() non è mai esposto
 * all'utente per evitare information disclosure.
 */
class AuthenticationException : public AppException {
public:
    explicit AuthenticationException(AuthErrorCode code,
                                     std::string   userMessage,
                                     std::string   detail  = {},
                                     std::string   context = {})
        : AppException(std::move(userMessage), std::move(detail), std::move(context)),
          m_code(code)
    {}

    [[nodiscard]] AuthErrorCode code() const noexcept { return m_code; }

    ~AuthenticationException() override = default;

private:
    AuthErrorCode m_code;
};

// -----------------------------------------------------------------------------
// 5a. Credenziali errate (email o password non corrispondono)
//
// Il messaggio è volutamente generico per non rivelare se l'email esiste.
// -----------------------------------------------------------------------------
class InvalidCredentialsException final : public AuthenticationException {
public:
    explicit InvalidCredentialsException(std::string context = {})
        : AuthenticationException(
              AuthErrorCode::InvalidCredentials,
              "Email o password non corretti. Verificare le credenziali e riprovare.",
              "Tentativo di login con credenziali non valide.",
              std::move(context))
    {}
};

// -----------------------------------------------------------------------------
// 5b. Operazione non autorizzata (ruolo insufficiente)
// -----------------------------------------------------------------------------
class UnauthorizedException final : public AuthenticationException {
public:
    explicit UnauthorizedException(std::string requiredRole = {},
                                   std::string context      = {})
        : AuthenticationException(
              AuthErrorCode::Unauthorized,
              "Non hai i permessi necessari per eseguire questa operazione.",
              requiredRole.empty() ? "" : "Ruolo richiesto: " + requiredRole,
              std::move(context)),
          m_requiredRole(std::move(requiredRole))
    {}

    /**
     * @brief Ruolo richiesto per l'operazione negata (es. "Trainer", "Nutrizionista").
     * @return Stringa vuota se non specificato.
     */
    [[nodiscard]] const std::string& requiredRole() const noexcept {
        return m_requiredRole;
    }

private:
    std::string m_requiredRole;
};

// -----------------------------------------------------------------------------
// 5c. Sessione scaduta o non trovata
// -----------------------------------------------------------------------------
class SessionExpiredException final : public AuthenticationException {
public:
    explicit SessionExpiredException(std::string context = {})
        : AuthenticationException(
              AuthErrorCode::SessionExpired,
              "La sessione è scaduta. Effettuare nuovamente il login per continuare.",
              "Token di sessione non valido o scaduto.",
              std::move(context))
    {}
};

// =============================================================================
// SEZIONE 6 — FACTORY FUNCTIONS
//
// Funzioni libere che costruiscono l'eccezione corretta a partire da
// dati grezzi (es. codice trigger dal DatabaseManager).
// Centralizzano la logica di mappatura evitando switch ripetuti nel codebase.
// =============================================================================

/**
 * @brief Costruisce la DatabaseConstraintException appropriata da un codice trigger.
 *
 * Mappa i codici RAISE dei trigger P-Force in messaggi utente localizzati.
 * Se il codice non è riconosciuto restituisce un messaggio generico.
 *
 * @param triggerCode  Codice stringa del trigger (es. "EMAIL_GIA_REGISTRATA").
 * @param context      Componente mittente.
 * @return DatabaseConstraintException con messaggio utente e triggerCode valorizzati.
 */
[[nodiscard]] DatabaseConstraintException makeConstraintException(std::string_view triggerCode,
                                                             std::string_view context = {});

/**
 * @brief Costruisce una ValidationException dal risultato di Validator.
 *
 * Permette di sollevare eccezioni direttamente da un ValidationResult
 * senza duplicare il messaggio d'errore.
 *
 * @param code       Codice ValidationErrorCode.
 * @param message    Messaggio dal ValidationResult::error.
 * @param fieldName  Nome del campo che ha fallito.
 * @param context    Componente mittente.
 * @return FieldValidationException pronta da lanciare.
 */
[[nodiscard]] FieldValidationException makeValidationException(
    ValidationErrorCode code,
    std::string         message,
    std::string         fieldName = {},
    std::string         context   = {});

// -----------------------------------------------------------------------------
// AGGIUNTA: le tre factory seguenti sono usate sistematicamente da tutti e 5
// i Controller ma non erano mai state dichiarate. Seguono lo stesso pattern
// delle due sopra: costruiscono l'eccezione già esistente più adatta a
// partire da un messaggio "grezzo" prodotto dal chiamante, evitando che ogni
// Controller debba costruire a mano i codici enum.
// -----------------------------------------------------------------------------

/**
 * @brief Costruisce l'eccezione per un'operazione negata per permessi insufficienti.
 *
 * Riusa AuthenticationException con AuthErrorCode::Unauthorized. A differenza
 * di UnauthorizedException (che genera un messaggio fisso a partire dal ruolo
 * richiesto), qui il Controller fornisce direttamente il messaggio contestuale
 * già formattato (es. "Puoi visualizzare solo i tuoi feedback.").
 *
 * @param message  Messaggio utente già pronto per la UI.
 * @param context  Componente/metodo mittente.
 * @return AuthenticationException pronta da lanciare.
 */
[[nodiscard]] AuthenticationException makeAuthorizationException(std::string message,
                                                                  std::string context = {});

/**
 * @brief Costruisce l'eccezione per un accesso richiesto senza sessione attiva.
 *
 * Riusa AuthenticationException con AuthErrorCode::SessionNotFound. Chiamata
 * tipicamente dai metodi requireAuthenticated() dei Controller.
 *
 * @param message  Messaggio utente già pronto per la UI.
 * @param context  Componente/metodo mittente.
 * @return AuthenticationException pronta da lanciare.
 */
[[nodiscard]] AuthenticationException makeAuthenticationException(std::string message,
                                                                   std::string context = {});

/**
 * @brief Costruisce un'eccezione applicativa generica (radice AppException).
 *
 * Usata come fallback quando un Controller intercetta un errore (es. un
 * trigger RAISE non mappato su un ramo più specifico) e vuole propagarlo
 * come AppException generica con un messaggio utente già pronto, senza
 * doverlo incasellare in uno dei rami tipizzati (Database/Validation/Auth).
 *
 * @param message  Messaggio utente già pronto per la UI.
 * @param detail   Dettaglio tecnico per il log (es. codice trigger originale).
 * @param context  Componente/metodo mittente.
 * @return AppException pronta da lanciare.
 */
[[nodiscard]] AppException makeAppException(std::string message,
                                             std::string detail  = {},
                                             std::string context = {});

} // namespace pforce
