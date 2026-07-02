// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/FeedbackController.cpp
//  Ruolo    : Implementazione del Controller MVC per i feedback di valutazione.
//
//  Punti architetturali chiave:
//
//  1. EXCLUSIVE ARC — gestione in due piani:
//     Piano C++ : FeedbackTarget enum class nel DTO/Model rende impossibile
//                 creare un input con target ambiguo.
//     Piano SQL : le query INSERT passano esattamente uno tra id_programma e
//                 id_piano; l'altro è passato come "" (→ NULL in DatabaseManager).
//                 Il CHECK constraint del DB è la guardia finale.
//
//  2. TRIGGER trg_feedback_before_insert_completato:
//     Il trigger verifica che il cliente abbia un'assegnazione con
//     stato='completato' per il target. Il Controller NON replica questa
//     query: si affida al trigger e intercetta DatabaseConstraintException,
//     legge triggerCode() per fornire il messaggio UI corretto.
//     Questo evita una race condition: la verifica DB è atomica rispetto
//     all'INSERT, quella C++ non lo sarebbe.
//
//  3. FINESTRA DI MODIFICA (7 giorni) — doppia difesa:
//     L1 C++: FeedbackRecord.modificabile (calcolato in rowToFeedbackRecord
//             da Feedback::isModificabile() logica con chrono).
//             Controllato in caricaEVerificaFinestra() PRIMA dell'UPDATE.
//             Vantaggio: messaggio UI dettagliato con giorni rimasti.
//     L2 DB:  trg_feedback_before_update_finestra → RAISE(ABORT,'FEEDBACK_
//             FINESTRA_MODIFICA_SCADUTA'). Catturato come DatabaseConstraintException.
//             Vantaggio: guardia finale per eventuali bypass del Controller.
//
//  4. QUERY DINAMICA in cercaFeedback():
//     Approccio Specification pattern: la WHERE clause è costruita con
//     std::ostringstream + vector<string> params. I valori non vengono
//     mai concatenati nella stringa SQL (→ zero SQL Injection).
//
//  5. RBAC nella visualizzazione:
//     La WHERE incorpora il filtro RBAC: i clienti vedono solo i propri
//     feedback; trainer/nutrizionisti vedono i feedback sui propri target.
//     Non c'è un controllo RBAC separato post-fetch: il filtro è nella query.
//
//  Correzioni applicate rispetto alle versioni precedenti dei Controller:
//    — Nessun parametro inutilizzato nelle funzioni private.
//    — requireClienteOAdmin() usa s.id direttamente senza parametro ridondante.
//    — Tutti i metodi dichiarati nell'header sono effettivamente implementati.
//    — votoAStelle() è usato nel mapper (non dichiarata e mai chiamata).
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "FeedbackController.h"

#include <algorithm>    // std::transform
#include <cctype>       // std::tolower
#include <chrono>       // calcolo finestra modifica
#include <ctime>        // parsing data_feedback
#include <sstream>      // query dinamica
#include <stdexcept>

