// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/UserController.cpp
//  Ruolo    : Implementazione del Controller MVC per la gestione utenti.
//             Ogni metodo pubblico segue il pattern:
//               1. Autenticazione (requireAuthenticated)
//               2. Autorizzazione RBAC (requireAdmin / requireAdminOrSelf)
//               3. Validazione input (Validator / sanity check)
//               4. Verifica esistenza entità nel DB
//               5. Query SQL parametrizzata
//               6. Mapping risultato → DTO
//               7. Log audit
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "UserController.h"

#include <algorithm>    // std::transform
#include <cctype>       // std::tolower
#include <sstream>      // std::ostringstream (costruzione query dinamica)
#include <stdexcept>    // std::runtime_error

namespace pforce {

// =============================================================================
// SEZIONE 0 — COSTANTI LOCALI (anonymous namespace)
// =============================================================================

namespace {

constexpr std::string_view CTX = "UserController";

// --------------------------------------------------------------------------
// Query — READ
// --------------------------------------------------------------------------

constexpr std::string_view SQL_SELECT_BASE =
    "SELECT id, email, username, nome, cognome, ruolo, attivo, "
    "       data_registrazione, ultimo_accesso "
    "FROM utenti ";

constexpr std::string_view SQL_FIND_BY_ID =
    "SELECT id, email, username, nome, cognome, ruolo, attivo, "
    "       data_registrazione, ultimo_accesso "
    "FROM utenti WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_FIND_BY_EMAIL =
    "SELECT id, email, username, nome, cognome, ruolo, attivo, "
    "       data_registrazione, ultimo_accesso "
    "FROM utenti WHERE LOWER(email) = LOWER(?) LIMIT 1";

constexpr std::string_view SQL_EXISTS_ID =
    "SELECT 1 FROM utenti WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_ID_RUOLO =
    "SELECT 1 FROM utenti WHERE id = ? AND ruolo = ? LIMIT 1";

constexpr std::string_view SQL_COUNT_PER_RUOLO_ATTIVI =
    "SELECT COUNT(*) FROM utenti WHERE ruolo = ? AND attivo = 1";

constexpr std::string_view SQL_COUNT_PER_RUOLO_TUTTI =
    "SELECT COUNT(*) FROM utenti WHERE ruolo = ?";

// --------------------------------------------------------------------------
// Query — UPDATE anagrafica (campi singoli)
// I campi si aggiornano con query separate per supportare PATCH semantics.
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPDATE_NOME =
    "UPDATE utenti SET nome = ? WHERE id = ?";

constexpr std::string_view SQL_UPDATE_COGNOME =
    "UPDATE utenti SET cognome = ? WHERE id = ?";

constexpr std::string_view SQL_UPDATE_EMAIL =
    "UPDATE utenti SET email = LOWER(?) WHERE id = ?";

constexpr std::string_view SQL_UPDATE_USERNAME =
    "UPDATE utenti SET username = ? WHERE id = ?";

// --------------------------------------------------------------------------
// Query — UPDATE stato account
// --------------------------------------------------------------------------

constexpr std::string_view SQL_DISATTIVA =
    "UPDATE utenti SET attivo = 0 WHERE id = ?";

constexpr std::string_view SQL_RIATTIVA =
    "UPDATE utenti SET attivo = 1 WHERE id = ?";

// --------------------------------------------------------------------------
// Query — READ profili
// --------------------------------------------------------------------------

// CORREZIONE: le colonne originarie (peso_iniziale_kg, obiettivo_principale,
// note) non esistono nello schema reale — vedi il commento su
// ProfiloClienteRecord in UserController.h. Nomi corretti: peso_kg_iniziale,
// id_obiettivo (con LEFT JOIN su obiettivi per il nome leggibile, stesso
// pattern di WorkoutController::SQL_SELECT_PROGRAMMA), note_mediche.
constexpr std::string_view SQL_SELECT_PROFILO_CLIENTE =
    "SELECT pc.id_utente, pc.data_nascita, pc.sesso, pc.altezza_cm, "
    "       pc.peso_kg_iniziale, pc.id_obiettivo, ob.nome AS nome_obiettivo, "
    "       pc.note_mediche "
    "FROM profili_cliente pc "
    "LEFT JOIN obiettivi ob ON ob.id = pc.id_obiettivo "
    "WHERE pc.id_utente = ? LIMIT 1";

constexpr std::string_view SQL_SELECT_PROFILO_PROFESSIONISTA =
    "SELECT id_utente, specializzazione, bio, tariffa_oraria, sito_web "
    "FROM profili_professionista WHERE id_utente = ? LIMIT 1";

// --------------------------------------------------------------------------
// Query — UPDATE profili (UPSERT via REPLACE — SQLite)
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPSERT_PROFILO_CLIENTE =
    "INSERT INTO profili_cliente "
    "    (id_utente, data_nascita, sesso, altezza_cm, peso_kg_iniziale, "
    "     id_obiettivo, note_mediche) "
    "VALUES (?, ?, ?, ?, ?, ?, ?) "
    "ON CONFLICT(id_utente) DO UPDATE SET "
    "    data_nascita     = excluded.data_nascita, "
    "    sesso            = excluded.sesso, "
    "    altezza_cm       = excluded.altezza_cm, "
    "    peso_kg_iniziale = excluded.peso_kg_iniziale, "
    "    id_obiettivo     = excluded.id_obiettivo, "
    "    note_mediche     = excluded.note_mediche";

constexpr std::string_view SQL_UPSERT_PROFILO_PROFESSIONISTA =
    "INSERT INTO profili_professionista "
    "    (id_utente, specializzazione, bio, tariffa_oraria, sito_web) "
    "VALUES (?, ?, ?, ?, ?) "
    "ON CONFLICT(id_utente) DO UPDATE SET "
    "    specializzazione = excluded.specializzazione, "
    "    bio              = excluded.bio, "
    "    tariffa_oraria   = excluded.tariffa_oraria, "
    "    sito_web         = excluded.sito_web";

// --------------------------------------------------------------------------
// Query — unicità per UPDATE (esclude l'utente corrente)
// --------------------------------------------------------------------------

constexpr std::string_view SQL_EXISTS_EMAIL_EXCLUDE =
    "SELECT 1 FROM utenti "
    "WHERE LOWER(email) = LOWER(?) AND id != ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_USERNAME_EXCLUDE =
    "SELECT 1 FROM utenti "
    "WHERE LOWER(username) = LOWER(?) AND id != ? LIMIT 1";

// --------------------------------------------------------------------------
// Helper: normalizzazione string → lowercase
// --------------------------------------------------------------------------

[[nodiscard]] std::string toLower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return out;
}

/** @brief Restituisce il valore di una Row oppure "" se la chiave è assente. */
[[nodiscard]] std::string safeGet(const Row& row, const std::string& key) {
    auto it = row.find(key);
    return (it != row.end()) ? it->second : "";
}

/** @brief Come safeGet, ma lancia se il campo è obbligatorio ed è assente. */
[[nodiscard]] const std::string& requiredGet(const Row& row, const std::string& key) {
    auto it = row.find(key);
    if (it == row.end() || it->second.empty()) {
        throw std::runtime_error(
            "UserController: campo obbligatorio '" + key + "' mancante nella Row.");
    }
    return it->second;
}

} // namespace anonimo


// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

UserController::UserController(DatabaseManager& db)
    : m_db(db)
{
    PFORCE_LOG_INFO(CTX, "UserController istanziato");
}


// =============================================================================
// SEZIONE 2 — READ: trovaPerId
// =============================================================================

std::optional<UtenteRecord> UserController::trovaPerId(int id) const
{
    requireAuthenticated();

    // RBAC: Admin vede tutti; gli altri solo se stessi (o i propri clienti
    // in future versioni — per ora si applica la policy minima).
    requireAdminOrSelf(id, "trovaPerId");

    const Row row = m_db.queryOne(std::string(SQL_FIND_BY_ID),
                                  { std::to_string(id) });

    if (row.empty()) {
        PFORCE_LOG_INFO(CTX, "trovaPerId: utente non trovato", "id=" + std::to_string(id));
        return std::nullopt;
    }

    return rowToUtenteRecord(row);
}


// =============================================================================
// SEZIONE 3 — READ: trovaPerEmail
// =============================================================================

std::optional<UtenteRecord> UserController::trovaPerEmail(std::string_view email) const
{
    requireAuthenticated();
    requireAdmin("trovaPerEmail");

    if (const auto res = Validator::validateEmail(email); !res) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat, res.error, "email",
            std::string(CTX) + "::trovaPerEmail");
    }

    const Row row = m_db.queryOne(std::string(SQL_FIND_BY_EMAIL),
                                  { std::string(email) });

    if (row.empty()) return std::nullopt;

    return rowToUtenteRecord(row);
}


