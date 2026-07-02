// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : services/ProgressController.cpp
//  Ruolo    : Implementazione del Controller per i progressi biometrici.
//
//  Architettura : MVC — Controller Layer (services/)
//  Standard     : C++17
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "ProgressController.h"

#include <cstdio>
#include <ctime>

namespace pforce {

namespace {

constexpr std::string_view CTX = "ProgressController";

// -----------------------------------------------------------------------------
// SQL — Statement parametrizzati (Sezione 4 dello schema: progressi)
// -----------------------------------------------------------------------------

constexpr std::string_view SQL_INSERT_PROGRESSO =
    "INSERT INTO progressi (id_utente, peso_kg, massa_grassa_pct, massa_magra_kg, note) "
    "VALUES (?, ?, ?, ?, ?)";

// Query con sotto-select correlate per gli aggregati da 'sessioni', come
// documentato in ProgressRecord.h: "Totale sessioni COMPLETATA fino alla
// data del record" (qui: fino alla data_misura di ciascuna riga).
constexpr std::string_view SQL_SELECT_STORICO =
    "SELECT p.id, p.id_utente, p.data_misura, p.peso_kg, p.bmi, "
    "       p.massa_grassa_pct, p.massa_magra_kg, p.note, "
    "       (SELECT COUNT(*) FROM sessioni s "
    "         WHERE s.id_cliente = p.id_utente AND s.stato = 'completata' "
    "           AND date(s.data_inizio) <= p.data_misura) AS allenamenti_completati, "
    "       (SELECT COALESCE(SUM(s.durata_sec), 0) FROM sessioni s "
    "         WHERE s.id_cliente = p.id_utente AND s.stato = 'completata' "
    "           AND date(s.data_inizio) <= p.data_misura) AS durata_totale_sec "
    "FROM progressi p "
    "WHERE p.id_utente = ? "
    "ORDER BY p.data_misura ASC";

constexpr std::string_view SQL_SELECT_ULTIMO =
    "SELECT p.id, p.id_utente, p.data_misura, p.peso_kg, p.bmi, "
    "       p.massa_grassa_pct, p.massa_magra_kg, p.note, "
    "       (SELECT COUNT(*) FROM sessioni s "
    "         WHERE s.id_cliente = p.id_utente AND s.stato = 'completata' "
    "           AND date(s.data_inizio) <= p.data_misura) AS allenamenti_completati, "
    "       (SELECT COALESCE(SUM(s.durata_sec), 0) FROM sessioni s "
    "         WHERE s.id_cliente = p.id_utente AND s.stato = 'completata' "
    "           AND date(s.data_inizio) <= p.data_misura) AS durata_totale_sec "
    "FROM progressi p "
    "WHERE p.id_utente = ? "
    "ORDER BY p.data_misura DESC "
    "LIMIT 1";

constexpr std::string_view SQL_SNAPSHOT_SESSIONI =
    "SELECT COUNT(*) AS cnt, COALESCE(SUM(durata_sec), 0) AS tot "
    "FROM sessioni WHERE id_cliente = ? AND stato = 'completata'";

constexpr std::string_view SQL_DELETE_PROGRESSO =
    "DELETE FROM progressi WHERE id = ?";

// MODIFICA: restituisce anche id_utente (non solo un EXISTS) — serve a
// eliminaProgresso() per verificare che il chiamante sia il proprietario
// della misurazione, ora che l'eliminazione non è più riservata al solo Admin.
constexpr std::string_view SQL_GET_PROPRIETARIO_PROGRESSO =
    "SELECT id_utente FROM progressi WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_CLIENTE =
    "SELECT 1 FROM utenti WHERE id = ? AND ruolo = 'cliente' LIMIT 1";

// Pre-check applicativo per il vincolo UNIQUE(id_utente, data_misura):
// non essendo garantito da un trigger con RAISE dedicato, un fallimento a
// livello DB arriverebbe con triggerCode vuoto (non mappabile in
// AppException.cpp). Verificarlo qui PRIMA dell'INSERT permette un
// messaggio d'errore chiaro (vedi AuthController::verificaUnicita per lo
// stesso pattern EXISTS-prima-di-INSERT).
constexpr std::string_view SQL_EXISTS_MISURAZIONE_OGGI =
    "SELECT 1 FROM progressi WHERE id_utente = ? AND data_misura = date('now') LIMIT 1";

constexpr std::string_view SQL_EXISTS_ASSEGNAZIONE_PROGRAMMA =
    "SELECT 1 FROM assegnazioni_programmi "
    "WHERE id_trainer = ? AND id_cliente = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_ASSEGNAZIONE_PIANO =
    "SELECT 1 FROM assegnazioni_piani "
    "WHERE id_nutrizionista = ? AND id_cliente = ? LIMIT 1";

// -----------------------------------------------------------------------------
// Helpers (stesso pattern di safeGet/reqGet usato in FeedbackController.cpp)
// -----------------------------------------------------------------------------

[[nodiscard]] std::string safeGet(const Row& row, const std::string& key) {
    const auto it = row.find(key);
    return (it != row.end()) ? it->second : "";
}

/**
 * @brief Converte "YYYY-MM-DD" (formato data_misura) in time_point.
 * Fallback su epoch se il parsing fallisce (non dovrebbe mai accadere:
 * il CHECK dello schema garantisce il formato).
 */
[[nodiscard]] std::chrono::system_clock::time_point parseData(const std::string& d) noexcept {
    std::tm tm{};
    if (std::sscanf(d.c_str(), "%4d-%2d-%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) == 3) {
        tm.tm_year -= 1900;
        tm.tm_mon  -= 1;
        tm.tm_isdst = -1;
        const std::time_t t = std::mktime(&tm);
        if (t != -1) return std::chrono::system_clock::from_time_t(t);
    }
    return std::chrono::system_clock::time_point{};
}

[[nodiscard]] std::optional<double> parseOptDouble(const std::string& s) {
    if (s.empty()) return std::nullopt;
    return std::stod(s);
}

} // namespace anonimo


// =============================================================================
// COSTRUTTORE
// =============================================================================

ProgressController::ProgressController(DatabaseManager& db) : m_db(db) {}


// =============================================================================
// SEZIONE 1 — registraProgresso
// =============================================================================

int64_t ProgressController::registraProgresso(const RegistraProgressoInput& input) {
    requireAuthenticated();
    requireClienteOAdmin(input.idCliente, "registraProgresso");
    requireClienteEsiste(input.idCliente);

    // -------------------------------------------------------------------
    // L1 — Validazione formale (Validator)
    // -------------------------------------------------------------------
    const auto vPeso = Validator::validatePositiveDouble(
        input.pesoKg, "peso_kg", /*maxValue=*/500.0);
    if (!vPeso.ok)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            vPeso.error, "peso_kg", std::string(CTX));