namespace pforce {

// =============================================================================
// SEZIONE 0 — COSTANTI LOCALI (anonymous namespace)
// =============================================================================

namespace {

constexpr std::string_view CTX = "FeedbackController";

// --------------------------------------------------------------------------
// Query — READ
// --------------------------------------------------------------------------

// SELECT base con JOIN per nomi denormalizzati e titolo target.
// La colonna "titolo_target" è calcolata con COALESCE: prende il titolo
// del programma se presente, altrimenti quello del piano.
constexpr std::string_view SQL_SELECT_FEEDBACK_BASE =
    "SELECT f.id, f.id_cliente, "
    "       (u.nome || ' ' || u.cognome)    AS nome_cliente, "
    "       f.id_programma, f.id_piano, "
    "       COALESCE(pa.titolo, pn.titolo)  AS titolo_target, "
    "       f.voto, f.commento, f.data_feedback "
    "FROM feedback f "
    "JOIN utenti u ON u.id = f.id_cliente "
    "LEFT JOIN programmi_allenamento pa ON pa.id = f.id_programma "
    "LEFT JOIN piani_nutrizionali pn    ON pn.id = f.id_piano ";

constexpr std::string_view SQL_FEEDBACK_BY_ID =
    "SELECT f.id, f.id_cliente, "
    "       (u.nome || ' ' || u.cognome)    AS nome_cliente, "
    "       f.id_programma, f.id_piano, "
    "       COALESCE(pa.titolo, pn.titolo)  AS titolo_target, "
    "       f.voto, f.commento, f.data_feedback "
    "FROM feedback f "
    "JOIN utenti u ON u.id = f.id_cliente "
    "LEFT JOIN programmi_allenamento pa ON pa.id = f.id_programma "
    "LEFT JOIN piani_nutrizionali pn    ON pn.id = f.id_piano "
    "WHERE f.id = ? LIMIT 1";

// --------------------------------------------------------------------------
// Query — EXISTS / verifica unicità
// --------------------------------------------------------------------------

constexpr std::string_view SQL_EXISTS_FEEDBACK =
    "SELECT 1 FROM feedback WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_FEEDBACK_PROGRAMMA =
    "SELECT 1 FROM feedback "
    "WHERE id_cliente = ? AND id_programma = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_FEEDBACK_PIANO =
    "SELECT 1 FROM feedback "
    "WHERE id_cliente = ? AND id_piano = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_PROGRAMMA =
    "SELECT 1 FROM programmi_allenamento WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_PIANO =
    "SELECT 1 FROM piani_nutrizionali WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_GET_OWNER_FEEDBACK =
    "SELECT id_cliente FROM feedback WHERE id = ? LIMIT 1";

// Verifica che il trainer sia il proprietario del programma sul quale esiste feedback
constexpr std::string_view SQL_TRAINER_OWNER_PROGRAMMA =
    "SELECT 1 FROM programmi_allenamento "
    "WHERE id = ? AND id_trainer = ? LIMIT 1";

// Verifica che il nutrizionista sia il proprietario del piano sul quale esiste feedback
constexpr std::string_view SQL_NUTRIZ_OWNER_PIANO =
    "SELECT 1 FROM piani_nutrizionali "
    "WHERE id = ? AND id_nutrizionista = ? LIMIT 1";

// --------------------------------------------------------------------------
// Query — INSERT
// --------------------------------------------------------------------------

// Entrambe le FK nullable sono presenti: il valore "" è mappato a NULL
// da DatabaseManager::bindParameters(). Il CHECK exclusive arc del DB
// garantisce che esattamente una sia valorizzata.
constexpr std::string_view SQL_INSERT_FEEDBACK =
    "INSERT INTO feedback (id_cliente, id_programma, id_piano, voto, commento) "
    "VALUES (?, ?, ?, ?, ?)";

// --------------------------------------------------------------------------
// Query — UPDATE (PATCH semantics)
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPDATE_VOTO =
    "UPDATE feedback SET voto = ? WHERE id = ?";

constexpr std::string_view SQL_UPDATE_COMMENTO =
    "UPDATE feedback SET commento = ? WHERE id = ?";

constexpr std::string_view SQL_UPDATE_COMMENTO_NULL =
    "UPDATE feedback SET commento = NULL WHERE id = ?";

// --------------------------------------------------------------------------
// Query — DELETE
// --------------------------------------------------------------------------

constexpr std::string_view SQL_DELETE_FEEDBACK =
    "DELETE FROM feedback WHERE id = ?";

// --------------------------------------------------------------------------
// Query — RATING AGGREGATO
// --------------------------------------------------------------------------

// Distribuzione per stella e media — tutti in una sola query GROUP BY
constexpr std::string_view SQL_RATING_PROGRAMMA =
    "SELECT COUNT(*) AS num_feedback, "
    "       ROUND(AVG(voto), 2)                   AS media_voti, "
    "       SUM(CASE WHEN voto = 1 THEN 1 ELSE 0 END) AS d1, "
    "       SUM(CASE WHEN voto = 2 THEN 1 ELSE 0 END) AS d2, "
    "       SUM(CASE WHEN voto = 3 THEN 1 ELSE 0 END) AS d3, "
    "       SUM(CASE WHEN voto = 4 THEN 1 ELSE 0 END) AS d4, "
    "       SUM(CASE WHEN voto = 5 THEN 1 ELSE 0 END) AS d5 "
    "FROM feedback WHERE id_programma = ?";

constexpr std::string_view SQL_RATING_PIANO =
    "SELECT COUNT(*) AS num_feedback, "
    "       ROUND(AVG(voto), 2)                   AS media_voti, "
    "       SUM(CASE WHEN voto = 1 THEN 1 ELSE 0 END) AS d1, "
    "       SUM(CASE WHEN voto = 2 THEN 1 ELSE 0 END) AS d2, "
    "       SUM(CASE WHEN voto = 3 THEN 1 ELSE 0 END) AS d3, "
    "       SUM(CASE WHEN voto = 4 THEN 1 ELSE 0 END) AS d4, "
    "       SUM(CASE WHEN voto = 5 THEN 1 ELSE 0 END) AS d5 "
    "FROM feedback WHERE id_piano = ?";

// Titolo del programma (per RatingAggregatoRecord)
constexpr std::string_view SQL_TITOLO_PROGRAMMA =
    "SELECT titolo FROM programmi_allenamento WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_TITOLO_PIANO =
    "SELECT titolo FROM piani_nutrizionali WHERE id = ? LIMIT 1";

// --------------------------------------------------------------------------
// Helpers
// --------------------------------------------------------------------------

[[nodiscard]] std::string safeGet(const Row& row, const std::string& key) {
    const auto it = row.find(key);
    return (it != row.end()) ? it->second : "";
}

[[nodiscard]] const std::string& reqGet(const Row& row, const std::string& key) {
    const auto it = row.find(key);
    if (it == row.end() || it->second.empty())
        throw std::runtime_error(
            "FeedbackController: campo obbligatorio '" + key + "' mancante.");
    return it->second;
}

/**
 * @brief Converte una stringa datetime SQLite ("YYYY-MM-DD HH:MM:SS")
 *        in std::chrono::system_clock::time_point.
 * Usato per calcolare la finestra di modifica lato C++.
 */
[[nodiscard]] std::chrono::system_clock::time_point parseDateTime(
    const std::string& dt) noexcept
{
    std::tm tm{};
    // Formato atteso: "YYYY-MM-DD HH:MM:SS"
    if (std::sscanf(dt.c_str(), "%4d-%2d-%2d %2d:%2d:%2d",
                    &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
                    &tm.tm_hour, &tm.tm_min, &tm.tm_sec) == 6) {
        tm.tm_year -= 1900;
        tm.tm_mon  -= 1;
        tm.tm_isdst = -1;
        const std::time_t t = std::mktime(&tm);
        if (t != -1) return std::chrono::system_clock::from_time_t(t);
    }
    // Fallback: se il parsing fallisce, restituisce epoch (feedback non modificabile)
    return std::chrono::system_clock::time_point{};
}

} // namespace anonimo


// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

FeedbackController::FeedbackController(DatabaseManager& db)
    : m_db(db)
{
    PFORCE_LOG_INFO(CTX, "FeedbackController istanziato");
}


// =============================================================================
// SEZIONE 2 — INSERISCI FEEDBACK
//
// Flusso defense-in-depth:
//   L1 validaInput() → L2 requireClienteOAdmin() + verificaUnicita() →
//   L3 trigger DB (completamento assegnazione) → L4 constraint UNIQUE/CHECK
// =============================================================================

int64_t FeedbackController::inserisciFeedback(const InserisciFeedbackInput& input)
{
    requireAuthenticated();

    // L1: validazione formato
    validaInput(input);

    // L2a: RBAC — solo il cliente stesso o Admin
    requireClienteOAdmin(input.idCliente, "inserisciFeedback");

    // L2b: verifica esistenza del target
    if (input.target == FeedbackTarget::PROGRAMMA) {
        requireProgrammaEsiste(input.idTarget);
    } else {
        requirePianoEsiste(input.idTarget);
    }

    // L2c: verifica unicità (messaggio UI più chiaro del constraint DB)
    verificaUnicita(input.idCliente, input.target, input.idTarget);

    // -----------------------------------------------------------------------
    // INSERT: exclusive arc gestito passando "" per la FK non usata.
    // DatabaseManager::bindParameters() converte "" in NULL SQL.
    // Il CHECK DB garantisce che esattamente una FK sia valorizzata.
    // -----------------------------------------------------------------------
    const std::string idProgramma = (input.target == FeedbackTarget::PROGRAMMA)
                                        ? std::to_string(input.idTarget) : "";
    const std::string idPiano     = (input.target == FeedbackTarget::PIANO)
                                        ? std::to_string(input.idTarget) : "";

    int64_t nuovoId = 0;
    try {
        nuovoId = m_db.insert(std::string(SQL_INSERT_FEEDBACK), {
            std::to_string(input.idCliente),
            idProgramma,
            idPiano,
            std::to_string(input.voto),
            input.commento.value_or("")
        });

    } catch (const DatabaseConstraintException& ex) {
        // -------------------------------------------------------------------
        // L3: intercetta i RAISE dei trigger di validazione completamento
        // -------------------------------------------------------------------
        const std::string& code = ex.triggerCode();

        if (code == "FEEDBACK_PROGRAMMA_NON_COMPLETATO") {
            throw makeAppException(
                "Puoi lasciare un feedback solo sui programmi che hai completato. "
                "Porta a termine il programma prima di recensirlo.",
                code, std::string(CTX) + "::inserisciFeedback");
        }
        if (code == "FEEDBACK_PIANO_NON_COMPLETATO") {
            throw makeAppException(
                "Puoi lasciare un feedback solo sui piani nutrizionali che hai completato. "
                "Porta a termine il piano prima di recensirlo.",
                code, std::string(CTX) + "::inserisciFeedback");
        }

        // L4: constraint UNIQUE (fallthrough dal check L2c per race condition)
        if (code.empty()) {
            const std::string targetLabel =
                (input.target == FeedbackTarget::PROGRAMMA) ? "programma" : "piano";
            throw DuplicateEntryException(
                "Hai già lasciato un feedback su questo " + targetLabel + ".",
                ex.detail(), std::string(CTX) + "::inserisciFeedback");
        }
        throw;
    }

    PFORCE_LOG_INFO(CTX, "Feedback inserito",
                    "id=" + std::to_string(nuovoId) +
                    " cliente=" + std::to_string(input.idCliente) +
                    " target=" + (input.target == FeedbackTarget::PROGRAMMA
                                  ? "programma" : "piano") +
                    "/" + std::to_string(input.idTarget) +
                    " voto=" + std::to_string(input.voto));

    return nuovoId;
}


// =============================================================================
// SEZIONE 3 — MODIFICA FEEDBACK
//
// Doppia difesa sulla finestra di 7 giorni:
//   L1 C++: caricaEVerificaFinestra() usa Feedback::isModificabile()
//   L2 DB:  trg_feedback_before_update_finestra intercettato in catch
// =============================================================================

void FeedbackController::modificaFeedback(const ModificaFeedbackInput& input)
{
    requireAuthenticated();
    requireFeedbackEsiste(input.idFeedback);

    // RBAC: solo il proprietario o Admin
    requireFeedbackAppartiene(input.idFeedback);

    // L1: carica record e verifica finestra di modifica lato C++
    // (dà un messaggio con i giorni rimasti, più chiaro del trigger)
    const FeedbackRecord rec = caricaEVerificaFinestra(input.idFeedback);

    // Validazione nuovi valori
    validaModifica(input);

    const std::string idStr = std::to_string(input.idFeedback);
    bool algoCambiato = false;

    try {
        // -------------------------------------------------------------------
        // PATCH semantics: aggiorna solo i campi valorizzati
        // -------------------------------------------------------------------
        if (input.voto.has_value()) {
            m_db.execute(std::string(SQL_UPDATE_VOTO),
                         { std::to_string(*input.voto), idStr });
            algoCambiato = true;
        }

        if (input.rimuoviCommento) {
            // Imposta commento = NULL esplicitamente
            m_db.execute(std::string(SQL_UPDATE_COMMENTO_NULL), { idStr });
            algoCambiato = true;
        } else if (input.commento.has_value()) {
            m_db.execute(std::string(SQL_UPDATE_COMMENTO),
                         { *input.commento, idStr });
            algoCambiato = true;
        }

    } catch (const DatabaseConstraintException& ex) {
        // -------------------------------------------------------------------
        // L2 DB: trigger trg_feedback_before_update_finestra
        // -------------------------------------------------------------------
        if (ex.triggerCode() == "FEEDBACK_FINESTRA_MODIFICA_SCADUTA") {
            throw makeAppException(
                "La finestra di modifica di " +
                std::to_string(FINESTRA_MODIFICA_GIORNI) +
                " giorni è scaduta. Il feedback non può più essere modificato.",
                ex.triggerCode(),
                std::string(CTX) + "::modificaFeedback");
        }
        throw;
    }

    if (!algoCambiato) {
        PFORCE_LOG_INFO(CTX, "modificaFeedback no-op: nessun campo valorizzato",
                        "id=" + idStr);
        return;
    }

    PFORCE_LOG_INFO(CTX, "Feedback modificato",
                    "id=" + idStr +
                    (input.voto.has_value()
                        ? " nuovo_voto=" + std::to_string(*input.voto) : "") +
                    (input.rimuoviCommento ? " commento=NULL" : "") +
                    (input.commento.has_value() ? " commento=[aggiornato]" : ""));
}


// =============================================================================
// SEZIONE 4 — VISUALIZZA FEEDBACK per ID
// =============================================================================

std::optional<FeedbackRecord>
FeedbackController::feedbackPerId(int idFeedback) const
{
    requireAuthenticated();

    const Row row = m_db.queryOne(std::string(SQL_FEEDBACK_BY_ID),
                                   { std::to_string(idFeedback) });
    if (row.empty()) return std::nullopt;

    FeedbackRecord rec = rowToFeedbackRecord(row);

    // RBAC post-fetch: il chiamante può vedere questo feedback?
    requirePuoLeggere(rec, "feedbackPerId");

    return rec;
}


// =============================================================================
// SEZIONE 5 — CERCA FEEDBACK (query dinamica con RBAC implicito)
// =============================================================================

std::vector<FeedbackRecord>
FeedbackController::cercaFeedback(const FiltroFeedback& filtro) const
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    std::ostringstream       sql;
    std::vector<std::string> params;