// =============================================================================
// SEZIONE 4 — READ: cerca (query dinamica con filtri opzionali)
//
// La WHERE clause viene costruita in modo incrementale con std::ostringstream.
// Questo è il classico "Specification" / "Query Builder" pattern minimale:
// si evita di avere N overload di metodi SELECT per ogni combinazione di filtri.
//
// Nota di sicurezza: i valori NON sono concatenati nella stringa SQL.
// Vengono aggiunti al vettore 'params' che DatabaseManager::query()
// passa a sqlite3_bind_* — zero rischio di SQL Injection.
// =============================================================================

std::vector<UtenteRecord> UserController::cerca(const FiltroRicercaUtenti& filtro) const
{
    requireAuthenticated();

    // I clienti non possono fare ricerche sull'elenco utenti.
    const auto& session = SessionManager::instance().currentSession();
    if (session.isCliente()) {
        throw makeAuthorizationException(
            "I clienti non possono effettuare ricerche sull'elenco utenti.",
            std::string(CTX) + "::cerca");
    }

    // -------------------------------------------------------------------------
    // Costruzione dinamica della WHERE clause
    // -------------------------------------------------------------------------
    std::ostringstream sql;
    std::vector<std::string> params;

    sql << "SELECT id, email, username, nome, cognome, ruolo, attivo, "
        << "       data_registrazione, ultimo_accesso "
        << "FROM utenti WHERE 1=1 ";

    // 4a. Filtro ruolo
    if (filtro.ruolo.has_value() && !filtro.ruolo->empty()) {
        sql << "AND ruolo = ? ";
        params.push_back(toLower(*filtro.ruolo));
    }

    // 4b. Filtro solo attivi / solo disattivati
    if (filtro.soloAttivi.has_value()) {
        sql << "AND attivo = ? ";
        params.push_back(*filtro.soloAttivi ? "1" : "0");
    }

    // 4c. Testo libero: ricerca su nome, cognome, email, username (LIKE)
    //     Nota: SQLite supporta LIKE case-insensitive solo per ASCII.
    //     Per semplicità usiamo LOWER() su entrambi i lati.
    if (filtro.testoLibero.has_value() && !filtro.testoLibero->empty()) {
        const std::string pattern = "%" + toLower(*filtro.testoLibero) + "%";
        sql << "AND (LOWER(nome) LIKE ? "
            << "  OR LOWER(cognome) LIKE ? "
            << "  OR LOWER(email) LIKE ? "
            << "  OR LOWER(username) LIKE ?) ";
        params.push_back(pattern);
        params.push_back(pattern);
        params.push_back(pattern);
        params.push_back(pattern);
    }

    // 4d. Ordinamento e paginazione
    sql << "ORDER BY cognome ASC, nome ASC "
        << "LIMIT ? OFFSET ?";
    params.push_back(std::to_string(filtro.limite));
    params.push_back(std::to_string(filtro.offset));

    // 4e. Esecuzione query
    const ResultSet rows = m_db.query(sql.str(), params);

    std::vector<UtenteRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToUtenteRecord(row));
    }

    PFORCE_LOG_INFO(CTX, "cerca: " + std::to_string(risultati.size()) + " utenti trovati");
    return risultati;
}


// =============================================================================
// SEZIONE 5 — READ: listaPerRuolo
// =============================================================================

std::vector<UtenteRecord> UserController::listaPerRuolo(std::string_view ruolo) const
{
    requireAuthenticated();
    requireAdmin("listaPerRuolo");

    FiltroRicercaUtenti filtro;
    filtro.ruolo      = std::string(ruolo);
    filtro.soloAttivi = true;
    filtro.limite     = 500;  // limite generoso per listing Admin

    return cerca(filtro);
}


// =============================================================================
// SEZIONE 6 — UPDATE: modificaAnagrafica (PATCH semantics)
//
// Solo i campi non-nullopt vengono aggiornati.
// Ogni campo viene aggiornato con una query UPDATE separata anziché
// costruire un UPDATE con SET dinamici per mantenere query semplici
// e garantire che i trigger (es. trg_utenti_before_update_ruolo)
// ricevano correttamente il vecchio e il nuovo valore.
// =============================================================================

