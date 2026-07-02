// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/WorkoutController.cpp
//  Ruolo    : Implementazione del Controller MVC per la gestione dei
//             programmi di allenamento.
//
//  Ogni metodo pubblico segue il pattern difensivo a cinque livelli:
//    1. requireAuthenticated()         — sessione valida
//    2. requireTrainerOrAdmin() / requireOwnerOrAdmin() — RBAC
//    3. validaInput*()                 — Validator + sanity check
//    4. requireEsiste*()               — entità referenziate nel DB
//    5. m_db.withTransaction(...)      — query atomiche
//
//  Note sulle query dinamiche:
//    Le WHERE clause di cercaAllenamenti() e assegnazioniCliente() vengono
//    costruite con std::ostringstream. I valori vanno sempre in `params`
//    (mai concatenati nella stringa SQL) → zero SQL Injection.
//
//  Note sui trigger DB:
//    — trg_programmi_after_update_timestamp: aggiorna data_modifica automaticamente
//      ad ogni UPDATE su programmi_allenamento. Il Controller non deve farlo.
//    — trg_ap_before_insert_unicita_attivo: RAISE(ABORT,'AP_CLIENTE_HA_PROGRAMMA_ATTIVO')
//      se il cliente ha già un programma attivo. Il Controller intercetta
//      DatabaseConstraintException e controlla errmsg per il codice.
//    — trg_programmi_before_delete_attivo: blocca DELETE se esistono assegnazioni
//      attive. (Non esposto qui: eliminazione è fuori scope della specifica.)
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "WorkoutController.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace pforce {

// =============================================================================
// SEZIONE 0 — COSTANTI LOCALI (anonymous namespace)
// =============================================================================