    // Header SELECT con JOIN
    sql << "SELECT f.id, f.id_cliente, "
        << "       (u.nome || ' ' || u.cognome)    AS nome_cliente, "
        << "       f.id_programma, f.id_piano, "
        << "       COALESCE(pa.titolo, pn.titolo)  AS titolo_target, "
        << "       f.voto, f.commento, f.data_feedback "
        << "FROM feedback f "
        << "JOIN utenti u ON u.id = f.id_cliente "
        << "LEFT JOIN programmi_allenamento pa ON pa.id = f.id_programma "
        << "LEFT JOIN piani_nutrizionali pn    ON pn.id = f.id_piano "
        << "WHERE 1=1 ";

    // -----------------------------------------------------------------------
    // RBAC incorporato nella WHERE
    // -----------------------------------------------------------------------
    if (session.isCliente()) {
        // Il cliente vede solo i propri feedback
        sql << "AND f.id_cliente = ? ";
        params.push_back(std::to_string(session.id));

    } else if (session.isTrainer()) {
        // Il trainer vede i feedback sui propri programmi
        sql << "AND f.id_programma IN ("
            << "    SELECT id FROM programmi_allenamento "
            << "    WHERE id_trainer = ?) ";
        params.push_back(std::to_string(session.id));

    } else if (session.isNutrizionista() && !isAdmin) {
        // Il nutrizionista vede i feedback sui propri piani
        sql << "AND f.id_piano IN ("
            << "    SELECT id FROM piani_nutrizionali "
            << "    WHERE id_nutrizionista = ?) ";
        params.push_back(std::to_string(session.id));
    }
    // Admin: nessun filtro RBAC aggiuntivo