void UserController::modificaAnagrafica(int id, const ModificaAnagraficaInput& input)
{
    requireAuthenticated();
    requireAdminOrSelf(id, "modificaAnagrafica");
    requireUtenteEsiste(id);

    const std::string idStr = std::to_string(id);
    bool algoCambiato = false;

    // -------------------------------------------------------------------------
    // 6a. Modifica nome
    // -------------------------------------------------------------------------
    if (input.nome.has_value()) {
        const std::string& nome = *input.nome;
        if (nome.empty() || nome.size() > 100) {
            throw makeValidationException(
                ValidationErrorCode::EmptyField,
                nome.empty() ? "Il nome non può essere vuoto."
                             : "Il nome non può superare 100 caratteri.",
                "nome", std::string(CTX) + "::modificaAnagrafica");
        }
        m_db.execute(std::string(SQL_UPDATE_NOME), { nome, idStr });
        algoCambiato = true;
        PFORCE_LOG_INFO(CTX, "nome aggiornato", "user_id=" + idStr);
    }

    // -------------------------------------------------------------------------
    // 6b. Modifica cognome
    // -------------------------------------------------------------------------
    if (input.cognome.has_value()) {
        const std::string& cognome = *input.cognome;
        if (cognome.empty() || cognome.size() > 100) {
            throw makeValidationException(
                ValidationErrorCode::EmptyField,
                cognome.empty() ? "Il cognome non può essere vuoto."
                                : "Il cognome non può superare 100 caratteri.",
                "cognome", std::string(CTX) + "::modificaAnagrafica");
        }
        m_db.execute(std::string(SQL_UPDATE_COGNOME), { cognome, idStr });
        algoCambiato = true;
        PFORCE_LOG_INFO(CTX, "cognome aggiornato", "user_id=" + idStr);
    }

    // -------------------------------------------------------------------------
    // 6c. Modifica email (validazione + unicità escludendo se stesso)
    // -------------------------------------------------------------------------
    if (input.email.has_value()) {
        if (const auto res = Validator::validateEmail(*input.email); !res) {
            throw makeValidationException(
                ValidationErrorCode::InvalidFormat, res.error, "email",
                std::string(CTX) + "::modificaAnagrafica");
        }
        verificaEmailUnica(*input.email, id);
        m_db.execute(std::string(SQL_UPDATE_EMAIL), { *input.email, idStr });
        algoCambiato = true;
        PFORCE_LOG_INFO(CTX, "email aggiornata", "user_id=" + idStr);
    }

    // -------------------------------------------------------------------------
    // 6d. Modifica username (validazione + unicità escludendo se stesso)
    // -------------------------------------------------------------------------
    if (input.username.has_value()) {
        if (const auto res = Validator::validateUsername(*input.username); !res) {
            throw makeValidationException(
                ValidationErrorCode::InvalidFormat, res.error, "username",
                std::string(CTX) + "::modificaAnagrafica");
        }
        verificaUsernameUnico(*input.username, id);
        m_db.execute(std::string(SQL_UPDATE_USERNAME), { *input.username, idStr });
        algoCambiato = true;
        PFORCE_LOG_INFO(CTX, "username aggiornato", "user_id=" + idStr);
    }

    if (!algoCambiato) {
        PFORCE_LOG_INFO(CTX, "modificaAnagrafica no-op: nessun campo valorizzato",
                        "user_id=" + idStr);
    }
}


// =============================================================================
// SEZIONE 7 — UPDATE: modificaProfiloCliente
//
// Usa UPSERT (INSERT ... ON CONFLICT DO UPDATE) perché il profilo
// potrebbe non esistere ancora se la registrazione è avvenuta di recente
// senza compilare i dati biometrici.
//
// CORREZIONE: SQL_UPSERT_PROFILO_CLIENTE scrive SEMPRE tutte le colonne
// (i campi non valorizzati diventano NULL) — un vero "full replace", non
// un PATCH, nonostante la doc di questo metodo in UserController.h
// dichiari esplicitamente semantica PATCH ("solo i campi non-nullopt
// vengono aggiornati"). Senza correzione, la pagina Profilo (che invia
// un sottoinsieme di campi da form separati: "Dati fisici" vs "Note
// mediche") avrebbe azzerato silenziosamente gli altri campi ogni volta
// che l'utente salvava una sola sezione — es. salvare solo le note
// mediche avrebbe cancellato data di nascita/sesso/altezza/peso/obiettivo
// già salvati. Fix: leggiamo la riga esistente (se c'è) e la fondiamo con
// i soli campi non-nullopt di `profilo` prima di scrivere, così ogni
// campo omesso dal chiamante mantiene il proprio valore attuale — vera
// semantica PATCH, coerente con la documentazione del metodo.
// =============================================================================