namespace {

constexpr std::string_view CTX = "WorkoutController";

// --------------------------------------------------------------------------
// Livelli validi (whitelist)
// --------------------------------------------------------------------------
constexpr std::string_view LV_PRINCIPIANTE = "principiante";
constexpr std::string_view LV_INTERMEDIO   = "intermedio";
constexpr std::string_view LV_AVANZATO     = "avanzato";

// --------------------------------------------------------------------------
// Query — READ programmi
// --------------------------------------------------------------------------

// SELECT base con JOIN per nome obiettivo e nome trainer.
// LEFT JOIN su v_rating_programmi per includere rating anche se assente.
constexpr std::string_view SQL_SELECT_PROGRAMMA =
    "SELECT pa.id, pa.titolo, pa.descrizione, pa.id_obiettivo, "
    "       ob.nome AS nome_obiettivo, pa.livello, pa.durata_settimane, "
    "       pa.sessioni_settimana, pa.id_trainer, "
    "       (u.nome || ' ' || u.cognome) AS nome_trainer, "
    "       pa.pubblico, pa.data_creazione, pa.data_modifica, "
    "       COALESCE(vr.num_feedback, 0)  AS num_feedback, "
    "       vr.rating_medio, "
    "       COALESCE(cnt.n, 0)            AS num_assegnazioni "
    "FROM programmi_allenamento pa "
    "JOIN utenti u ON u.id = pa.id_trainer "
    "LEFT JOIN obiettivi ob ON ob.id = pa.id_obiettivo "
    "LEFT JOIN v_rating_programmi vr ON vr.id_programma = pa.id "
    "LEFT JOIN ( "
    "    SELECT id_programma, COUNT(*) AS n "
    "    FROM assegnazioni_programmi GROUP BY id_programma "
    ") cnt ON cnt.id_programma = pa.id ";

constexpr std::string_view SQL_SELECT_PROGRAMMA_BY_ID =
    "SELECT pa.id, pa.titolo, pa.descrizione, pa.id_obiettivo, "
    "       ob.nome AS nome_obiettivo, pa.livello, pa.durata_settimane, "
    "       pa.sessioni_settimana, pa.id_trainer, "
    "       (u.nome || ' ' || u.cognome) AS nome_trainer, "
    "       pa.pubblico, pa.data_creazione, pa.data_modifica, "
    "       COALESCE(vr.num_feedback, 0)  AS num_feedback, "
    "       vr.rating_medio, "
    "       COALESCE(cnt.n, 0)            AS num_assegnazioni "
    "FROM programmi_allenamento pa "
    "JOIN utenti u ON u.id = pa.id_trainer "
    "LEFT JOIN obiettivi ob ON ob.id = pa.id_obiettivo "
    "LEFT JOIN v_rating_programmi vr ON vr.id_programma = pa.id "
    "LEFT JOIN ( "
    "    SELECT id_programma, COUNT(*) AS n "
    "    FROM assegnazioni_programmi GROUP BY id_programma "
    ") cnt ON cnt.id_programma = pa.id "
    "WHERE pa.id = ? LIMIT 1";

// SELECT slot con JOIN per nome esercizio, ordinati per settimana/giorno/ordine
constexpr std::string_view SQL_SELECT_SLOTS =
    "SELECT pe.id, pe.id_programma, pe.id_esercizio, e.nome AS nome_esercizio, "
    "       pe.settimana, pe.giorno, pe.ordine, pe.serie, pe.ripetizioni, "
    "       pe.durata_sec, pe.peso_kg, pe.riposo_sec, pe.note "
    "FROM programma_esercizi pe "
    "JOIN esercizi e ON e.id = pe.id_esercizio "
    "WHERE pe.id_programma = ? "
    "ORDER BY pe.settimana ASC, pe.giorno ASC, pe.ordine ASC";

// --------------------------------------------------------------------------
// Query — EXISTS / COUNT
// --------------------------------------------------------------------------

constexpr std::string_view SQL_EXISTS_PROGRAMMA =
    "SELECT 1 FROM programmi_allenamento WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_ESERCIZIO =
    "SELECT 1 FROM esercizi WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_CLIENTE =
    "SELECT 1 FROM utenti WHERE id = ? AND ruolo = 'cliente' LIMIT 1";

constexpr std::string_view SQL_EXISTS_SLOT =
    "SELECT 1 FROM programma_esercizi WHERE id = ? AND id_programma = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_ASSEGNAZIONE =
    "SELECT 1 FROM assegnazioni_programmi WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_GET_TRAINER_PROGRAMMA =
    "SELECT id_trainer FROM programmi_allenamento WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_COUNT_ASSEGNAZIONI_ATTIVE =
    "SELECT COUNT(*) FROM assegnazioni_programmi "
    "WHERE id_programma = ? AND stato = 'attivo'";

constexpr std::string_view SQL_GET_STATO_ASSEGNAZIONE =
    "SELECT stato FROM assegnazioni_programmi WHERE id = ? LIMIT 1";

// --------------------------------------------------------------------------
// Query — INSERT
// --------------------------------------------------------------------------

constexpr std::string_view SQL_INSERT_PROGRAMMA =
    "INSERT INTO programmi_allenamento "
    "    (titolo, descrizione, id_obiettivo, livello, "
    "     durata_settimane, sessioni_settimana, id_trainer, pubblico) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?)";

constexpr std::string_view SQL_INSERT_SLOT =
    "INSERT INTO programma_esercizi "
    "    (id_programma, id_esercizio, settimana, giorno, ordine, "
    "     serie, ripetizioni, durata_sec, peso_kg, riposo_sec, note) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

constexpr std::string_view SQL_INSERT_ASSEGNAZIONE =
    "INSERT INTO assegnazioni_programmi "
    "    (id_programma, id_cliente, id_trainer, data_inizio, data_fine, stato, note) "
    "VALUES (?, ?, ?, ?, ?, 'attivo', ?)";

// --------------------------------------------------------------------------
// Query — UPDATE
// --------------------------------------------------------------------------

// Campi aggiornabili singolarmente (PATCH semantics)
constexpr std::string_view SQL_UPDATE_TITOLO =
    "UPDATE programmi_allenamento SET titolo = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_DESCRIZIONE =
    "UPDATE programmi_allenamento SET descrizione = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_ID_OBIETTIVO =
    "UPDATE programmi_allenamento SET id_obiettivo = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_LIVELLO =
    "UPDATE programmi_allenamento SET livello = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_DURATA =
    "UPDATE programmi_allenamento SET durata_settimane = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_SESSIONI =
    "UPDATE programmi_allenamento SET sessioni_settimana = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_PUBBLICO =
    "UPDATE programmi_allenamento SET pubblico = ? WHERE id = ?";

// UPDATE slot esistente per ID
constexpr std::string_view SQL_UPDATE_SLOT =
    "UPDATE programma_esercizi SET "
    "    settimana   = ?, giorno     = ?, ordine     = ?, "
    "    serie       = ?, ripetizioni = ?, durata_sec = ?, "
    "    peso_kg     = ?, riposo_sec  = ?, note       = ? "
    "WHERE id = ?";

// UPDATE stato assegnazione
constexpr std::string_view SQL_UPDATE_STATO_ASSEGNAZIONE =
    "UPDATE assegnazioni_programmi SET stato = ? WHERE id = ?";

// --------------------------------------------------------------------------
// Query — DELETE slot
// --------------------------------------------------------------------------

constexpr std::string_view SQL_DELETE_SLOT =
    "DELETE FROM programma_esercizi WHERE id = ?";

// --------------------------------------------------------------------------
// Query — assegnazioni cliente
// --------------------------------------------------------------------------

constexpr std::string_view SQL_SELECT_ASSEGNAZIONI_BASE =
    "SELECT ap.id, ap.id_programma, pa.titolo AS titolo_programma, "
    "       ap.id_cliente, (uc.nome || ' ' || uc.cognome) AS nome_cliente, "
    "       ap.id_trainer, (ut.nome || ' ' || ut.cognome) AS nome_trainer, "
    "       ap.data_inizio, ap.data_fine, ap.stato, ap.note, "
    "       COALESCE(s.n, 0) AS num_sessioni_completate "
    "FROM assegnazioni_programmi ap "
    "JOIN programmi_allenamento pa ON pa.id = ap.id_programma "
    "JOIN utenti uc ON uc.id = ap.id_cliente "
    "JOIN utenti ut ON ut.id = ap.id_trainer "
    "LEFT JOIN ( "
    "    SELECT id_assegnazione, COUNT(*) AS n "
    "    FROM sessioni WHERE stato = 'completata' "
    "    GROUP BY id_assegnazione "
    ") s ON s.id_assegnazione = ap.id ";

// --------------------------------------------------------------------------
// AGGIUNTA: Query — sessioni di allenamento live
//
// Le tabelle `sessioni` e `sessione_esercizi` esistevano già nello schema
// (con relativi trigger, vedi pforce_triggers.sql Gruppo 5), ma nessun
// Controller le usava: scheda-oggi, avvio/completamento sessione e log
// serie/ripetizioni erano funzionalità "fantasma" già previste dal DB.
// --------------------------------------------------------------------------

// Assegnazione 'attivo' corrente di un cliente, con la durata (in settimane)
// del programma collegato: serve a schedaOggi() per calcolare la settimana
// del ciclo corrente, e ad avviaSessione() per agganciare la nuova sessione.
constexpr std::string_view SQL_GET_ASSEGNAZIONE_ATTIVA_CLIENTE =
    "SELECT ap.id, ap.id_programma, ap.data_inizio, pa.durata_settimane "
    "FROM assegnazioni_programmi ap "
    "JOIN programmi_allenamento pa ON pa.id = ap.id_programma "
    "WHERE ap.id_cliente = ? AND ap.stato = 'attivo' LIMIT 1";

// Slot del programma per una precisa combinazione settimana/giorno.
constexpr std::string_view SQL_SELECT_SLOTS_GIORNO =
    "SELECT pe.id, pe.id_programma, pe.id_esercizio, e.nome AS nome_esercizio, "
    "       pe.settimana, pe.giorno, pe.ordine, pe.serie, pe.ripetizioni, "
    "       pe.durata_sec, pe.peso_kg, pe.riposo_sec, pe.note "
    "FROM programma_esercizi pe "
    "JOIN esercizi e ON e.id = pe.id_esercizio "
    "WHERE pe.id_programma = ? AND pe.settimana = ? AND pe.giorno = ? "
    "ORDER BY pe.ordine ASC";

constexpr std::string_view SQL_SELECT_SESSIONE_ATTIVA_CLIENTE =
    "SELECT id, id_cliente, id_assegnazione, data_inizio, data_fine, "
    "       durata_sec, calorie_stimate, stato, note_cliente "
    "FROM sessioni WHERE id_cliente = ? AND stato = 'in_corso' LIMIT 1";

constexpr std::string_view SQL_SELECT_SESSIONE_BY_ID =
    "SELECT id, id_cliente, id_assegnazione, data_inizio, data_fine, "
    "       durata_sec, calorie_stimate, stato, note_cliente "
    "FROM sessioni WHERE id = ? LIMIT 1";

// data_inizio/stato hanno DEFAULT lato schema: non li impostiamo mai da qui.
constexpr std::string_view SQL_INSERT_SESSIONE =
    "INSERT INTO sessioni (id_cliente, id_assegnazione) VALUES (?, ?)";

// AGGIORNAMENTO SOLO stato: data_fine/durata_sec sono calcolati dal trigger
// trg_sessioni_after_update_completa. Non vanno mai impostati dal Controller.
constexpr std::string_view SQL_UPDATE_STATO_SESSIONE =
    "UPDATE sessioni SET stato = ? WHERE id = ?";

constexpr std::string_view SQL_UPDATE_SESSIONE_NOTE =
    "UPDATE sessioni SET note_cliente = ? WHERE id = ?";

constexpr std::string_view SQL_SELECT_SESSIONE_ESERCIZI =
    "SELECT se.id, se.id_sessione, se.id_esercizio, e.nome AS nome_esercizio, "
    "       se.ordine, se.serie_eseguite, se.ripetizioni_eff, se.peso_kg_eff, "
    "       se.durata_eff_sec, se.completato "
    "FROM sessione_esercizi se "
    "JOIN esercizi e ON e.id = se.id_esercizio "
    "WHERE se.id_sessione = ? "
    "ORDER BY se.ordine ASC";

// sessione_esercizi non ha FK verso programma_esercizi (decoupling
// deliberato, vedi commento nel .h): l'upsert è identificato da
// (id_sessione, id_esercizio, ordine).
constexpr std::string_view SQL_SELECT_SESSIONE_ESERCIZIO_ID =
    "SELECT id FROM sessione_esercizi "
    "WHERE id_sessione = ? AND id_esercizio = ? AND ordine = ? LIMIT 1";

constexpr std::string_view SQL_INSERT_SESSIONE_ESERCIZIO =
    "INSERT INTO sessione_esercizi "
    "    (id_sessione, id_esercizio, ordine, serie_eseguite, ripetizioni_eff, "
    "     peso_kg_eff, durata_eff_sec, completato) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?)";

constexpr std::string_view SQL_UPDATE_SESSIONE_ESERCIZIO =
    "UPDATE sessione_esercizi SET "
    "    serie_eseguite = ?, ripetizioni_eff = ?, peso_kg_eff = ?, "
    "    durata_eff_sec = ?, completato = ? "
    "WHERE id = ?";

// --------------------------------------------------------------------------
// Helper: safe getter da Row
// --------------------------------------------------------------------------

[[nodiscard]] std::string safeGet(const Row& row, const std::string& key) {
    auto it = row.find(key);
    return (it != row.end()) ? it->second : "";
}

[[nodiscard]] const std::string& reqGet(const Row& row, const std::string& key) {
    auto it = row.find(key);
    if (it == row.end() || it->second.empty())
        throw std::runtime_error("WorkoutController: campo '" + key + "' mancante.");
    return it->second;
}

// --------------------------------------------------------------------------
// Helper: lowercasing
// --------------------------------------------------------------------------

[[nodiscard]] std::string toLower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c){ return std::tolower(c); });
    return out;
}

// --------------------------------------------------------------------------
// Helper: validazione data ISO 8601 YYYY-MM-DD (regex leggera)
// --------------------------------------------------------------------------

[[nodiscard]] bool isDataISO8601(std::string_view s) {
    static const std::regex RE_DATA(R"(\d{4}-\d{2}-\d{2})",
                                     std::regex::ECMAScript | std::regex::optimize);
    return std::regex_match(std::string(s), RE_DATA);
}

// --------------------------------------------------------------------------
// AGGIUNTA: Helper data per schedaOggi() — calcolo settimana/giorno correnti
// del ciclo di allenamento. Nessuna query SQL può farlo in modo portabile
// (stesso problema di non-determinismo di date() già affrontato altrove nel
// progetto), quindi il calcolo avviene qui in C++ con <chrono>/<ctime>.
// --------------------------------------------------------------------------