    if (input.note.has_value() && input.note->size() > 500)
        throw makeValidationException(ValidationErrorCode::TooLong,
            "Le note non possono superare 500 caratteri.",
            "note", std::string(CTX));

    // -------------------------------------------------------------------
    // L2 — Unicità applicativa: al più una misurazione al giorno per
    // cliente (UNIQUE(id_utente, data_misura) nello schema, senza trigger
    // RAISE dedicato — vedi commento su SQL_EXISTS_MISURAZIONE_OGGI).
    // -------------------------------------------------------------------
    if (m_db.exists(std::string(SQL_EXISTS_MISURAZIONE_OGGI), { std::to_string(input.idCliente) })) {
        throw DuplicateEntryException(
            "È già stata registrata una misurazione per oggi. "
            "Riprova domani per aggiungerne una nuova.",
            "cliente=" + std::to_string(input.idCliente),
            std::string(CTX) + "::registraProgresso");
    }

    // -------------------------------------------------------------------
    // L3 — Snapshot aggregato sessioni, calcolato PRIMA dell'INSERT
    // (usato solo per costruire l'oggetto di ritorno lato C++; non è
    // persistito nella tabella progressi, che non ha queste colonne)
    // -------------------------------------------------------------------
    int       allenamenti = 0;
    long long durataSec   = 0;
    calcolaSnapshotSessioni(input.idCliente, allenamenti, durataSec);