void UserController::modificaProfiloCliente(int                         idCliente,
                                              const ProfiloClienteRecord& profilo)
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();
    // Solo Admin o il cliente stesso possono modificare il proprio profilo.
    if (!session.isCliente() && session.id != idCliente) {
        requireAdmin("modificaProfiloCliente");
    }
    if (session.isCliente() && session.id != idCliente) {
        throw makeAuthorizationException(
            "Un cliente può modificare solo il proprio profilo biometrico.",
            std::string(CTX) + "::modificaProfiloCliente");
    }

    requireUtenteConRuolo(idCliente, "cliente");

    // -------------------------------------------------------------------------
    // Validazione altezza (se valorizzata): range fisiologico 50–250 cm
    // -------------------------------------------------------------------------
    if (profilo.altezzaCm.has_value()) {
        const double h = *profilo.altezzaCm;
        if (h < 50.0 || h > 250.0) {
            throw makeValidationException(
                ValidationErrorCode::OutOfRange,
                "L'altezza deve essere compresa tra 50 e 250 cm.",
                "altezza_cm", std::string(CTX) + "::modificaProfiloCliente");
        }
    }

    // -------------------------------------------------------------------------
    // Validazione peso iniziale (se valorizzato): range 20–500 kg
    // -------------------------------------------------------------------------
    if (profilo.pesoInizialeKg.has_value()) {
        const double p = *profilo.pesoInizialeKg;
        if (p < 20.0 || p > 500.0) {
            throw makeValidationException(
                ValidationErrorCode::OutOfRange,
                "Il peso deve essere compreso tra 20 e 500 kg.",
                "peso_kg_iniziale", std::string(CTX) + "::modificaProfiloCliente");
        }
    }

    // -------------------------------------------------------------------------
    // Validazione note mediche (se valorizzate): CHECK dello schema è
    // LENGTH(note_mediche) <= 2000.
    // -------------------------------------------------------------------------
    if (profilo.noteMediche.has_value() && profilo.noteMediche->size() > 2000) {
        throw makeValidationException(
            ValidationErrorCode::TooLong,
            "Le note mediche non possono superare 2000 caratteri.",
            "note_mediche", std::string(CTX) + "::modificaProfiloCliente");
    }

    // -------------------------------------------------------------------------
    // Merge con la riga esistente (se già compilata) per ottenere una vera
    // semantica PATCH: ogni campo nullopt in `profilo` eredita il valore
    // attualmente salvato invece di essere azzerato dall'UPSERT sottostante,
    // che scrive sempre tutte le colonne — vedi commento in testa alla
    // funzione. profiloCliente() ripete requireAuthenticated()/
    // requireAdminOrSelf() già verificati sopra: ridondante ma innocuo,
    // stesso pattern difensivo già usato altrove nel progetto.
    // -------------------------------------------------------------------------
    const auto esistente = profiloCliente(idCliente);

    ProfiloClienteRecord merged;
    merged.dataNascita    = profilo.dataNascita.has_value()    ? profilo.dataNascita
                           : esistente.has_value()             ? esistente->dataNascita    : std::nullopt;
    merged.sesso          = profilo.sesso.has_value()          ? profilo.sesso
                           : esistente.has_value()             ? esistente->sesso          : std::nullopt;
    merged.altezzaCm      = profilo.altezzaCm.has_value()      ? profilo.altezzaCm
                           : esistente.has_value()             ? esistente->altezzaCm      : std::nullopt;
    merged.pesoInizialeKg = profilo.pesoInizialeKg.has_value() ? profilo.pesoInizialeKg
                           : esistente.has_value()             ? esistente->pesoInizialeKg : std::nullopt;
    merged.idObiettivo    = profilo.idObiettivo.has_value()    ? profilo.idObiettivo
                           : esistente.has_value()             ? esistente->idObiettivo    : std::nullopt;
    merged.noteMediche    = profilo.noteMediche.has_value()    ? profilo.noteMediche
                           : esistente.has_value()             ? esistente->noteMediche    : std::nullopt;

    // -------------------------------------------------------------------------
    // UPSERT — i campi non valorizzati (dopo il merge) vengono passati come
    // stringa vuota, che il DatabaseManager converte in NULL nel binding
    // SQLite.
    // -------------------------------------------------------------------------
    const std::string idStr = std::to_string(idCliente);

    m_db.execute(std::string(SQL_UPSERT_PROFILO_CLIENTE), {
        idStr,
        merged.dataNascita.value_or(""),
        merged.sesso.value_or(""),
        merged.altezzaCm.has_value()
            ? std::to_string(*merged.altezzaCm) : "",
        merged.pesoInizialeKg.has_value()
            ? std::to_string(*merged.pesoInizialeKg) : "",
        merged.idObiettivo.has_value()
            ? std::to_string(*merged.idObiettivo) : "",
        merged.noteMediche.value_or("")
    });

    PFORCE_LOG_INFO(CTX, "Profilo cliente aggiornato", "user_id=" + idStr);
}