    // -----------------------------------------------------------------------
    // Filtri opzionali dell'utente
    // -----------------------------------------------------------------------
    if (filtro.idCliente.has_value()) {
        sql << "AND f.id_cliente = ? ";
        params.push_back(std::to_string(*filtro.idCliente));
    }
    if (filtro.target.has_value()) {
        if (*filtro.target == FeedbackTarget::PROGRAMMA) {
            sql << "AND f.id_programma IS NOT NULL ";
        } else {
            sql << "AND f.id_piano IS NOT NULL ";
        }
    }
    if (filtro.idTarget.has_value()) {
        // Filtro per id specifico: controlla entrambe le colonne nullable
        sql << "AND (f.id_programma = ? OR f.id_piano = ?) ";
        params.push_back(std::to_string(*filtro.idTarget));
        params.push_back(std::to_string(*filtro.idTarget));
    }
    if (filtro.votoMin.has_value()) {
        sql << "AND f.voto >= ? ";
        params.push_back(std::to_string(*filtro.votoMin));
    }
    if (filtro.votoMax.has_value()) {
        sql << "AND f.voto <= ? ";
        params.push_back(std::to_string(*filtro.votoMax));
    }

    sql << "ORDER BY f.data_feedback DESC LIMIT ? OFFSET ?";
    params.push_back(std::to_string(filtro.limite));
    params.push_back(std::to_string(filtro.offset));