// Converte "YYYY-MM-DD" in time_point (mezzanotte locale). Ritorna
// epoch (1970-01-01) se il parsing fallisce — non dovrebbe mai succedere
// per dati validati a monte (data_inizio è scritta solo da Controller
// che validano il formato con isDataISO8601()).
[[nodiscard]] std::chrono::system_clock::time_point parseDataSemplice(const std::string& d) {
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

// Giorno della settimana ISO per la data odierna: 1=Lunedì ... 7=Domenica
// (coerente con la convenzione già usata da programma_esercizi.giorno).
[[nodiscard]] int giornoSettimanaOggiISO() {
    const std::time_t now = std::time(nullptr);
    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &now);
#else
    localtime_r(&now, &tmBuf);
#endif
    // std::tm::tm_wday è 0=Domenica...6=Sabato: rimappiamo a 1..7 ISO.
    return (tmBuf.tm_wday == 0) ? 7 : tmBuf.tm_wday;
}

} // namespace anonimo


// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

WorkoutController::WorkoutController(DatabaseManager& db)
    : m_db(db)
{
    PFORCE_LOG_INFO(CTX, "WorkoutController istanziato");
}


// =============================================================================
// SEZIONE 2 — CREA ALLENAMENTO
// =============================================================================

int64_t WorkoutController::creaAllenamento(const CreaAllenamentoInput& input)
{
    requireAuthenticated();
    requireTrainerOrAdmin("creaAllenamento");
    validaInputCreazione(input);

    // Verifica che tutti gli esercizi negli slot esistano
    for (const auto& slot : input.slots) {
        requireEsercizioEsiste(slot.idEsercizio);
    }

    const auto& session = SessionManager::instance().currentSession();
    const int   idTrainer = session.id;

    int64_t nuovoId = 0;

    m_db.withTransaction([&]() {

        // ---------------------------------------------------------------
        // 2a. INSERT programma principale
        // ---------------------------------------------------------------
        nuovoId = m_db.insert(std::string(SQL_INSERT_PROGRAMMA), {
            input.titolo,
            input.descrizione.value_or(""),
            input.idObiettivo.has_value()
                ? std::to_string(*input.idObiettivo) : "",
            toLower(input.livello),
            input.durataSettimane.has_value()
                ? std::to_string(*input.durataSettimane) : "",
            input.sessioniSettimana.has_value()
                ? std::to_string(*input.sessioniSettimana) : "",
            std::to_string(idTrainer),
            input.pubblico ? "1" : "0"
        });

        // ---------------------------------------------------------------
        // 2b. INSERT slot esercizi (se presenti)
        // ---------------------------------------------------------------
        for (const auto& slot : input.slots) {
            inserisciSlot(nuovoId, slot);
        }
    });

    PFORCE_LOG_INFO(CTX, "Programma creato",
                    "id=" + std::to_string(nuovoId) +
                    " titolo=" + input.titolo +
                    " trainer_id=" + std::to_string(idTrainer) +
                    " slots=" + std::to_string(input.slots.size()));

    return nuovoId;
}


// =============================================================================
// SEZIONE 3 — MODIFICA ALLENAMENTO
// =============================================================================

void WorkoutController::modificaAllenamento(int                           idProgramma,
                                              const ModificaAllenamentoInput& input)
{
    requireAuthenticated();
    requireOwnerOrAdmin(idProgramma, "modificaAllenamento");
    validaInputModifica(input);

    // -----------------------------------------------------------------------
    // 3a. Controllo "programma modificabile"
    //     Se ci sono assegnazioni attive, solo Admin può procedere.
    //     Il Trainer vede un messaggio che lo invita a sospendere prima.
    // -----------------------------------------------------------------------
    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    if (!isAdmin) {
        const int64_t attive = m_db.count(
            std::string(SQL_COUNT_ASSEGNAZIONI_ATTIVE),
            { std::to_string(idProgramma) });

        if (attive > 0) {
            throw makeAppException(
                "Il programma ha " + std::to_string(attive) +
                " assegnazione/i attiva/e. "
                "Sospendi o concludi le assegnazioni prima di modificare il programma.",
                "id_programma=" + std::to_string(idProgramma) +
                " assegnazioni_attive=" + std::to_string(attive),
                std::string(CTX) + "::modificaAllenamento");
        }
    }

    // -----------------------------------------------------------------------
    // 3b. Verifica esercizi nuovi slot
    // -----------------------------------------------------------------------
    for (const auto& slot : input.slotsAggiunti) {
        requireEsercizioEsiste(slot.idEsercizio);
    }

    const std::string idStr = std::to_string(idProgramma);

    m_db.withTransaction([&]() {

        // -------------------------------------------------------------------
        // 3c. UPDATE metadati (PATCH: solo campi valorizzati)
        // -------------------------------------------------------------------
        bool algoCambiato = false;

        if (input.titolo.has_value()) {
            if (input.titolo->size() < 3 || input.titolo->size() > 200)
                throw makeValidationException(ValidationErrorCode::InvalidFormat,
                    "Il titolo deve essere tra 3 e 200 caratteri.",
                    "titolo", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_TITOLO), { *input.titolo, idStr });
            algoCambiato = true;
        }
        if (input.descrizione.has_value()) {
            m_db.execute(std::string(SQL_UPDATE_DESCRIZIONE), { *input.descrizione, idStr });
            algoCambiato = true;
        }
        if (input.idObiettivo.has_value()) {
            m_db.execute(std::string(SQL_UPDATE_ID_OBIETTIVO),
                         { std::to_string(*input.idObiettivo), idStr });
            algoCambiato = true;
        }
        if (input.livello.has_value()) {
            const std::string lv = toLower(*input.livello);
            if (lv != LV_PRINCIPIANTE && lv != LV_INTERMEDIO && lv != LV_AVANZATO)
                throw makeValidationException(ValidationErrorCode::InvalidFormat,
                    "Livello non valido. Valori ammessi: principiante, intermedio, avanzato.",
                    "livello", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_LIVELLO), { lv, idStr });
            algoCambiato = true;
        }
        if (input.durataSettimane.has_value()) {
            if (*input.durataSettimane < 1 || *input.durataSettimane > 104)
                throw makeValidationException(ValidationErrorCode::OutOfRange,
                    "La durata deve essere tra 1 e 104 settimane.",
                    "durata_settimane", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_DURATA),
                         { std::to_string(*input.durataSettimane), idStr });
            algoCambiato = true;
        }
        if (input.sessioniSettimana.has_value()) {
            if (*input.sessioniSettimana < 1 || *input.sessioniSettimana > 14)
                throw makeValidationException(ValidationErrorCode::OutOfRange,
                    "Le sessioni settimanali devono essere tra 1 e 14.",
                    "sessioni_settimana", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_SESSIONI),
                         { std::to_string(*input.sessioniSettimana), idStr });
            algoCambiato = true;
        }
        if (input.pubblico.has_value()) {
            m_db.execute(std::string(SQL_UPDATE_PUBBLICO),
                         { *input.pubblico ? "1" : "0", idStr });
            algoCambiato = true;
        }

        // -------------------------------------------------------------------
        // 3d. INSERT slot aggiunti
        // -------------------------------------------------------------------
        for (const auto& slot : input.slotsAggiunti) {
            validaSlot(slot, "slotsAggiunti");
            inserisciSlot(idProgramma, slot);
            algoCambiato = true;
        }

        // -------------------------------------------------------------------
        // 3e. UPDATE slot modificati
        // -------------------------------------------------------------------
        for (const auto& slot : input.slotsModificati) {
            // Verifica che lo slot appartenga a questo programma
            if (!m_db.exists(std::string(SQL_EXISTS_SLOT),
                             { std::to_string(slot.id), idStr })) {
                throw EntityNotFoundException(
                    "Slot ID " + std::to_string(slot.id) +
                    " non trovato nel programma " + idStr + ".",
                    "slot_id=" + std::to_string(slot.id));
            }
            validaSlot(slot, "slotsModificati");
            aggiornaSlot(slot);
            algoCambiato = true;
        }

        // -------------------------------------------------------------------
        // 3f. DELETE slot rimossi
        // -------------------------------------------------------------------
        for (int idSlot : input.slotsRimossi) {
            eliminaSlot(idSlot, idProgramma);
            algoCambiato = true;
        }

        if (!algoCambiato) {
            PFORCE_LOG_INFO(CTX, "modificaAllenamento no-op", "id=" + idStr);
        }
    });

    // Il trigger trg_programmi_after_update_timestamp ha già aggiornato data_modifica.
    PFORCE_LOG_INFO(CTX, "Programma modificato",
                    "id=" + idStr +
                    " slots_add=" + std::to_string(input.slotsAggiunti.size()) +
                    " slots_mod=" + std::to_string(input.slotsModificati.size()) +
                    " slots_del=" + std::to_string(input.slotsRimossi.size()));
}