// =============================================================================
// SEZIONE 8 — UPDATE: modificaProfiloProfessionista
// =============================================================================

void UserController::modificaProfiloProfessionista(
    int                                idProfessionista,
    const ProfiloProfessionistaRecord& profilo)
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();
    // Trainer e Nutrizionista modificano solo se stessi; Admin tutti.
    if (!session.isCliente()) {
        // Trainer o Nutrizionista: solo se stessi
        if (session.id != idProfessionista) {
            requireAdmin("modificaProfiloProfessionista");
        }
    } else {
        // Cliente: mai autorizzato
        throw makeAuthorizationException(
            "I clienti non possono modificare profili di professionisti.",
            std::string(CTX) + "::modificaProfiloProfessionista");
    }

    // Verifica che l'utente sia trainer o nutrizionista
    const bool isTrainer = m_db.exists(
        std::string(SQL_EXISTS_ID_RUOLO),
        { std::to_string(idProfessionista), "trainer" });
    const bool isNutrizionista = !isTrainer && m_db.exists(
        std::string(SQL_EXISTS_ID_RUOLO),
        { std::to_string(idProfessionista), "nutrizionista" });

    if (!isTrainer && !isNutrizionista) {
        throw EntityNotFoundException(
            "Nessun professionista trovato con l'ID specificato.",
            "id=" + std::to_string(idProfessionista));
    }

    // -------------------------------------------------------------------------
    // Validazione tariffa (se valorizzata): deve essere positiva
    // -------------------------------------------------------------------------
    if (profilo.tariffaOraria.has_value() && *profilo.tariffaOraria < 0.0) {
        throw makeValidationException(
            ValidationErrorCode::OutOfRange,
            "La tariffa oraria non può essere negativa.",
            "tariffa_oraria", std::string(CTX) + "::modificaProfiloProfessionista");
    }

    const std::string idStr = std::to_string(idProfessionista);

    m_db.execute(std::string(SQL_UPSERT_PROFILO_PROFESSIONISTA), {
        idStr,
        profilo.specializzazione.value_or(""),
        profilo.bio.value_or(""),
        profilo.tariffaOraria.has_value()
            ? std::to_string(*profilo.tariffaOraria) : "",
        profilo.sitoWeb.value_or("")
    });

    PFORCE_LOG_INFO(CTX, "Profilo professionista aggiornato", "user_id=" + idStr);
}


// =============================================================================
// SEZIONE 9 — READ: profiloCliente
// =============================================================================

std::optional<ProfiloClienteRecord>
UserController::profiloCliente(int idCliente) const
{
    requireAuthenticated();
    requireAdminOrSelf(idCliente, "profiloCliente");

    const Row row = m_db.queryOne(std::string(SQL_SELECT_PROFILO_CLIENTE),
                                  { std::to_string(idCliente) });

    if (row.empty()) return std::nullopt;
    return rowToProfiloCliente(row);
}


// =============================================================================
// SEZIONE 10 — READ: profiloProfessionista
// =============================================================================

std::optional<ProfiloProfessionistaRecord>
UserController::profiloProfessionista(int idProfessionista) const
{
    requireAuthenticated();
    // Il profilo del professionista è leggibile da tutti gli autenticati
    // (serve ad esempio al cliente per vedere il proprio trainer).

    const Row row = m_db.queryOne(std::string(SQL_SELECT_PROFILO_PROFESSIONISTA),
                                  { std::to_string(idProfessionista) });

    if (row.empty()) return std::nullopt;
    return rowToProfiloProfessionista(row);
}


// =============================================================================
// SEZIONE 11 — UPDATE: disattivaUtente / riattivaUtente
// =============================================================================

void UserController::disattivaUtente(int id)
{
    requireAuthenticated();
    requireAdmin("disattivaUtente");
    requireUtenteEsiste(id);

    // Un Admin non può disattivare se stesso: operazione irreversibile
    // che bloccherebbe l'accesso all'unico Admin.
    const auto& session = SessionManager::instance().currentSession();
    if (session.id == id) {
        throw makeAuthorizationException(
            "Non è possibile disattivare il proprio account.",
            std::string(CTX) + "::disattivaUtente");
    }

    m_db.execute(std::string(SQL_DISATTIVA), { std::to_string(id) });

    // Il trigger trg_utenti_after_softdelete_cascade si occupa di
    // sospendere automaticamente le assegnazioni attive dell'utente.
    PFORCE_LOG_INFO(CTX, "Account disattivato (soft-delete)",
                    "user_id=" + std::to_string(id));
}