    // -------------------------------------------------------------------
    // L4/L5 — INSERT, con i trigger DB come guardia finale
    //   (PROGRESSI_DATA_FUTURA_NON_AMMESSA, _DATA_TROPPO_VECCHIA,
    //    _MASSA_MAGRA_SUPERA_PESO — già mappati in AppException.cpp)
    // -------------------------------------------------------------------
    int64_t newId = 0;
    try {
        newId = m_db.insert(std::string(SQL_INSERT_PROGRESSO), {
            std::to_string(input.idCliente),
            std::to_string(input.pesoKg),
            input.massaGrassaPct.has_value() ? std::to_string(*input.massaGrassaPct) : "",
            input.massaMagraKg.has_value()   ? std::to_string(*input.massaMagraKg)   : "",
            input.note.value_or("")
        });
    } catch (const DatabaseConstraintException& ex) {
        // Traduce il triggerCode nel messaggio utente localizzato già
        // mappato in AppException.cpp (Single Point of Truth dei trigger).
        throw makeConstraintException(ex.triggerCode(), std::string(CTX) + "::registraProgresso");
    }

    PFORCE_LOG_INFO(CTX, "Progresso registrato",
                    "id=" + std::to_string(newId) +
                    " cliente=" + std::to_string(input.idCliente) +
                    " peso=" + std::to_string(input.pesoKg));

    return newId;
}


// =============================================================================
// SEZIONE 2 — storicoProgressi
// =============================================================================

std::vector<ProgressRecord> ProgressController::storicoProgressi(int idCliente) const {
    requireAuthenticated();
    requireClienteEsiste(idCliente);
    requirePuoLeggereStorico(idCliente, "storicoProgressi");

    const ResultSet rows = m_db.query(std::string(SQL_SELECT_STORICO),
                                       { std::to_string(idCliente) });

    std::vector<ProgressRecord> storico;
    storico.reserve(rows.size());
    for (const auto& row : rows) {
        storico.push_back(rigaARecord(row));
    }
    return storico;
}


// =============================================================================
// SEZIONE 3 — ultimoProgresso
// =============================================================================

std::optional<ProgressRecord> ProgressController::ultimoProgresso(int idCliente) const {
    requireAuthenticated();
    requireClienteEsiste(idCliente);
    requirePuoLeggereStorico(idCliente, "ultimoProgresso");

    const Row row = m_db.queryOne(std::string(SQL_SELECT_ULTIMO),
                                   { std::to_string(idCliente) });
    if (row.empty()) return std::nullopt;

    return rigaARecord(row);
}


// =============================================================================
// SEZIONE 4 — eliminaProgresso
// =============================================================================

void ProgressController::eliminaProgresso(int idProgresso) {
    requireAuthenticated();

    // MODIFICA: l'eliminazione non è più riservata al solo Admin — il
    // Cliente proprietario può eliminare una PROPRIA misurazione (es. errore
    // di battitura appena dopo l'inserimento, icona cestino nella View).
    // Recupera id_utente della riga invece del semplice EXISTS di prima,
    // per poter verificare la proprietà.
    const Row row = m_db.queryOne(std::string(SQL_GET_PROPRIETARIO_PROGRESSO),
                                  { std::to_string(idProgresso) });
    if (row.empty()) {
        throw EntityNotFoundException(
            "Progresso ID " + std::to_string(idProgresso) + " non trovato.",
            "id=" + std::to_string(idProgresso));
    }

    int idProprietario = 0;
    try { idProprietario = std::stoi(safeGet(row, "id_utente")); } catch (...) {}

    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());

    if (!isAdmin && (!s.isCliente() || s.id != idProprietario)) {
        throw makeAuthorizationException(
            "Puoi eliminare solo le tue misurazioni.",
            std::string(CTX) + "::eliminaProgresso");
    }

    m_db.execute(std::string(SQL_DELETE_PROGRESSO), { std::to_string(idProgresso) });