// =============================================================================
// SEZIONE 4 — ASSEGNA ALLENAMENTO
// =============================================================================

int64_t WorkoutController::assegnaAllenamento(const AssegnaAllenamentoInput& input)
{
    requireAuthenticated();
    requireTrainerOrAdmin("assegnaAllenamento");
    requireProgrammaEsiste(input.idProgramma);
    requireClienteEsiste(input.idCliente);
    requireDataValida(input.dataInizio, "data_inizio");

    if (input.dataFine.has_value()) {
        requireDataValida(*input.dataFine, "data_fine");
        if (*input.dataFine < input.dataInizio) {
            throw makeValidationException(
                ValidationErrorCode::InvalidFormat,
                "La data di fine non può essere precedente alla data di inizio.",
                "data_fine", std::string(CTX) + "::assegnaAllenamento");
        }
    }

    // -----------------------------------------------------------------------
    // 4a. Verifica ownership: il Trainer può assegnare solo propri programmi.
    //     Admin può assegnare qualunque programma.
    // -----------------------------------------------------------------------
    requireOwnerOrAdmin(input.idProgramma, "assegnaAllenamento");

    const auto& session    = SessionManager::instance().currentSession();
    const int   idTrainer  = session.id;

    int64_t nuovaAssegnazioneId = 0;

    try {
        nuovaAssegnazioneId = m_db.insert(std::string(SQL_INSERT_ASSEGNAZIONE), {
            std::to_string(input.idProgramma),
            std::to_string(input.idCliente),
            std::to_string(idTrainer),
            input.dataInizio,
            input.dataFine.value_or(""),
            input.note.value_or("")
        });

    } catch (const DatabaseConstraintException& ex) {
        // -----------------------------------------------------------------------
        // 4b. Intercetta il RAISE del trigger trg_ap_before_insert_unicita_attivo
        //     e converte in messaggio UI appropriato.
        // -----------------------------------------------------------------------
        const std::string msg = ex.detail();
        if (msg.find("AP_CLIENTE_HA_PROGRAMMA_ATTIVO") != std::string::npos) {
            throw makeAppException(
                "Il cliente ha già un programma di allenamento attivo. "
                "Completa o sospendi il programma corrente prima di assegnarne uno nuovo.",
                msg,
                std::string(CTX) + "::assegnaAllenamento");
        }
        if (msg.find("UNIQUE") != std::string::npos) {
            throw makeAppException(
                "Questo programma è già stato assegnato al cliente con la stessa data di inizio.",
                msg,
                std::string(CTX) + "::assegnaAllenamento");
        }
        throw;  // altri errori di constraint: rilancia
    }

    PFORCE_LOG_INFO(CTX, "Programma assegnato",
                    "assegnazione_id=" + std::to_string(nuovaAssegnazioneId) +
                    " programma_id=" + std::to_string(input.idProgramma) +
                    " cliente_id=" + std::to_string(input.idCliente) +
                    " trainer_id=" + std::to_string(idTrainer) +
                    " data_inizio=" + input.dataInizio);

    return nuovaAssegnazioneId;
}


// =============================================================================
// SEZIONE 5 — VISUALIZZA ALLENAMENTO
// =============================================================================

std::optional<WorkoutDettaglio>
WorkoutController::visualizzaAllenamento(int idProgramma) const
{
    requireAuthenticated();

    // -----------------------------------------------------------------------
    // 5a. Recupera i metadati del programma
    // -----------------------------------------------------------------------
    const Row rowProgramma = m_db.queryOne(std::string(SQL_SELECT_PROGRAMMA_BY_ID),
                                           { std::to_string(idProgramma) });

    if (rowProgramma.empty()) {
        PFORCE_LOG_INFO(CTX, "visualizzaAllenamento: programma non trovato",
                        "id=" + std::to_string(idProgramma));
        return std::nullopt;
    }

    const WorkoutRecord record = rowToWorkoutRecord(rowProgramma);

    // -----------------------------------------------------------------------
    // 5b. RBAC sulla visibilità:
    //     — Admin     : sempre visibile
    //     — Trainer   : propri + pubblici altrui
    //     — Cliente   : solo se ha un'assegnazione a questo programma
    //     — Nutr.     : solo se pubblico
    // -----------------------------------------------------------------------
    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    if (!isAdmin) {
        if (session.isCliente()) {
            // Il cliente può vedere il programma solo se gli è assegnato
            const bool assegnato = m_db.exists(
                "SELECT 1 FROM assegnazioni_programmi "
                "WHERE id_cliente = ? AND id_programma = ? LIMIT 1",
                { std::to_string(session.id), std::to_string(idProgramma) });
            if (!assegnato) {
                PFORCE_LOG_INFO(CTX, "visualizzaAllenamento: accesso negato al cliente",
                                "cliente_id=" + std::to_string(session.id) +
                                " programma_id=" + std::to_string(idProgramma));
                return std::nullopt;  // non rivela l'esistenza
            }
        } else if (session.isNutrizionista()) {
            if (!record.pubblico) return std::nullopt;
        } else if (session.isTrainer()) {
            // Trainer vede propri programmi + pubblici altrui
            if (record.idTrainer != session.id && !record.pubblico) {
                return std::nullopt;
            }
        }
    }

    // -----------------------------------------------------------------------
    // 5c. Recupera gli slot (esercizi prescritti) del programma
    // -----------------------------------------------------------------------
    const ResultSet rowsSlots = m_db.query(std::string(SQL_SELECT_SLOTS),
                                            { std::to_string(idProgramma) });

    std::vector<SlotEsercizio> slots;
    slots.reserve(rowsSlots.size());
    for (const auto& row : rowsSlots) {
        slots.push_back(rowToSlotEsercizio(row));
    }

    PFORCE_LOG_INFO(CTX, "Programma visualizzato",
                    "id=" + std::to_string(idProgramma) +
                    " slots=" + std::to_string(slots.size()));

    return WorkoutDettaglio{ record, std::move(slots) };
}


// =============================================================================
// SEZIONE 6 — CERCA ALLENAMENTI (query dinamica con filtri opzionali)
// =============================================================================

std::vector<WorkoutRecord>
WorkoutController::cercaAllenamenti(const FiltroRicercaWorkout& filtro) const
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    std::ostringstream       sql;
    std::vector<std::string> params;

    sql << "SELECT pa.id, pa.titolo, pa.descrizione, pa.id_obiettivo, "
        << "       ob.nome AS nome_obiettivo, pa.livello, pa.durata_settimane, "
        << "       pa.sessioni_settimana, pa.id_trainer, "
        << "       (u.nome || ' ' || u.cognome) AS nome_trainer, "
        << "       pa.pubblico, pa.data_creazione, pa.data_modifica, "
        << "       COALESCE(vr.num_feedback, 0) AS num_feedback, "
        << "       vr.rating_medio, "
        << "       COALESCE(cnt.n, 0) AS num_assegnazioni "
        << "FROM programmi_allenamento pa "
        << "JOIN utenti u ON u.id = pa.id_trainer "
        << "LEFT JOIN obiettivi ob ON ob.id = pa.id_obiettivo "
        << "LEFT JOIN v_rating_programmi vr ON vr.id_programma = pa.id "
        << "LEFT JOIN (SELECT id_programma, COUNT(*) AS n "
        << "           FROM assegnazioni_programmi GROUP BY id_programma) "
        << "       cnt ON cnt.id_programma = pa.id "
        << "WHERE 1=1 ";

    // -----------------------------------------------------------------------
    // RBAC implicito nella WHERE:
    // -----------------------------------------------------------------------
    if (session.isCliente()) {
        // Il cliente vede solo i programmi assegnati a lui
        sql << "AND pa.id IN ("
            << "    SELECT id_programma FROM assegnazioni_programmi "
            << "    WHERE id_cliente = ?) ";
        params.push_back(std::to_string(session.id));

    } else if (session.isNutrizionista()) {
        sql << "AND pa.pubblico = 1 ";

    } else if (session.isTrainer() && !isAdmin) {
        // Trainer: propri + pubblici altrui
        sql << "AND (pa.id_trainer = ? OR pa.pubblico = 1) ";
        params.push_back(std::to_string(session.id));
    }
    // Admin: nessun filtro RBAC aggiuntivo

    // -----------------------------------------------------------------------
    // Filtri opzionali dell'utente
    // -----------------------------------------------------------------------
    if (filtro.livello.has_value()) {
        sql << "AND pa.livello = ? ";
        params.push_back(toLower(*filtro.livello));
    }
    if (filtro.idObiettivo.has_value()) {
        sql << "AND pa.id_obiettivo = ? ";
        params.push_back(std::to_string(*filtro.idObiettivo));
    }
    if (filtro.idTrainer.has_value()) {
        sql << "AND pa.id_trainer = ? ";
        params.push_back(std::to_string(*filtro.idTrainer));
    }
    if (filtro.soloPublici.has_value() && *filtro.soloPublici) {
        sql << "AND pa.pubblico = 1 ";
    }
    if (filtro.testoLibero.has_value() && !filtro.testoLibero->empty()) {
        const std::string pat = "%" + toLower(*filtro.testoLibero) + "%";
        sql << "AND (LOWER(pa.titolo) LIKE ? OR LOWER(pa.descrizione) LIKE ?) ";
        params.push_back(pat);
        params.push_back(pat);
    }

    sql << "ORDER BY pa.data_creazione DESC "
        << "LIMIT ? OFFSET ?";
    params.push_back(std::to_string(filtro.limite));
    params.push_back(std::to_string(filtro.offset));

    const ResultSet rows = m_db.query(sql.str(), params);

    std::vector<WorkoutRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToWorkoutRecord(row));
    }

    PFORCE_LOG_INFO(CTX, "cercaAllenamenti: " + std::to_string(risultati.size()) + " risultati");
    return risultati;
}


