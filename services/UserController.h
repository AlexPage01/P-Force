// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/UserController.h
//  Ruolo    : Controller MVC per la gestione degli utenti della piattaforma.
//             Espone operazioni CRUD su 'utenti', ricerca filtrata e
//             modifica del profilo specifico per ruolo (profili_cliente /
//             profili_professionista).
//
//  Architettura : MVC — Controller Layer (controllers/)
//  Standard     : C++17
//  Dipendenze   : DatabaseManager.h, SessionManager.h, AppException.h,
//                 Validator.h, Logger.h
//                 <optional>, <string>, <string_view>, <vector>
//
//  Posizione nella gerarchia MVC:
//
//    View (GUI/JS)
//         │  chiama
//         ▼
//    UserController              ← questo file
//         │  usa
//         ├── DatabaseManager      (query utenti / profili)
//         ├── SessionManager       (RBAC: chi può fare cosa)
//         ├── Validator            (validazione campi modificati)
//         └── Logger               (audit trail operazioni)
//
//  Responsabilità:
//    — Lettura utente per ID o per ricerca parametrica.
//    — Aggiornamento dati anagrafici (nome, cognome, email, username).
//    — Soft-delete (attivo = 0) e riattivazione account.
//    — Aggiornamento profilo specifico per ruolo:
//        Cliente       → profili_cliente  (altezza, data_nascita, sesso, obiettivo)
//        Professionista→ profili_professionista (specializzazione, bio, tariffa_oraria)
//
//  RBAC (Role-Based Access Control):
//    Ogni metodo che modifica dati verifica che l'utente in sessione abbia
//    i permessi necessari prima di eseguire qualunque query DB.
//    Matrice dei permessi (semplificata):
//      — Admin        : tutte le operazioni su tutti gli utenti.
//      — Trainer      : lettura profili dei propri clienti.
//      — Nutrizionista: lettura profili dei propri clienti.
//      — Cliente      : modifica solo del proprio profilo.
//
//  Nota sul soft-delete:
//    La cancellazione fisica ('DELETE FROM utenti') non è esposta.
//    Il metodo disattivaUtente() imposta attivo=0 (soft-delete GDPR).
//    Il trigger trg_utenti_after_softdelete_cascade sospende automaticamente
//    tutte le assegnazioni attive. La cancellazione dati (diritto all'oblio)
//    è operazione Admin separata non implementata in questo Controller.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include "../database/DatabaseManager.h"
#include "../services/SessionManager.h"
#include "../utils/AppException.h"
#include "../utils/Logger.h"
#include "../utils/Validator.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pforce {

// =============================================================================
// SEZIONE 1 — DTO: UtenteRecord
//
// Rappresenta una riga della vista 'utenti' restituita dal Controller alla View.
// Non è un Model OOP (Utente.h): è un record piatto adatto alla serializzazione
// JSON o alla popolazione di una tabella HTML.
//
// Design rationale:
//   — Separato dalla classe Utente (Model) per rispettare la dipendenza
//     unidirezionale: il Controller non deve dipendere dal Model OOP.
//   — std::optional per i campi nullable del DB (ultimo_accesso, username).
//   — Immutabile dopo la costruzione: nessun setter pubblico.
// =============================================================================

struct UtenteRecord {
    int         id{0};
    std::string email;
    std::string username;
    std::string nome;
    std::string cognome;
    std::string ruolo;            ///< "cliente" | "trainer" | "nutrizionista"
    bool        attivo{true};
    std::string dataRegistrazione;
    std::optional<std::string> ultimoAccesso;  ///< nullptr se mai effettuato login

    /** @brief Restituisce nome + cognome concatenati. */
    [[nodiscard]] std::string nomeCompleto() const {
        return nome + " " + cognome;
    }
};

// =============================================================================
// SEZIONE 2 — DTO: ProfiloClienteRecord
//
// Campi della tabella profili_cliente per un singolo cliente.
// Tutti i campi biometrici sono optional: un cliente neo-registrato
// non ha ancora compilato il profilo.
// =============================================================================