    PFORCE_LOG_INFO(CTX, "Progresso eliminato",
                    "id=" + std::to_string(idProgresso) +
                    " da_utente=" + std::to_string(s.id));
}


// =============================================================================
// SEZIONE 5 — METODI PRIVATI: RBAC
// =============================================================================

void ProgressController::requireAuthenticated() const {
    if (!SessionManager::instance().isAuthenticated()) {
        throw makeAuthenticationException(
            "Devi effettuare il login per accedere a questa funzione.",
            std::string(CTX));
    }
}

void ProgressController::requireClienteOAdmin(int idCliente, std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());

    if (isAdmin) return;

    if (!s.isCliente() || s.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi registrare progressi solo per il tuo account.",
            std::string(CTX) + "::" + std::string(op));
    }
}

void ProgressController::requireAdmin(std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (!isAdmin) {
        throw makeAuthorizationException(
            "Operazione riservata agli amministratori: " + std::string(op),
            std::string(CTX));
    }
}

void ProgressController::requirePuoLeggereStorico(int idCliente, std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());

    if (isAdmin) return;

    if (s.isCliente()) {
        if (s.id != idCliente) {
            throw makeAuthorizationException(
                "Puoi visualizzare solo i tuoi progressi.",
                std::string(CTX) + "::" + std::string(op));
        }
        return;
    }

    // Trainer o Nutrizionista: consentito solo se ha (o ha avuto)
    // un'assegnazione verso questo cliente.
    if (!professionistaHaAssegnazioneVerso(s.id, idCliente)) {
        throw makeAuthorizationException(
            "Puoi visualizzare solo i progressi dei tuoi clienti assegnati.",
            std::string(CTX) + "::" + std::string(op));
    }
}

void ProgressController::requireClienteEsiste(int idCliente) const {
    if (!m_db.exists(std::string(SQL_EXISTS_CLIENTE), { std::to_string(idCliente) })) {
        throw EntityNotFoundException(
            "Cliente ID " + std::to_string(idCliente) +
            " non trovato o non ha ruolo 'cliente'.",
            "id=" + std::to_string(idCliente));
    }
}

bool ProgressController::professionistaHaAssegnazioneVerso(int idProfessionista,
                                                             int idCliente) const {
    const auto& s = SessionManager::instance().currentSession();

    if (s.isTrainer()) {
        return m_db.exists(std::string(SQL_EXISTS_ASSEGNAZIONE_PROGRAMMA),
                           { std::to_string(idProfessionista), std::to_string(idCliente) });
    }
    if (s.isNutrizionista()) {
        return m_db.exists(std::string(SQL_EXISTS_ASSEGNAZIONE_PIANO),
                           { std::to_string(idProfessionista), std::to_string(idCliente) });
    }
    return false;
}


// =============================================================================
// SEZIONE 6 — METODI PRIVATI: costruzione dati
// =============================================================================

void ProgressController::calcolaSnapshotSessioni(int idCliente,
                                                  int& allenamentiCompletati,
                                                  long long& durataTotaleSec) const {
    const Row row = m_db.queryOne(std::string(SQL_SNAPSHOT_SESSIONI),
                                   { std::to_string(idCliente) });

    allenamentiCompletati = row.empty() ? 0 : std::stoi(safeGet(row, "cnt"));
    durataTotaleSec       = row.empty() ? 0 : std::stoll(safeGet(row, "tot"));
}

ProgressRecord ProgressController::rigaARecord(const Row& row) const {
    ProgressRecord rec(
        std::stoi(safeGet(row, "id")),
        std::stoi(safeGet(row, "id_utente")),
        parseData(safeGet(row, "data_misura")),
        std::stod(safeGet(row, "peso_kg")),
        parseOptDouble(safeGet(row, "bmi")),
        parseOptDouble(safeGet(row, "massa_grassa_pct")),
        parseOptDouble(safeGet(row, "massa_magra_kg")),
        std::stoi(safeGet(row, "allenamenti_completati")),
        std::stoll(safeGet(row, "durata_totale_sec"))
    );

    const std::string note = safeGet(row, "note");
    if (!note.empty()) rec.setNote(note);

    return rec;
}

} // namespace pforce