    const ResultSet rows = m_db.query(sql.str(), params);

    std::vector<FeedbackRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToFeedbackRecord(row));
    }

    PFORCE_LOG_INFO(CTX, "cercaFeedback: " + std::to_string(risultati.size()) + " risultati");
    return risultati;
}


// =============================================================================
// SEZIONE 6 — SHORTCUT DI VISUALIZZAZIONE
// =============================================================================

std::vector<FeedbackRecord>
FeedbackController::feedbackDelCliente(int idCliente) const {
    FiltroFeedback f;
    f.idCliente = idCliente;
    f.limite    = 100;
    return cercaFeedback(f);
}

std::vector<FeedbackRecord>
FeedbackController::feedbackSuProgramma(int idProgramma) const {
    requireAuthenticated();
    // Verifica ownership: solo il trainer proprietario o Admin
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (!isAdmin && s.isTrainer()) {
        if (!m_db.exists(std::string(SQL_TRAINER_OWNER_PROGRAMMA),
                         { std::to_string(idProgramma), std::to_string(s.id) })) {
            throw makeAuthorizationException(
                "Puoi visualizzare i feedback solo dei tuoi programmi.",
                std::string(CTX) + "::feedbackSuProgramma");
        }
    }
    FiltroFeedback f;
    f.target   = FeedbackTarget::PROGRAMMA;
    f.idTarget = idProgramma;
    f.limite   = 200;
    return cercaFeedback(f);
}

std::vector<FeedbackRecord>
FeedbackController::feedbackSuPiano(int idPiano) const {
    requireAuthenticated();
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (!isAdmin && s.isNutrizionista()) {
        if (!m_db.exists(std::string(SQL_NUTRIZ_OWNER_PIANO),
                         { std::to_string(idPiano), std::to_string(s.id) })) {
            throw makeAuthorizationException(
                "Puoi visualizzare i feedback solo dei tuoi piani.",
                std::string(CTX) + "::feedbackSuPiano");
        }
    }
    FiltroFeedback f;
    f.target   = FeedbackTarget::PIANO;
    f.idTarget = idPiano;
    f.limite   = 200;
    return cercaFeedback(f);
}


// =============================================================================
// SEZIONE 7 — RATING AGGREGATO
// =============================================================================