void UserController::riattivaUtente(int id)
{
    requireAuthenticated();
    requireAdmin("riattivaUtente");
    requireUtenteEsiste(id);

    m_db.execute(std::string(SQL_RIATTIVA), { std::to_string(id) });

    PFORCE_LOG_INFO(CTX, "Account riattivato", "user_id=" + std::to_string(id));
}


// =============================================================================
// SEZIONE 12 — STATISTICHE: contaPerRuolo
// =============================================================================

int64_t UserController::contaPerRuolo(std::string_view ruolo,
                                        bool             soloAttivi) const
{
    requireAuthenticated();
    requireAdmin("contaPerRuolo");

    const std::string sql = soloAttivi
        ? std::string(SQL_COUNT_PER_RUOLO_ATTIVI)
        : std::string(SQL_COUNT_PER_RUOLO_TUTTI);

    return m_db.count(sql, { std::string(ruolo) });
}


// =============================================================================
// SEZIONE 13 — METODI PRIVATI DI SUPPORTO
// =============================================================================

// -----------------------------------------------------------------------------
// 13.1 — requireAuthenticated
// -----------------------------------------------------------------------------
void UserController::requireAuthenticated() const
{
    if (!SessionManager::instance().isAuthenticated()) {
        throw makeAuthenticationException(
            "Devi effettuare il login per accedere a questa funzione.",
            std::string(CTX));
    }
}

// -----------------------------------------------------------------------------
// 13.2 — requireAdmin
// -----------------------------------------------------------------------------
void UserController::requireAdmin(std::string_view operazione) const
{
    const auto& session = SessionManager::instance().currentSession();
    // In questa architettura il ruolo Admin è gestito come UserRole::Unknown
    // temporaneamente; in v2.0 si espande con UserRole::Admin.
    // Per ora, un controllo sul ruolo "nutrizionista"/"trainer"/"cliente"
    // permette l'accesso Admin solo a chi non è nessuno dei tre ruoli utente.
    // TODO: aggiornare con UserRole::Admin in v2.0.
    if (session.isCliente() || session.isTrainer() || session.isNutrizionista()) {
        throw makeAuthorizationException(
            "Operazione riservata agli amministratori: " + std::string(operazione),
            std::string(CTX));
    }
}

// -----------------------------------------------------------------------------
// 13.3 — requireAdminOrSelf
// -----------------------------------------------------------------------------
void UserController::requireAdminOrSelf(int idTarget, std::string_view operazione) const
{
    const auto& session = SessionManager::instance().currentSession();
    const bool  isSelf  = (session.id == idTarget);
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    if (!isSelf && !isAdmin) {
        throw makeAuthorizationException(
            "Non hai i permessi per eseguire questa operazione su un altro utente: "
            + std::string(operazione),
            std::string(CTX));
    }
}

// -----------------------------------------------------------------------------
// 13.4 — requireUtenteEsiste
// -----------------------------------------------------------------------------
void UserController::requireUtenteEsiste(int id) const
{
    if (!m_db.exists(std::string(SQL_EXISTS_ID), { std::to_string(id) })) {
        throw EntityNotFoundException(
            "Nessun utente trovato con ID " + std::to_string(id) + ".",
            "id=" + std::to_string(id));
    }
}

// -----------------------------------------------------------------------------
// 13.5 — requireUtenteConRuolo
// -----------------------------------------------------------------------------
void UserController::requireUtenteConRuolo(int id, std::string_view ruolo) const
{
    if (!m_db.exists(std::string(SQL_EXISTS_ID_RUOLO),
                     { std::to_string(id), std::string(ruolo) }))
    {
        throw EntityNotFoundException(
            "Nessun utente con ruolo '" + std::string(ruolo) +
            "' trovato con ID " + std::to_string(id) + ".",
            "id=" + std::to_string(id) + " ruolo=" + std::string(ruolo));
    }
}

// -----------------------------------------------------------------------------
// 13.6 — verificaEmailUnica (UPDATE: esclude l'utente corrente)
// -----------------------------------------------------------------------------
void UserController::verificaEmailUnica(std::string_view email, int excludeId) const
{
    if (m_db.exists(std::string(SQL_EXISTS_EMAIL_EXCLUDE),
                    { std::string(email), std::to_string(excludeId) }))
    {
        throw DuplicateEntryException(
            "L'indirizzo email è già in uso da un altro account.",
            "email=" + std::string(email),
            std::string(CTX) + "::verificaEmailUnica");
    }
}