// CORREZIONE: i campi obiettivo/note erano originariamente modellati come
// "obiettivoPrincipale" (stringa libera) e "note", mappati nel .cpp su
// colonne SQL (obiettivo_principale, peso_iniziale_kg, note) che non
// esistono nello schema reale (database/pforce_schema_v2.sql, tabella
// profili_cliente): le colonne vere sono peso_kg_iniziale, id_obiettivo
// (FK verso la tabella di lookup obiettivi) e note_mediche. Qualunque
// chiamata a modificaProfiloCliente()/profiloCliente() avrebbe fallito a
// runtime con "no such column" — trovato leggendo schema e Controller
// affiancati in preparazione della pagina Profilo. idObiettivo/nomeObiettivo
// seguono lo stesso pattern già usato in WorkoutRecord (WorkoutController.h)
// per id_obiettivo con JOIN su obiettivi.
struct ProfiloClienteRecord {
    int                        idUtente{0};
    std::optional<std::string> dataNascita;    ///< ISO 8601 "YYYY-MM-DD"
    std::optional<std::string> sesso;          ///< "M" | "F" | "altro"
    std::optional<double>      altezzaCm;
    std::optional<double>      pesoInizialeKg;
    std::optional<int>         idObiettivo;    ///< FK → obiettivi.id
    std::optional<std::string> nomeObiettivo;  ///< Denormalizzato da JOIN con obiettivi (sola lettura)
    std::optional<std::string> noteMediche;
};

// =============================================================================
// SEZIONE 3 — DTO: ProfiloProfessionistaRecord
//
// Campi della tabella profili_professionista per Trainer e Nutrizionista.
// =============================================================================

struct ProfiloProfessionistaRecord {
    int                        idUtente{0};
    std::optional<std::string> specializzazione;
    std::optional<std::string> bio;            ///< Descrizione pubblica del professionista
    std::optional<double>      tariffaOraria;  ///< Tariffa in EUR/ora
    std::optional<std::string> sitoWeb;
};

// =============================================================================
// SEZIONE 4 — DTO: FiltroRicercaUtenti
//
// Parametri per la ricerca filtrata nella funzione cerca().
// Tutti i campi sono optional: un filtro vuoto restituisce tutti gli utenti.
//
// Design rationale:
//   — Evita N overload di cerca() per ogni combinazione di filtri.
//   — Aggiungere un nuovo criterio (es. "data_registrazione_da") non cambia
//     la firma pubblica del Controller.
//   — La query SQL viene costruita dinamicamente nel .cpp in base ai campi
//     popolati (Specification pattern semplificato).
// =============================================================================

struct FiltroRicercaUtenti {
    std::optional<std::string> testoLibero;  ///< Ricerca su nome, cognome, email, username (LIKE %?%)
    std::optional<std::string> ruolo;        ///< Filtra per ruolo esatto
    std::optional<bool>        soloAttivi;   ///< true = solo attivi, false = solo disattivati
    int                        limite{50};   ///< Max righe restituite (paginazione)
    int                        offset{0};    ///< Offset per paginazione
};

// =============================================================================
// SEZIONE 5 — DTO: ModificaAnagraficaInput
//
// Campi aggiornabili dell'anagrafica base (tabella utenti).
// Solo i campi con optional valorizzato vengono aggiornati (PATCH semantics):
// un campo nullopt non genera una clausola SET nella query UPDATE.
// =============================================================================

struct ModificaAnagraficaInput {
    std::optional<std::string> nome;
    std::optional<std::string> cognome;
    std::optional<std::string> email;
    std::optional<std::string> username;
};

// =============================================================================
// SEZIONE 6 — CLASSE UserController
// =============================================================================

class UserController {
public:
    // =========================================================================
    // SEZIONE 6.1 — Costruttore
    // =========================================================================

    /**
     * @brief Costruisce il controller iniettando la dipendenza dal DB.
     *
     * @param db  DatabaseManager aperto e inizializzato.
     */
    explicit UserController(DatabaseManager& db);

    UserController(const UserController&)            = delete;
    UserController& operator=(const UserController&) = delete;
    UserController(UserController&&)                 = default;
    UserController& operator=(UserController&&)      = default;
    ~UserController() = default;

    // =========================================================================
    // SEZIONE 6.2 — READ: recupero utenti
    // =========================================================================