// =============================================================================
// SEZIONE 7 — PROGRAMMI DEL TRAINER
// =============================================================================

std::vector<WorkoutRecord>
WorkoutController::programmiDelTrainer(int idTrainer) const
{
    requireAuthenticated();

    FiltroRicercaWorkout filtro;
    filtro.idTrainer = idTrainer;
    filtro.limite    = 200;

    return cercaAllenamenti(filtro);
}


// =============================================================================
// SEZIONE 8 — ASSEGNAZIONI CLIENTE
// =============================================================================

std::vector<AssegnazioneRecord>
WorkoutController::assegnazioniCliente(int idCliente) const
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();

    // Cliente può vedere solo le proprie assegnazioni
    if (session.isCliente() && session.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi visualizzare solo le tue assegnazioni.",
            std::string(CTX) + "::assegnazioniCliente");
    }

    const ResultSet rows = m_db.query(
        std::string(SQL_SELECT_ASSEGNAZIONI_BASE) +
        "WHERE ap.id_cliente = ? "
        "ORDER BY ap.data_inizio DESC",
        { std::to_string(idCliente) });

    std::vector<AssegnazioneRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToAssegnazioneRecord(row));
    }
    return risultati;
}

// AGGIUNTA: vedi doc-comment in WorkoutController.h — direzione inversa di
// assegnazioniCliente() (per trainer invece che per cliente), riusa la
// stessa query base e lo stesso mapper, cambia solo la WHERE clause.
std::vector<AssegnazioneRecord>
WorkoutController::assegnazioniDelTrainer(int idTrainer) const
{
    requireAuthenticated();

    const ResultSet rows = m_db.query(
        std::string(SQL_SELECT_ASSEGNAZIONI_BASE) +
        "WHERE ap.id_trainer = ? "
        "ORDER BY ap.data_inizio DESC",
        { std::to_string(idTrainer) });

    std::vector<AssegnazioneRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToAssegnazioneRecord(row));
    }
    return risultati;
}


// =============================================================================
// SEZIONE 9 — CAMBIA STATO ASSEGNAZIONE
// =============================================================================

void WorkoutController::cambiaStatoAssegnazione(int              idAssegnazione,
                                                 std::string_view nuovoStato)
{
    requireAuthenticated();
    requireTrainerOrAdmin("cambiaStatoAssegnazione");

    if (!m_db.exists(std::string(SQL_EXISTS_ASSEGNAZIONE),
                     { std::to_string(idAssegnazione) })) {
        throw EntityNotFoundException(
            "Assegnazione ID " + std::to_string(idAssegnazione) + " non trovata.",
            "id=" + std::to_string(idAssegnazione));
    }

    // -----------------------------------------------------------------------
    // 9a. Recupera stato attuale per verificare la transizione
    // -----------------------------------------------------------------------
    const Row rowStato = m_db.queryOne(std::string(SQL_GET_STATO_ASSEGNAZIONE),
                                        { std::to_string(idAssegnazione) });
    const std::string statoCorrente = safeGet(rowStato, "stato");

    // -----------------------------------------------------------------------
    // 9b. Matrice di transizioni valide
    // -----------------------------------------------------------------------
    const std::string target = toLower(nuovoStato);

    if (statoCorrente == "completato" || statoCorrente == "annullato") {
        throw makeAppException(
            "L'assegnazione è in stato '" + statoCorrente +
            "' e non può essere modificata.",
            "id=" + std::to_string(idAssegnazione) + " stato=" + statoCorrente,
            std::string(CTX) + "::cambiaStatoAssegnazione");
    }

    // Transizioni permesse: attivo→{completato,sospeso,annullato}  sospeso→{attivo,annullato}
    bool transizioneLecita = false;
    if (statoCorrente == "attivo" &&
        (target == "completato" || target == "sospeso" || target == "annullato"))
        transizioneLecita = true;
    if (statoCorrente == "sospeso" &&
        (target == "attivo" || target == "annullato"))
        transizioneLecita = true;

    if (!transizioneLecita) {
        throw makeAppException(
            "Transizione di stato non permessa: '" + statoCorrente +
            "' → '" + target + "'.",
            "id=" + std::to_string(idAssegnazione),
            std::string(CTX) + "::cambiaStatoAssegnazione");
    }

    m_db.execute(std::string(SQL_UPDATE_STATO_ASSEGNAZIONE),
                 { target, std::to_string(idAssegnazione) });

    PFORCE_LOG_INFO(CTX, "Stato assegnazione modificato",
                    "id=" + std::to_string(idAssegnazione) +
                    " " + statoCorrente + " → " + target);
}


// =============================================================================
// SEZIONE 9b — SESSIONI DI ALLENAMENTO (live)
//
// AGGIUNTA: tabelle e trigger DB per le sessioni esistevano già (vedi
// SEZIONE 0 sopra), ma nessun Controller le esponeva. Le 7 funzioni sotto
// implementano il ciclo completo: scheda del giorno → avvio sessione →
// log serie/ripetizioni per esercizio → completamento/interruzione.
// =============================================================================

std::vector<SlotEsercizio> WorkoutController::schedaOggi(int idCliente) const
{
    requireAuthenticated();
    const auto& session = SessionManager::instance().currentSession();
    if (session.isCliente() && session.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi visualizzare solo la tua scheda del giorno.",
            std::string(CTX) + "::schedaOggi");
    }
    requireClienteEsiste(idCliente);

    const Row rowAssegnazione = m_db.queryOne(std::string(SQL_GET_ASSEGNAZIONE_ATTIVA_CLIENTE),
                                               { std::to_string(idCliente) });
    if (rowAssegnazione.empty()) return {}; // nessun programma attivo assegnato

    int idProgramma = 0;
    try {
        idProgramma = std::stoi(reqGet(rowAssegnazione, "id_programma"));
    } catch (...) {
        return {};
    }

    // ---------------------------------------------------------------------
    // Calcolo settimana/giorno correnti del ciclo, a partire dalla data di
    // inizio dell'assegnazione e dalla durata (in settimane) del programma.
    // Se durata_settimane è NULL si assume un ciclo di 1 settimana ripetuta.
    // ---------------------------------------------------------------------
    const std::string dataInizio = safeGet(rowAssegnazione, "data_inizio");
    int durataSettimane = 1;
    const std::string durStr = safeGet(rowAssegnazione, "durata_settimane");
    if (!durStr.empty()) {
        try { durataSettimane = std::max(1, std::stoi(durStr)); } catch (...) {}
    }

    const auto inizioTp = parseDataSemplice(dataInizio);
    const auto oraTp    = std::chrono::system_clock::now();
    const long long giorniTrascorsi = std::max<long long>(0,
        std::llround(std::chrono::duration<double>(oraTp - inizioTp).count() / 86400.0));

    const int settimanaCorrente = static_cast<int>((giorniTrascorsi / 7) % durataSettimane) + 1;
    const int giornoCorrente    = giornoSettimanaOggiISO();

    const ResultSet rows = m_db.query(std::string(SQL_SELECT_SLOTS_GIORNO), {
        std::to_string(idProgramma),
        std::to_string(settimanaCorrente),
        std::to_string(giornoCorrente),
    });

    std::vector<SlotEsercizio> slots;
    slots.reserve(rows.size());
    for (const auto& row : rows) slots.push_back(rowToSlotEsercizio(row));
    return slots; // vuoto = giorno di riposo (assegnazione attiva ma nessuno slot oggi)
}