std::optional<RatingAggregatoRecord>
FeedbackController::ratingProgramma(int idProgramma) const
{
    requireAuthenticated();

    const Row rowRating = m_db.queryOne(std::string(SQL_RATING_PROGRAMMA),
                                         { std::to_string(idProgramma) });
    if (rowRating.empty()) return std::nullopt;

    // Se non ci sono feedback, num_feedback è 0 → restituiamo nullopt
    const std::string nf = safeGet(rowRating, "num_feedback");
    int numFeedback = 0;
    try { numFeedback = std::stoi(nf); } catch(...) {}
    if (numFeedback == 0) return std::nullopt;

    // Recupera il titolo del programma per il record
    std::string titolo;
    const Row rowTitolo = m_db.queryOne(std::string(SQL_TITOLO_PROGRAMMA),
                                         { std::to_string(idProgramma) });
    if (!rowTitolo.empty()) titolo = safeGet(rowTitolo, "titolo");

    return rowToRatingAggregato(rowRating, FeedbackTarget::PROGRAMMA,
                                  idProgramma, titolo);
}

std::optional<RatingAggregatoRecord>
FeedbackController::ratingPiano(int idPiano) const
{
    requireAuthenticated();

    const Row rowRating = m_db.queryOne(std::string(SQL_RATING_PIANO),
                                         { std::to_string(idPiano) });
    if (rowRating.empty()) return std::nullopt;

    int numFeedback = 0;
    try { numFeedback = std::stoi(safeGet(rowRating, "num_feedback")); } catch(...) {}
    if (numFeedback == 0) return std::nullopt;

    std::string titolo;
    const Row rowTitolo = m_db.queryOne(std::string(SQL_TITOLO_PIANO),
                                         { std::to_string(idPiano) });
    if (!rowTitolo.empty()) titolo = safeGet(rowTitolo, "titolo");

    return rowToRatingAggregato(rowRating, FeedbackTarget::PIANO, idPiano, titolo);
}


// =============================================================================
// SEZIONE 8 — ELIMINAZIONE (Admin-only)
// =============================================================================

void FeedbackController::eliminaFeedback(int idFeedback, std::string_view motivazione)
{
    requireAuthenticated();
    requireAdmin("eliminaFeedback");
    requireFeedbackEsiste(idFeedback);

    m_db.execute(std::string(SQL_DELETE_FEEDBACK), { std::to_string(idFeedback) });

    PFORCE_LOG_INFO(CTX, "Feedback eliminato da Admin",
                    "id=" + std::to_string(idFeedback) +
                    " admin=" + std::to_string(
                        SessionManager::instance().currentSession().id) +
                    " motivazione=" + std::string(motivazione));
}


// =============================================================================
// SEZIONE 9 — METODI PRIVATI RBAC
// =============================================================================

void FeedbackController::requireAuthenticated() const {
    if (!SessionManager::instance().isAuthenticated())
        throw makeAuthenticationException(
            "Devi effettuare il login per accedere a questa funzione.",
            std::string(CTX));
}

void FeedbackController::requireClienteOAdmin(int              idCliente,
                                               std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (isAdmin) return;

    // Trainer e Nutrizionisti non possono inserire feedback a nome di clienti
    if (!s.isCliente()) {
        throw makeAuthorizationException(
            "Solo i clienti possono lasciare feedback.",
            std::string(CTX) + "::" + std::string(op));
    }
    // Un cliente può operare solo su se stesso
    if (s.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi lasciare feedback solo con il tuo account.",
            std::string(CTX) + "::" + std::string(op));
    }
}

void FeedbackController::requireAdmin(std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (!isAdmin)
        throw makeAuthorizationException(
            "Operazione riservata agli amministratori: " + std::string(op),
            std::string(CTX));
}

void FeedbackController::requirePuoLeggere(const FeedbackRecord& rec,
                                             std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (isAdmin) return;

    if (s.isCliente()) {
        if (s.id != rec.idCliente)
            throw makeAuthorizationException(
                "Puoi visualizzare solo i tuoi feedback.",
                std::string(CTX) + "::" + std::string(op));
        return;
    }
    if (s.isTrainer()) {
        // Il trainer vede feedback solo sui propri programmi
        if (rec.target != FeedbackTarget::PROGRAMMA ||
            !m_db.exists(std::string(SQL_TRAINER_OWNER_PROGRAMMA),
                         { std::to_string(rec.idTarget), std::to_string(s.id) })) {
            throw makeAuthorizationException(
                "Puoi visualizzare i feedback solo sui tuoi programmi.",
                std::string(CTX) + "::" + std::string(op));
        }
        return;
    }
    if (s.isNutrizionista()) {
        if (rec.target != FeedbackTarget::PIANO ||
            !m_db.exists(std::string(SQL_NUTRIZ_OWNER_PIANO),
                         { std::to_string(rec.idTarget), std::to_string(s.id) })) {
            throw makeAuthorizationException(
                "Puoi visualizzare i feedback solo sui tuoi piani.",
                std::string(CTX) + "::" + std::string(op));
        }
    }
}

void FeedbackController::requireFeedbackEsiste(int idFeedback) const {
    if (!m_db.exists(std::string(SQL_EXISTS_FEEDBACK), { std::to_string(idFeedback) }))
        throw EntityNotFoundException(
            "Feedback ID " + std::to_string(idFeedback) + " non trovato.",
            "id=" + std::to_string(idFeedback));
}