    /**
     * @brief Restituisce i dati di un utente tramite il suo ID.
     *
     * Accessibile da: Admin (qualunque utente), Trainer/Nutrizionista
     * (solo i propri clienti assegnati), Cliente (solo se stesso).
     *
     * @param id  ID dell'utente da recuperare.
     * @return    std::optional<UtenteRecord> — nullopt se non trovato.
     *
     * @throws AuthorizationException  Se il chiamante non ha i permessi.
     * @throws DatabaseException       Se la query fallisce.
     */
    [[nodiscard]] std::optional<UtenteRecord> trovaPerId(int id) const;

    /**
     * @brief Restituisce i dati di un utente tramite email (case-insensitive).
     *
     * Utile per la lookup post-login o per i form "dimentica password".
     * Solo Admin può cercare utenti per email diversa dalla propria.
     *
     * @param email  Email da cercare.
     * @return       std::optional<UtenteRecord> — nullopt se non trovato.
     *
     * @throws AuthorizationException  Se il chiamante non è Admin.
     * @throws DatabaseException       Se la query fallisce.
     */
    [[nodiscard]] std::optional<UtenteRecord> trovaPerEmail(std::string_view email) const;

    /**
     * @brief Ricerca utenti con filtri multipli opzionali.
     *
     * Costruisce dinamicamente la WHERE clause in base ai campi popolati
     * in FiltroRicercaUtenti. Supporta paginazione (limite + offset).
     *
     * Accessibile da: Admin (tutti gli utenti), Trainer/Nutrizionista
     * (solo i propri clienti), Cliente (non accessibile).
     *
     * @param filtro  DTO con i criteri di ricerca (tutti opzionali).
     * @return        Vettore di UtenteRecord (può essere vuoto).
     *
     * @throws AuthorizationException  Se il chiamante è un Cliente.
     * @throws DatabaseException       Se la query fallisce.
     */
    [[nodiscard]] std::vector<UtenteRecord> cerca(const FiltroRicercaUtenti& filtro) const;

    /**
     * @brief Restituisce tutti gli utenti con un determinato ruolo.
     *
     * Shortcut per cerca() con filtro.ruolo valorizzato.
     * Usato dalla sidebar Admin per il listing completo per categoria.
     *
     * @param ruolo  "cliente" | "trainer" | "nutrizionista"
     * @return       Vettore di UtenteRecord.
     *
     * @throws AuthorizationException  Se il chiamante non è Admin.
     * @throws DatabaseException       Se la query fallisce.
     */
    [[nodiscard]] std::vector<UtenteRecord> listaPerRuolo(std::string_view ruolo) const;

    // =========================================================================
    // SEZIONE 6.3 — UPDATE: modifica anagrafica
    // =========================================================================

    /**
     * @brief Aggiorna i campi anagrafici base di un utente (PATCH semantics).
     *
     * Solo i campi non-nullopt vengono aggiornati. Se tutti i campi sono
     * nullopt la chiamata è no-op (nessuna query emessa).
     *
     * Regole RBAC:
     *   — Admin: può modificare qualunque utente.
     *   — Cliente/Trainer/Nutrizionista: solo se stesso (id == sessioneId).
     *
     * Validazioni eseguite:
     *   — email  → Validator::validateEmail()  + unicità DB
     *   — username → Validator::validateUsername() + unicità DB
     *   — nome/cognome → non vuoti, max 100 caratteri
     *
     * @param id     ID dell'utente da modificare.
     * @param input  DTO con i campi da aggiornare (PATCH).
     *
     * @throws AuthorizationException    Se il chiamante non ha i permessi.
     * @throws FieldValidationException  Se un campo non supera la validazione.
     * @throws DuplicateEntryException   Se email o username già esistono.
     * @throws EntityNotFoundException   Se l'utente con id non esiste.
     * @throws DatabaseException         Se la query fallisce.
     */
    void modificaAnagrafica(int id, const ModificaAnagraficaInput& input);

    // =========================================================================
    // SEZIONE 6.4 — UPDATE: modifica profilo per ruolo
    // =========================================================================