std::optional<SessioneRecord> WorkoutController::sessioneAttivaCliente(int idCliente) const
{
    requireAuthenticated();
    const auto& session = SessionManager::instance().currentSession();
    if (session.isCliente() && session.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi visualizzare solo la tua sessione.",
            std::string(CTX) + "::sessioneAttivaCliente");
    }

    const Row row = m_db.queryOne(std::string(SQL_SELECT_SESSIONE_ATTIVA_CLIENTE),
                                  { std::to_string(idCliente) });
    if (row.empty()) return std::nullopt;
    return rowToSessioneRecord(row);
}

int64_t WorkoutController::avviaSessione(int idCliente)
{
    requireAuthenticated();
    const auto& session = SessionManager::instance().currentSession();
    if (session.isCliente() && session.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi avviare solo una sessione a tuo nome.",
            std::string(CTX) + "::avviaSessione");
    }
    requireClienteEsiste(idCliente);

    // id_assegnazione è facoltativo (nullable): se il cliente ha
    // un'assegnazione 'attivo' la agganciamo, altrimenti la sessione
    // resta "libera" (allenamento non pianificato).
    std::string idAssegnazioneParam; // "" -> NULL nel binding
    const Row rowAssegnazione = m_db.queryOne(std::string(SQL_GET_ASSEGNAZIONE_ATTIVA_CLIENTE),
                                               { std::to_string(idCliente) });
    if (!rowAssegnazione.empty()) {
        idAssegnazioneParam = safeGet(rowAssegnazione, "id");
    }

    int64_t nuovaSessioneId = 0;
    try {
        nuovaSessioneId = m_db.insert(std::string(SQL_INSERT_SESSIONE), {
            std::to_string(idCliente),
            idAssegnazioneParam
        });
    } catch (const DatabaseConstraintException& ex) {
        // Intercetta trg_sessioni_before_insert_assegnazione:
        // SESSIONE_CLIENTE_GIA_IN_CORSO / SESSIONE_ASSEGNAZIONE_NON_APPARTIENE_AL_CLIENTE.
        throw makeConstraintException(ex.triggerCode(), std::string(CTX) + "::avviaSessione");
    }

    PFORCE_LOG_INFO(CTX, "Sessione avviata",
                    "id=" + std::to_string(nuovaSessioneId) + " cliente=" + std::to_string(idCliente));
    return nuovaSessioneId;
}

void WorkoutController::registraEsercizioSessione(const RegistraEsercizioSessioneInput& input)
{
    requireProprietarioSessioneOAdmin(input.idSessione, "registraEsercizioSessione");
    requireEsercizioEsiste(input.idEsercizio);

    // Non ha senso loggare esercizi su una sessione già conclusa: qui
    // preveniamo proattivamente invece di affidarci solo al trigger
    // (che su sessione_esercizi non esiste — quella tabella non ha
    // vincoli sullo stato della sessione collegata).
    const Row rowSessione = m_db.queryOne(std::string(SQL_SELECT_SESSIONE_BY_ID),
                                          { std::to_string(input.idSessione) });
    if (safeGet(rowSessione, "stato") != "in_corso") {
        throw makeAppException(
            "Non è possibile registrare esercizi su una sessione non più in corso.",
            "id=" + std::to_string(input.idSessione) + " stato=" + safeGet(rowSessione, "stato"),
            std::string(CTX) + "::registraEsercizioSessione");
    }

    if (input.ordine < 1) {
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "L'ordine deve essere ≥ 1.", "ordine", std::string(CTX) + "::registraEsercizioSessione");
    }
    if (input.serieEseguite < 0 || input.serieEseguite > 50) {
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Le serie eseguite devono essere tra 0 e 50.",
            "serieEseguite", std::string(CTX) + "::registraEsercizioSessione");
    }
    if (input.ripetizioniEff.has_value() && input.ripetizioniEff->size() > 200) {
        throw makeValidationException(ValidationErrorCode::TooLong,
            "Il dettaglio ripetizioni non può superare 200 caratteri.",
            "ripetizioniEff", std::string(CTX) + "::registraEsercizioSessione");
    }
    if (input.pesoKgEff.has_value() && *input.pesoKgEff < 0) {
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Il peso non può essere negativo.",
            "pesoKgEff", std::string(CTX) + "::registraEsercizioSessione");
    }
    if (input.durataEffSec.has_value() && *input.durataEffSec < 0) {
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "La durata non può essere negativa.",
            "durataEffSec", std::string(CTX) + "::registraEsercizioSessione");
    }

    const std::string idSesStr = std::to_string(input.idSessione);
    const std::string idEsStr  = std::to_string(input.idEsercizio);
    const std::string ordStr   = std::to_string(input.ordine);

    // Upsert manuale: sessione_esercizi non ha vincolo UNIQUE dedicato,
    // quindi verifichiamo l'esistenza prima di scegliere INSERT o UPDATE.
    const Row existing = m_db.queryOne(std::string(SQL_SELECT_SESSIONE_ESERCIZIO_ID),
                                       { idSesStr, idEsStr, ordStr });

    const std::vector<std::string> valoriComuni = {
        std::to_string(input.serieEseguite),
        input.ripetizioniEff.value_or(""),
        input.pesoKgEff.has_value()   ? std::to_string(*input.pesoKgEff)   : "",
        input.durataEffSec.has_value() ? std::to_string(*input.durataEffSec) : "",
        input.completato ? "1" : "0",
    };

    if (!existing.empty()) {
        std::vector<std::string> params = valoriComuni;
        params.push_back(safeGet(existing, "id"));
        m_db.execute(std::string(SQL_UPDATE_SESSIONE_ESERCIZIO), params);
    } else {
        std::vector<std::string> params = { idSesStr, idEsStr, ordStr };
        params.insert(params.end(), valoriComuni.begin(), valoriComuni.end());
        (void)m_db.insert(std::string(SQL_INSERT_SESSIONE_ESERCIZIO), params);
    }

    PFORCE_LOG_INFO(CTX, "Esercizio sessione registrato",
                    "sessione=" + idSesStr + " esercizio=" + idEsStr);
}

std::vector<EsercizioSessioneRecord> WorkoutController::eserciziSessione(int idSessione) const
{
    requireProprietarioSessioneOAdmin(idSessione, "eserciziSessione");

    const ResultSet rows = m_db.query(std::string(SQL_SELECT_SESSIONE_ESERCIZI),
                                      { std::to_string(idSessione) });
    std::vector<EsercizioSessioneRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) risultati.push_back(rowToEsercizioSessioneRecord(row));
    return risultati;
}

void WorkoutController::completaSessione(int idSessione, std::optional<std::string> noteCliente)
{
    cambiaStatoSessione(idSessione, "completata", noteCliente);
}

void WorkoutController::interrompiSessione(int idSessione)
{
    cambiaStatoSessione(idSessione, "interrotta", std::nullopt);
}


// =============================================================================
// SEZIONE 10 — METODI PRIVATI DI SUPPORTO
// =============================================================================

// -----------------------------------------------------------------------------
// 10.1 — RBAC helpers
// -----------------------------------------------------------------------------

void WorkoutController::requireAuthenticated() const {
    if (!SessionManager::instance().isAuthenticated()) {
        throw makeAuthenticationException(
            "Devi effettuare il login per accedere a questa funzione.",
            std::string(CTX));
    }
}

void WorkoutController::requireTrainerOrAdmin(std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    if (s.isCliente() || s.isNutrizionista()) {
        throw makeAuthorizationException(
            "Operazione riservata a Trainer e Admin: " + std::string(op),
            std::string(CTX));
    }
}