void FeedbackController::requireProgrammaEsiste(int idProgramma) const {
    if (!m_db.exists(std::string(SQL_EXISTS_PROGRAMMA), { std::to_string(idProgramma) }))
        throw EntityNotFoundException(
            "Programma ID " + std::to_string(idProgramma) + " non trovato.",
            "id=" + std::to_string(idProgramma));
}

void FeedbackController::requirePianoEsiste(int idPiano) const {
    if (!m_db.exists(std::string(SQL_EXISTS_PIANO), { std::to_string(idPiano) }))
        throw EntityNotFoundException(
            "Piano nutrizionale ID " + std::to_string(idPiano) + " non trovato.",
            "id=" + std::to_string(idPiano));
}

void FeedbackController::requireFeedbackAppartiene(int idFeedback) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (isAdmin) return;

    const Row row = m_db.queryOne(std::string(SQL_GET_OWNER_FEEDBACK),
                                   { std::to_string(idFeedback) });
    int idOwner = 0;
    if (!row.empty()) {
        try { idOwner = std::stoi(safeGet(row, "id_cliente")); } catch(...) {}
    }
    if (idOwner != s.id)
        throw makeAuthorizationException(
            "Non hai i permessi per modificare questo feedback.",
            std::string(CTX) + "::requireFeedbackAppartiene");
}


// =============================================================================
// SEZIONE 10 — VALIDAZIONI INPUT
// =============================================================================

void FeedbackController::validaInput(const InserisciFeedbackInput& input) const {
    if (input.voto < VOTO_MIN || input.voto > VOTO_MAX) {
        throw makeValidationException(
            ValidationErrorCode::OutOfRange,
            "Il voto deve essere compreso tra " + std::to_string(VOTO_MIN) +
            " e " + std::to_string(VOTO_MAX) + ". Ricevuto: " +
            std::to_string(input.voto) + ".",
            "voto", std::string(CTX) + "::inserisciFeedback");
    }
    if (input.commento.has_value() && input.commento->size() > COMMENTO_MAX_LEN) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            "Il commento non può superare " + std::to_string(COMMENTO_MAX_LEN) +
            " caratteri. Lunghezza attuale: " +
            std::to_string(input.commento->size()) + ".",
            "commento", std::string(CTX) + "::inserisciFeedback");
    }
    if (input.idTarget <= 0) {
        throw makeValidationException(
            ValidationErrorCode::EmptyField,
            "Il target del feedback deve essere un ID valido (> 0).",
            "idTarget", std::string(CTX) + "::inserisciFeedback");
    }
    if (input.idCliente <= 0) {
        throw makeValidationException(
            ValidationErrorCode::EmptyField,
            "idCliente deve essere un ID valido (> 0).",
            "idCliente", std::string(CTX) + "::inserisciFeedback");
    }
}

void FeedbackController::validaModifica(const ModificaFeedbackInput& input) const {
    if (input.voto.has_value()) {
        if (*input.voto < VOTO_MIN || *input.voto > VOTO_MAX)
            throw makeValidationException(
                ValidationErrorCode::OutOfRange,
                "Il voto deve essere compreso tra " + std::to_string(VOTO_MIN) +
                " e " + std::to_string(VOTO_MAX) + ".",
                "voto", std::string(CTX) + "::modificaFeedback");
    }
    if (input.commento.has_value() && input.commento->size() > COMMENTO_MAX_LEN) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            "Il commento non può superare " + std::to_string(COMMENTO_MAX_LEN) +
            " caratteri.",
            "commento", std::string(CTX) + "::modificaFeedback");
    }
    // rimuoviCommento e commento non possono essere attivi contemporaneamente
    if (input.rimuoviCommento && input.commento.has_value()) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            "Non è possibile impostare un nuovo commento e rimuoverlo allo stesso tempo.",
            "commento", std::string(CTX) + "::modificaFeedback");
    }
}

void FeedbackController::verificaUnicita(int            idCliente,
                                          FeedbackTarget target,
                                          int            idTarget) const {
    const bool esiste = (target == FeedbackTarget::PROGRAMMA)
        ? m_db.exists(std::string(SQL_EXISTS_FEEDBACK_PROGRAMMA),
                      { std::to_string(idCliente), std::to_string(idTarget) })
        : m_db.exists(std::string(SQL_EXISTS_FEEDBACK_PIANO),
                      { std::to_string(idCliente), std::to_string(idTarget) });

    if (esiste) {
        const std::string label = (target == FeedbackTarget::PROGRAMMA)
                                      ? "programma" : "piano";
        throw DuplicateEntryException(
            "Hai già lasciato un feedback su questo " + label + ". "
            "Puoi modificare il feedback esistente entro 7 giorni dalla pubblicazione.",
            "id_cliente=" + std::to_string(idCliente) +
            " id_target=" + std::to_string(idTarget),
            std::string(CTX) + "::inserisciFeedback");
    }
}