    /**
     * @brief Aggiorna il profilo biometrico di un Cliente.
     *
     * Esegue un UPDATE su profili_cliente per i campi non-nullopt.
     * Se il profilo non esiste ancora (raro: registrazione incompleta)
     * esegue un INSERT.
     *
     * Regole RBAC:
     *   — Cliente: solo il proprio profilo.
     *   — Admin: qualunque profilo cliente.
     *   — Trainer/Nutrizionista: non autorizzati.
     *
     * @param idCliente  ID dell'utente con ruolo 'cliente'.
     * @param profilo    DTO con i campi da aggiornare.
     *
     * @throws AuthorizationException   Se il chiamante non ha i permessi.
     * @throws EntityNotFoundException  Se l'utente non esiste o non è cliente.
     * @throws FieldValidationException Se altezza o peso non sono validi.
     * @throws DatabaseException        Se la query fallisce.
     */
    void modificaProfiloCliente(int idCliente, const ProfiloClienteRecord& profilo);

    /**
     * @brief Aggiorna il profilo pubblico di un Professionista.
     *
     * Esegue un UPDATE su profili_professionista per i campi non-nullopt.
     *
     * Regole RBAC:
     *   — Trainer/Nutrizionista: solo il proprio profilo.
     *   — Admin: qualunque profilo professionista.
     *   — Cliente: non autorizzato.
     *
     * @param idProfessionista  ID dell'utente con ruolo 'trainer' o 'nutrizionista'.
     * @param profilo           DTO con i campi da aggiornare.
     *
     * @throws AuthorizationException   Se il chiamante non ha i permessi.
     * @throws EntityNotFoundException  Se l'utente non esiste o non è professionista.
     * @throws FieldValidationException Se tariffa non è un valore positivo.
     * @throws DatabaseException        Se la query fallisce.
     */
    void modificaProfiloProfessionista(int                               idProfessionista,
                                        const ProfiloProfessionistaRecord& profilo);

    // =========================================================================
    // SEZIONE 6.5 — READ: recupero profili per ruolo
    // =========================================================================

    /**
     * @brief Restituisce il profilo biometrico di un Cliente.
     *
     * @param idCliente  ID del cliente.
     * @return           std::optional<ProfiloClienteRecord> — nullopt se non compilato.
     *
     * @throws AuthorizationException  Se il chiamante non ha i permessi di lettura.
     * @throws DatabaseException       Se la query fallisce.
     */
    [[nodiscard]] std::optional<ProfiloClienteRecord>
        profiloCliente(int idCliente) const;

    /**
     * @brief Restituisce il profilo pubblico di un Professionista.
     *
     * @param idProfessionista  ID del professionista.
     * @return                  std::optional<ProfiloProfessionistaRecord>
     *
     * @throws DatabaseException  Se la query fallisce.
     */
    [[nodiscard]] std::optional<ProfiloProfessionistaRecord>
        profiloProfessionista(int idProfessionista) const;

    // =========================================================================
    // SEZIONE 6.6 — UPDATE: gestione stato account (soft-delete / riattivazione)
    // =========================================================================

    /**
     * @brief Disattiva un account (soft-delete: attivo = 0).
     *
     * Il trigger trg_utenti_after_softdelete_cascade sospende automaticamente
     * tutte le assegnazioni attive. I dati storici vengono preservati.
     *
     * Regole RBAC: solo Admin.
     * Constraint: un utente non può disattivare se stesso.
     *
     * @param id  ID dell'utente da disattivare.
     *
     * @throws AuthorizationException   Se il chiamante non è Admin.
     * @throws EntityNotFoundException  Se l'utente non esiste.
     * @throws AppException             Se si tenta di disattivare se stesso.
     * @throws DatabaseException        Se la query fallisce.
     */
    void disattivaUtente(int id);

    /**
     * @brief Riattiva un account precedentemente disattivato (attivo = 1).
     *
     * Non ripristina automaticamente le assegnazioni sospese: questo è
     * responsabilità della View che può presentare un dialog all'Admin.
     *
     * Regole RBAC: solo Admin.
     *
     * @param id  ID dell'utente da riattivare.
     *
     * @throws AuthorizationException   Se il chiamante non è Admin.
     * @throws EntityNotFoundException  Se l'utente non esiste.
     * @throws DatabaseException        Se la query fallisce.
     */
    void riattivaUtente(int id);

    // =========================================================================
    // SEZIONE 6.7 — Statistiche e utilità
    // =========================================================================