void WorkoutController::requireOwnerOrAdmin(int idProgramma, std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (isAdmin) return;

    // Recupera il trainer proprietario del programma
    const Row row = m_db.queryOne(std::string(SQL_GET_TRAINER_PROGRAMMA),
                                  { std::to_string(idProgramma) });
    if (row.empty()) {
        throw EntityNotFoundException(
            "Programma ID " + std::to_string(idProgramma) + " non trovato.",
            "id=" + std::to_string(idProgramma));
    }
    int idOwner = 0;
    try { idOwner = std::stoi(safeGet(row, "id_trainer")); } catch(...) {}

    if (s.id != idOwner) {
        throw makeAuthorizationException(
            "Non sei il Trainer proprietario di questo programma: " + std::string(op),
            std::string(CTX));
    }
}

int WorkoutController::requireProprietarioSessioneOAdmin(int idSessione, std::string_view op) const {
    requireAuthenticated();

    const Row row = m_db.queryOne(std::string(SQL_SELECT_SESSIONE_BY_ID),
                                  { std::to_string(idSessione) });
    if (row.empty()) {
        throw EntityNotFoundException(
            "Sessione ID " + std::to_string(idSessione) + " non trovata.",
            "id=" + std::to_string(idSessione));
    }

    int idProprietario = 0;
    try { idProprietario = std::stoi(reqGet(row, "id_cliente")); } catch (...) {}

    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (!isAdmin && s.id != idProprietario) {
        throw makeAuthorizationException(
            "Questa sessione non ti appartiene: " + std::string(op),
            std::string(CTX));
    }

    return idProprietario;
}

// AGGIUNTA: implementazione condivisa di completaSessione()/interrompiSessione().
// Aggiorna SOLO la colonna `stato` (+ note_cliente se fornite): data_fine e
// durata_sec sono calcolati automaticamente da trg_sessioni_after_update_completa,
// il Controller non li deve mai toccare. trg_sessioni_before_update_stato valida
// la transizione (SESSIONE_STATO_FINALE_NON_MODIFICABILE / _TRANSIZIONE_NON_VALIDA).
void WorkoutController::cambiaStatoSessione(int idSessione, std::string_view nuovoStato,
                                             const std::optional<std::string>& noteCliente) {
    requireProprietarioSessioneOAdmin(idSessione, "cambiaStatoSessione");

    if (noteCliente.has_value() && noteCliente->size() > 1000) {
        throw makeValidationException(ValidationErrorCode::TooLong,
            "Le note sulla sessione non possono superare 1000 caratteri.",
            "noteCliente", std::string(CTX) + "::cambiaStatoSessione");
    }

    const std::string idStr = std::to_string(idSessione);

    try {
        m_db.withTransaction([&]() {
            if (noteCliente.has_value()) {
                m_db.execute(std::string(SQL_UPDATE_SESSIONE_NOTE), { *noteCliente, idStr });
            }
            m_db.execute(std::string(SQL_UPDATE_STATO_SESSIONE), { std::string(nuovoStato), idStr });
        });
    } catch (const DatabaseConstraintException& ex) {
        throw makeConstraintException(ex.triggerCode(), std::string(CTX) + "::cambiaStatoSessione");
    }

    PFORCE_LOG_INFO(CTX, "Stato sessione aggiornato",
                    "id=" + idStr + " stato=" + std::string(nuovoStato));
}

// -----------------------------------------------------------------------------
// 10.2 — Existence checkers
// -----------------------------------------------------------------------------

void WorkoutController::requireProgrammaEsiste(int idProgramma) const {
    if (!m_db.exists(std::string(SQL_EXISTS_PROGRAMMA), { std::to_string(idProgramma) }))
        throw EntityNotFoundException(
            "Programma ID " + std::to_string(idProgramma) + " non trovato.",
            "id=" + std::to_string(idProgramma));
}

void WorkoutController::requireClienteEsiste(int idCliente) const {
    if (!m_db.exists(std::string(SQL_EXISTS_CLIENTE), { std::to_string(idCliente) }))
        throw EntityNotFoundException(
            "Cliente ID " + std::to_string(idCliente) +
            " non trovato o non ha ruolo 'cliente'.",
            "id=" + std::to_string(idCliente));
}

void WorkoutController::requireEsercizioEsiste(int idEsercizio) const {
    if (!m_db.exists(std::string(SQL_EXISTS_ESERCIZIO), { std::to_string(idEsercizio) }))
        throw EntityNotFoundException(
            "Esercizio ID " + std::to_string(idEsercizio) + " non trovato nella libreria.",
            "id=" + std::to_string(idEsercizio));
}

void WorkoutController::requireDataValida(std::string_view data,
                                           std::string_view campo) const {
    if (!isDataISO8601(data)) {
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            "La data '" + std::string(data) +
            "' non è nel formato richiesto YYYY-MM-DD.",
            std::string(campo),
            std::string(CTX));
    }
}

// -----------------------------------------------------------------------------
// 10.3 — Validazione input
// -----------------------------------------------------------------------------

void WorkoutController::validaInputCreazione(const CreaAllenamentoInput& input) const {
    if (input.titolo.size() < 3 || input.titolo.size() > 200) {
        throw makeValidationException(ValidationErrorCode::InvalidFormat,
            "Il titolo deve essere tra 3 e 200 caratteri.",
            "titolo", std::string(CTX));
    }
    const std::string lv = toLower(input.livello);
    if (lv != LV_PRINCIPIANTE && lv != LV_INTERMEDIO && lv != LV_AVANZATO) {
        throw makeValidationException(ValidationErrorCode::InvalidFormat,
            "Livello non valido. Valori ammessi: principiante, intermedio, avanzato.",
            "livello", std::string(CTX));
    }
    if (input.durataSettimane.has_value() &&
        (*input.durataSettimane < 1 || *input.durataSettimane > 104)) {
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "La durata deve essere tra 1 e 104 settimane.",
            "durata_settimane", std::string(CTX));
    }
    if (input.sessioniSettimana.has_value() &&
        (*input.sessioniSettimana < 1 || *input.sessioniSettimana > 14)) {
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Le sessioni settimanali devono essere tra 1 e 14.",
            "sessioni_settimana", std::string(CTX));
    }
    for (const auto& slot : input.slots) {
        validaSlot(slot, "slots");
    }
}

void WorkoutController::validaInputModifica(const ModificaAllenamentoInput& input) const {
    for (const auto& slot : input.slotsAggiunti)   validaSlot(slot, "slotsAggiunti");
    for (const auto& slot : input.slotsModificati) validaSlot(slot, "slotsModificati");
}

void WorkoutController::validaSlot(const SlotEsercizio& slot,
                                    std::string_view contesto) const {
    if (slot.idEsercizio <= 0)
        throw makeValidationException(ValidationErrorCode::EmptyField,
            "idEsercizio deve essere un ID positivo.",
            std::string(contesto) + ".idEsercizio", std::string(CTX));
    if (slot.settimana < 1)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "La settimana deve essere ≥ 1.",
            std::string(contesto) + ".settimana", std::string(CTX));
    if (slot.giorno < 1 || slot.giorno > 7)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Il giorno deve essere tra 1 (Lunedì) e 7 (Domenica).",
            std::string(contesto) + ".giorno", std::string(CTX));
    if (slot.ordine < 1)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "L'ordine deve essere ≥ 1.",
            std::string(contesto) + ".ordine", std::string(CTX));
    if (slot.serie < 1 || slot.serie > 20)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Le serie devono essere tra 1 e 20.",
            std::string(contesto) + ".serie", std::string(CTX));
    if (slot.ripetizioni.has_value() &&
        (*slot.ripetizioni < 1 || *slot.ripetizioni > 200))
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Le ripetizioni devono essere tra 1 e 200.",
            std::string(contesto) + ".ripetizioni", std::string(CTX));
}

// -----------------------------------------------------------------------------
// 10.4 — Operazioni su slot
// -----------------------------------------------------------------------------

void WorkoutController::inserisciSlot(int64_t idProgramma, const SlotEsercizio& slot) {
    (void)m_db.insert(std::string(SQL_INSERT_SLOT), {
        std::to_string(idProgramma),
        std::to_string(slot.idEsercizio),
        std::to_string(slot.settimana),
        std::to_string(slot.giorno),
        std::to_string(slot.ordine),
        std::to_string(slot.serie),
        slot.ripetizioni.has_value() ? std::to_string(*slot.ripetizioni) : "",
        slot.durataSec.has_value()   ? std::to_string(*slot.durataSec)   : "",
        slot.pesoKg.has_value()      ? std::to_string(*slot.pesoKg)      : "",
        std::to_string(slot.riposoSec),
        slot.note.value_or("")
    });
}