// -----------------------------------------------------------------------------
// 13.7 — verificaUsernameUnico (UPDATE: esclude l'utente corrente)
// -----------------------------------------------------------------------------
void UserController::verificaUsernameUnico(std::string_view username, int excludeId) const
{
    if (m_db.exists(std::string(SQL_EXISTS_USERNAME_EXCLUDE),
                    { std::string(username), std::to_string(excludeId) }))
    {
        throw DuplicateEntryException(
            "Lo username è già in uso da un altro account.",
            "username=" + std::string(username),
            std::string(CTX) + "::verificaUsernameUnico");
    }
}

// =============================================================================
// SEZIONE 14 — MAPPER: Row → DTO
// =============================================================================

// -----------------------------------------------------------------------------
// 14.1 — rowToUtenteRecord
// -----------------------------------------------------------------------------
UtenteRecord UserController::rowToUtenteRecord(const Row& row) const
{
    UtenteRecord r;
    try {
        r.id                  = std::stoi(requiredGet(row, "id"));
        r.email               = requiredGet(row, "email");
        r.username            = safeGet(row, "username");
        r.nome                = requiredGet(row, "nome");
        r.cognome             = requiredGet(row, "cognome");
        r.ruolo               = requiredGet(row, "ruolo");
        r.attivo              = (safeGet(row, "attivo") == "1");
        r.dataRegistrazione   = safeGet(row, "data_registrazione");

        const std::string ua = safeGet(row, "ultimo_accesso");
        if (!ua.empty()) r.ultimoAccesso = ua;

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("UserController::rowToUtenteRecord — ") + ex.what());
    }
    return r;
}

// -----------------------------------------------------------------------------
// 14.2 — rowToProfiloCliente
// -----------------------------------------------------------------------------
ProfiloClienteRecord UserController::rowToProfiloCliente(const Row& row) const
{
    ProfiloClienteRecord p;

    try {
        p.idUtente = std::stoi(requiredGet(row, "id_utente"));
    } catch (...) {
        throw std::runtime_error("rowToProfiloCliente: id_utente non valido.");
    }

    auto setOptStr = [&](std::optional<std::string>& field, const std::string& key) {
        const std::string v = safeGet(row, key);
        if (!v.empty()) field = v;
    };

    auto setOptDbl = [&](std::optional<double>& field, const std::string& key) {
        const std::string v = safeGet(row, key);
        if (!v.empty()) {
            try { field = std::stod(v); } catch (...) { /* campo malformato: ignoriamo */ }
        }
    };

    auto setOptInt = [&](std::optional<int>& field, const std::string& key) {
        const std::string v = safeGet(row, key);
        if (!v.empty()) {
            try { field = std::stoi(v); } catch (...) { /* campo malformato: ignoriamo */ }
        }
    };

    setOptStr(p.dataNascita,     "data_nascita");
    setOptStr(p.sesso,           "sesso");
    setOptDbl(p.altezzaCm,       "altezza_cm");
    setOptDbl(p.pesoInizialeKg,  "peso_kg_iniziale");
    setOptInt(p.idObiettivo,     "id_obiettivo");
    setOptStr(p.nomeObiettivo,   "nome_obiettivo");
    setOptStr(p.noteMediche,     "note_mediche");

    return p;
}

// -----------------------------------------------------------------------------
// 14.3 — rowToProfiloProfessionista
// -----------------------------------------------------------------------------
ProfiloProfessionistaRecord
UserController::rowToProfiloProfessionista(const Row& row) const
{
    ProfiloProfessionistaRecord p;

    try {
        p.idUtente = std::stoi(requiredGet(row, "id_utente"));
    } catch (...) {
        throw std::runtime_error("rowToProfiloProfessionista: id_utente non valido.");
    }

    auto setOptStr = [&](std::optional<std::string>& field, const std::string& key) {
        const std::string v = safeGet(row, key);
        if (!v.empty()) field = v;
    };

    setOptStr(p.specializzazione, "specializzazione");
    setOptStr(p.bio,              "bio");
    setOptStr(p.sitoWeb,          "sito_web");

    const std::string tariffa = safeGet(row, "tariffa_oraria");
    if (!tariffa.empty()) {
        try { p.tariffaOraria = std::stod(tariffa); } catch (...) {}
    }

    return p;
}

} // namespace pforce