    /**
     * @brief Conta il numero di utenti per ruolo.
     *
     * Usato dalla dashboard Admin per i KPI (card "Clienti attivi: 42").
     *
     * @param ruolo     Ruolo da contare ("cliente", "trainer", "nutrizionista").
     * @param soloAttivi  Se true, conta solo gli account con attivo=1.
     * @return          Numero di utenti.
     *
     * @throws AuthorizationException  Se il chiamante non è Admin.
     */
    [[nodiscard]] int64_t contaPerRuolo(std::string_view ruolo,
                                         bool             soloAttivi = true) const;

private:
    // =========================================================================
    // SEZIONE 6.8 — Metodi privati di supporto
    // =========================================================================

    /**
     * @brief Verifica che la sessione corrente sia autenticata.
     * Lancia AuthenticationException se non c'è una sessione attiva.
     */
    void requireAuthenticated() const;

    /**
     * @brief Verifica che il chiamante sia Admin.
     * Lancia AuthorizationException se il ruolo non è Admin.
     * @param operazione  Descrizione dell'operazione (per il messaggio d'errore).
     */
    void requireAdmin(std::string_view operazione) const;

    /**
     * @brief Verifica che il chiamante sia Admin OPPURE stia operando su se stesso.
     *
     * Usato per operazioni "sé stesso o Admin": modifica profilo, lettura dati.
     *
     * @param idTarget    ID dell'utente su cui si vuole operare.
     * @param operazione  Descrizione dell'operazione.
     *
     * @throws AuthorizationException  Se non è né Admin né l'utente stesso.
     */
    void requireAdminOrSelf(int idTarget, std::string_view operazione) const;

    /**
     * @brief Verifica che l'utente con id esista nel DB.
     *
     * @param id  ID da verificare.
     * @throws EntityNotFoundException  Se non esiste nessun utente con quell'ID.
     */
    void requireUtenteEsiste(int id) const;

    /**
     * @brief Verifica che un utente esista E abbia il ruolo specificato.
     *
     * @param id    ID utente.
     * @param ruolo Ruolo atteso ("cliente", "trainer", "nutrizionista").
     * @throws EntityNotFoundException  Se non esiste o ha ruolo diverso.
     */
    void requireUtenteConRuolo(int id, std::string_view ruolo) const;

    /**
     * @brief Verifica l'unicità della nuova email (escludendo l'utente corrente).
     *
     * Necessario per l'UPDATE: una email identica a quella già presente
     * sullo stesso utente non è un errore di duplicazione.
     *
     * @param email     Nuova email da verificare.
     * @param excludeId ID dell'utente che si sta modificando.
     * @throws DuplicateEntryException  Se email già presente su altro utente.
     */
    void verificaEmailUnica(std::string_view email, int excludeId) const;

    /**
     * @brief Verifica l'unicità del nuovo username (escludendo l'utente corrente).
     *
     * @param username  Nuovo username da verificare.
     * @param excludeId ID dell'utente che si sta modificando.
     * @throws DuplicateEntryException  Se username già presente su altro utente.
     */
    void verificaUsernameUnico(std::string_view username, int excludeId) const;

    /**
     * @brief Converte una Row del DB in un UtenteRecord.
     *
     * Helper per evitare duplicazione del mapping campo→struct nei diversi
     * metodi di lettura (trovaPerId, trovaPerEmail, cerca).
     *
     * @param row  Riga risultante da una query su 'utenti'.
     * @return     UtenteRecord popolato.
     * @throws std::runtime_error  Se un campo obbligatorio è assente.
     */
    [[nodiscard]] UtenteRecord rowToUtenteRecord(const Row& row) const;

    /**
     * @brief Converte una Row in ProfiloClienteRecord.
     * @param row  Riga da profili_cliente.
     */
    [[nodiscard]] ProfiloClienteRecord rowToProfiloCliente(const Row& row) const;

    /**
     * @brief Converte una Row in ProfiloProfessionistaRecord.
     * @param row  Riga da profili_professionista.
     */
    [[nodiscard]] ProfiloProfessionistaRecord
        rowToProfiloProfessionista(const Row& row) const;

    // =========================================================================
    // SEZIONE 6.9 — Attributi privati
    // =========================================================================

    DatabaseManager& m_db;  ///< Riferimento non-owned al DatabaseManager.
};

} // namespace pforce