void WorkoutController::aggiornaSlot(const SlotEsercizio& slot) {
    m_db.execute(std::string(SQL_UPDATE_SLOT), {
        std::to_string(slot.settimana),
        std::to_string(slot.giorno),
        std::to_string(slot.ordine),
        std::to_string(slot.serie),
        slot.ripetizioni.has_value() ? std::to_string(*slot.ripetizioni) : "",
        slot.durataSec.has_value()   ? std::to_string(*slot.durataSec)   : "",
        slot.pesoKg.has_value()      ? std::to_string(*slot.pesoKg)      : "",
        std::to_string(slot.riposoSec),
        slot.note.value_or(""),
        std::to_string(slot.id)
    });
}

void WorkoutController::eliminaSlot(int idSlot, int idProgrammaContesto) {
    if (!m_db.exists(std::string(SQL_EXISTS_SLOT),
                     { std::to_string(idSlot), std::to_string(idProgrammaContesto) })) {
        throw EntityNotFoundException(
            "Slot ID " + std::to_string(idSlot) +
            " non appartiene al programma " + std::to_string(idProgrammaContesto) + ".",
            "slot_id=" + std::to_string(idSlot));
    }
    m_db.execute(std::string(SQL_DELETE_SLOT), { std::to_string(idSlot) });
}

// =============================================================================
// SEZIONE 11 — MAPPER: Row → DTO
// =============================================================================

WorkoutRecord WorkoutController::rowToWorkoutRecord(const Row& row) const {
    WorkoutRecord r;
    try {
        r.id     = std::stoi(reqGet(row, "id"));
        r.titolo = reqGet(row, "titolo");
        r.livello = reqGet(row, "livello");
        r.idTrainer   = std::stoi(reqGet(row, "id_trainer"));
        r.nomeTrainer = safeGet(row, "nome_trainer");
        r.pubblico    = (safeGet(row, "pubblico") == "1");
        r.dataCreazione = safeGet(row, "data_creazione");

        const std::string desc = safeGet(row, "descrizione");
        if (!desc.empty()) r.descrizione = desc;

        const std::string idObj = safeGet(row, "id_obiettivo");
        if (!idObj.empty()) { try { r.idObiettivo = std::stoi(idObj); } catch(...){} }
        const std::string nObj = safeGet(row, "nome_obiettivo");
        if (!nObj.empty()) r.nomeObiettivo = nObj;

        const std::string dur = safeGet(row, "durata_settimane");
        if (!dur.empty()) { try { r.durataSettimane = std::stoi(dur); } catch(...){} }
        const std::string ses = safeGet(row, "sessioni_settimana");
        if (!ses.empty()) { try { r.sessioniSettimana = std::stoi(ses); } catch(...){} }

        const std::string modif = safeGet(row, "data_modifica");
        if (!modif.empty()) r.dataModifica = modif;

        const std::string nf = safeGet(row, "num_feedback");
        if (!nf.empty()) { try { r.numFeedback = std::stoi(nf); } catch(...){} }
        const std::string rm = safeGet(row, "rating_medio");
        if (!rm.empty()) { try { r.ratingMedio = std::stod(rm); } catch(...){} }
        const std::string na = safeGet(row, "num_assegnazioni");
        if (!na.empty()) { try { r.numAssegnazioni = std::stoi(na); } catch(...){} }

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("WorkoutController::rowToWorkoutRecord — ") + ex.what());
    }
    return r;
}

SlotEsercizio WorkoutController::rowToSlotEsercizio(const Row& row) const {
    SlotEsercizio s;
    try {
        s.id          = std::stoi(reqGet(row, "id"));
        s.idEsercizio = std::stoi(reqGet(row, "id_esercizio"));
        s.nomeEsercizio = safeGet(row, "nome_esercizio");
        s.settimana   = std::stoi(reqGet(row, "settimana"));
        s.giorno      = std::stoi(reqGet(row, "giorno"));
        s.ordine      = std::stoi(reqGet(row, "ordine"));
        s.serie       = std::stoi(reqGet(row, "serie"));

        const std::string rip = safeGet(row, "ripetizioni");
        if (!rip.empty()) { try { s.ripetizioni = std::stoi(rip); } catch(...){} }
        const std::string dur = safeGet(row, "durata_sec");
        if (!dur.empty()) { try { s.durataSec = std::stoi(dur); } catch(...){} }
        const std::string peso = safeGet(row, "peso_kg");
        if (!peso.empty()) { try { s.pesoKg = std::stod(peso); } catch(...){} }

        const std::string rip2 = safeGet(row, "riposo_sec");
        if (!rip2.empty()) { try { s.riposoSec = std::stoi(rip2); } catch(...){} }
        const std::string note = safeGet(row, "note");
        if (!note.empty()) s.note = note;

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("WorkoutController::rowToSlotEsercizio — ") + ex.what());
    }
    return s;
}

AssegnazioneRecord WorkoutController::rowToAssegnazioneRecord(const Row& row) const {
    AssegnazioneRecord a;
    try {
        a.id              = std::stoi(reqGet(row, "id"));
        a.idProgramma     = std::stoi(reqGet(row, "id_programma"));
        a.titoloPrograma  = safeGet(row, "titolo_programma");
        a.idCliente       = std::stoi(reqGet(row, "id_cliente"));
        a.nomeCliente     = safeGet(row, "nome_cliente");
        a.idTrainer       = std::stoi(reqGet(row, "id_trainer"));
        a.nomeTrainer     = safeGet(row, "nome_trainer");
        a.dataInizio      = reqGet(row, "data_inizio");
        a.stato           = reqGet(row, "stato");

        const std::string df = safeGet(row, "data_fine");
        if (!df.empty()) a.dataFine = df;
        const std::string nt = safeGet(row, "note");
        if (!nt.empty()) a.note = nt;
        const std::string nc = safeGet(row, "num_sessioni_completate");
        if (!nc.empty()) { try { a.numSessioniCompletate = std::stoi(nc); } catch(...){} }

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("WorkoutController::rowToAssegnazioneRecord — ") + ex.what());
    }
    return a;
}

SessioneRecord WorkoutController::rowToSessioneRecord(const Row& row) const {
    SessioneRecord s;
    try {
        s.id         = std::stoi(reqGet(row, "id"));
        s.idCliente  = std::stoi(reqGet(row, "id_cliente"));
        s.dataInizio = reqGet(row, "data_inizio");
        s.stato      = reqGet(row, "stato");

        const std::string ia = safeGet(row, "id_assegnazione");
        if (!ia.empty()) { try { s.idAssegnazione = std::stoi(ia); } catch(...){} }

        const std::string df = safeGet(row, "data_fine");
        if (!df.empty()) s.dataFine = df;

        const std::string dur = safeGet(row, "durata_sec");
        if (!dur.empty()) { try { s.durataSec = std::stoi(dur); } catch(...){} }

        const std::string cal = safeGet(row, "calorie_stimate");
        if (!cal.empty()) { try { s.calorieStimate = std::stod(cal); } catch(...){} }

        const std::string nc = safeGet(row, "note_cliente");
        if (!nc.empty()) s.noteCliente = nc;

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("WorkoutController::rowToSessioneRecord — ") + ex.what());
    }
    return s;
}

EsercizioSessioneRecord WorkoutController::rowToEsercizioSessioneRecord(const Row& row) const {
    EsercizioSessioneRecord e;
    try {
        e.id            = std::stoi(reqGet(row, "id"));
        e.idSessione    = std::stoi(reqGet(row, "id_sessione"));
        e.idEsercizio   = std::stoi(reqGet(row, "id_esercizio"));
        e.nomeEsercizio = safeGet(row, "nome_esercizio");
        e.ordine        = std::stoi(reqGet(row, "ordine"));
        e.serieEseguite = std::stoi(reqGet(row, "serie_eseguite"));
        e.completato    = (safeGet(row, "completato") == "1");

        const std::string rip = safeGet(row, "ripetizioni_eff");
        if (!rip.empty()) e.ripetizioniEff = rip;

        const std::string peso = safeGet(row, "peso_kg_eff");
        if (!peso.empty()) { try { e.pesoKgEff = std::stod(peso); } catch(...){} }

        const std::string dur = safeGet(row, "durata_eff_sec");
        if (!dur.empty()) { try { e.durataEffSec = std::stoi(dur); } catch(...){} }

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("WorkoutController::rowToEsercizioSessioneRecord — ") + ex.what());
    }
    return e;
}

} // namespace pforce