// =============================================================================
// SEZIONE 11 — FINESTRA DI MODIFICA
// =============================================================================

FeedbackRecord
FeedbackController::caricaEVerificaFinestra(int idFeedback) const {
    const Row row = m_db.queryOne(std::string(SQL_FEEDBACK_BY_ID),
                                   { std::to_string(idFeedback) });
    if (row.empty())
        throw EntityNotFoundException(
            "Feedback ID " + std::to_string(idFeedback) + " non trovato.",
            "id=" + std::to_string(idFeedback));

    const FeedbackRecord rec = rowToFeedbackRecord(row);

    // L1: verifica finestra lato C++ (calcolo chrono da data_feedback)
    if (!rec.modificabile) {
        throw makeAppException(
            "La finestra di modifica di " +
            std::to_string(FINESTRA_MODIFICA_GIORNI) +
            " giorni è scaduta. Il feedback è stato pubblicato il " +
            rec.dataFeedback + " e non può più essere modificato.",
            "id=" + std::to_string(idFeedback) +
            " data_feedback=" + rec.dataFeedback,
            std::string(CTX) + "::caricaEVerificaFinestra");
    }

    return rec;
}


// =============================================================================
// SEZIONE 12 — HELPER: votoAStelle
//
// Genera la stringa ★★★☆☆ per un voto 1-5.
// La logica è identica a Feedback::votoToStelle() ma non richiede
// istanziare il Model Feedback (evita dipendenza extra).
// =============================================================================

std::string FeedbackController::votoAStelle(int voto) noexcept {
    std::string out;
    out.reserve(static_cast<std::size_t>(VOTO_MAX) * 3); // 3 byte/char UTF-8
    for (int i = 1; i <= VOTO_MAX; ++i) {
        out += (i <= voto) ? "★" : "☆";
    }
    return out;
}


// =============================================================================
// SEZIONE 13 — MAPPER: Row → DTO
// =============================================================================

FeedbackRecord FeedbackController::rowToFeedbackRecord(const Row& row) const {
    FeedbackRecord r;
    try {
        r.id        = std::stoi(reqGet(row, "id"));
        r.idCliente = std::stoi(reqGet(row, "id_cliente"));
        r.nomeCliente  = safeGet(row, "nome_cliente");
        r.titoloTarget = safeGet(row, "titolo_target");
        r.dataFeedback = safeGet(row, "data_feedback");
        r.voto      = std::stoi(reqGet(row, "voto"));

        // Determina target dall'exclusive arc: id_programma XOR id_piano
        const std::string idProg = safeGet(row, "id_programma");
        const std::string idPian = safeGet(row, "id_piano");
        if (!idProg.empty()) {
            r.target   = FeedbackTarget::PROGRAMMA;
            r.idTarget = std::stoi(idProg);
        } else {
            r.target   = FeedbackTarget::PIANO;
            r.idTarget = idPian.empty() ? 0 : std::stoi(idPian);
        }

        const std::string comm = safeGet(row, "commento");
        if (!comm.empty()) r.commento = comm;

        // Calcolo finestra di modifica in C++ (senza query aggiuntiva)
        const auto dataFb = parseDateTime(r.dataFeedback);
        const auto adesso = std::chrono::system_clock::now();
        using namespace std::chrono;
        const auto eta      = duration_cast<hours>(adesso - dataFb);
        const int  giorniTr = static_cast<int>(eta.count() / 24);
        r.giorniRimasti = std::max(0, FINESTRA_MODIFICA_GIORNI - giorniTr);
        r.modificabile  = (r.giorniRimasti > 0);

        // Stelle per la View
        r.votoStelle = votoAStelle(r.voto);

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("FeedbackController::rowToFeedbackRecord — ") + ex.what());
    }
    return r;
}

RatingAggregatoRecord FeedbackController::rowToRatingAggregato(
    const Row&           row,
    FeedbackTarget       target,
    int                  idTarget,
    const std::string&   titoloTarget) const
{
    RatingAggregatoRecord r;
    r.target      = target;
    r.idTarget    = idTarget;
    r.titoloTarget = titoloTarget;

    auto getInt = [&](const std::string& key) -> int {
        const std::string v = safeGet(row, key);
        if (v.empty()) return 0;
        try { return std::stoi(v); } catch(...) { return 0; }
    };
    auto getDbl = [&](const std::string& key) -> std::optional<double> {
        const std::string v = safeGet(row, key);
        if (v.empty()) return std::nullopt;
        try { return std::stod(v); } catch(...) { return std::nullopt; }
    };

    r.numFeedback = getInt("num_feedback");
    r.mediaVoti   = getDbl("media_voti");
    r.dist1       = getInt("d1");
    r.dist2       = getInt("d2");
    r.dist3       = getInt("d3");
    r.dist4       = getInt("d4");
    r.dist5       = getInt("d5");

    return r;
}

} // namespace pforce
