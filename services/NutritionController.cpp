// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/NutritionController.cpp
//  Ruolo    : Implementazione del Controller MVC per i piani nutrizionali.
//
//  Ogni metodo pubblico segue il pattern difensivo a cinque livelli:
//    1. requireAuthenticated()
//    2. requireNutrizionistaOrAdmin() / requireOwnerOrAdmin()
//    3. validaInput*()
//    4. requireEsiste*() per ogni entità referenziata
//    5. m_db.withTransaction() — query atomiche
//
//  Gerarchia di insert per creaPiano():
//    withTransaction {
//      INSERT piani_nutrizionali         → idPiano
//      for pasto in pasti:
//        INSERT pasti(idPiano, …)        → idPasto
//        for voce in pasto.voci:
//          INSERT pasto_alimenti(idPasto, …)
//    }
//
//  Calcolo kcal / macro per visualizzaPiano():
//    Le kcal per porzione sono calcolate lato C++ nel mapper rowToVoceAlimentare
//    come: kcal = kcal_per_100g * quantita_g / 100.0
//    Questo rispetta la 3NF (il valore dipende da due tabelle), evita colonne
//    calcolate nel DB e permette aggiornamenti al profilo nutrizionale dell'alimento
//    senza migrazioni dei dati già inseriti.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "NutritionController.h"

#include <algorithm>   // std::transform, std::any_of
#include <cctype>      // std::tolower
#include <numeric>     // std::accumulate
#include <regex>       // isDataISO8601, isOrarioHHMM
#include <set>         // verifica ordini pasto univoci
#include <sstream>     // query dinamica
#include <stdexcept>   // std::runtime_error

namespace pforce {

// =============================================================================
// SEZIONE 0 — COSTANTI LOCALI (anonymous namespace)
// =============================================================================

namespace {

constexpr std::string_view CTX = "NutritionController";

// --------------------------------------------------------------------------
// Query — READ piani
// --------------------------------------------------------------------------

// SELECT base: metadati piano + JOIN nutrizionista + LEFT JOIN rating
constexpr std::string_view SQL_SELECT_PIANO_BY_ID =
    "SELECT pn.id, pn.titolo, pn.descrizione, pn.kcal_giornaliere, "
    "       pn.id_nutrizionista, (u.nome || ' ' || u.cognome) AS nome_nutrizionista, "
    "       pn.pubblico, pn.data_creazione, pn.data_modifica, "
    "       COALESCE(vr.num_feedback, 0)  AS num_feedback, "
    "       vr.rating_medio, "
    "       COALESCE(cnt.n, 0)            AS num_assegnazioni "
    "FROM piani_nutrizionali pn "
    "JOIN utenti u ON u.id = pn.id_nutrizionista "
    "LEFT JOIN v_rating_piani vr ON vr.id_piano = pn.id "
    "LEFT JOIN ( "
    "    SELECT id_piano, COUNT(*) AS n "
    "    FROM assegnazioni_piani GROUP BY id_piano "
    ") cnt ON cnt.id_piano = pn.id "
    "WHERE pn.id = ? LIMIT 1";

// SELECT pasti di un piano, ordinati per ordine ASC
constexpr std::string_view SQL_SELECT_PASTI =
    "SELECT id, id_piano, nome, ordine, orario_suggerito "
    "FROM pasti "
    "WHERE id_piano = ? "
    "ORDER BY ordine ASC";

// SELECT voci di un pasto con JOIN sulla libreria alimenti (kcal, macro per 100g)
constexpr std::string_view SQL_SELECT_VOCI =
    "SELECT pa.id, pa.id_pasto, pa.id_alimento, a.nome AS nome_alimento, "
    "       pa.quantita_g, pa.note, "
    "       a.kcal_per_100g, a.proteine_g, a.carboidrati_g, a.grassi_g "
    "FROM pasto_alimenti pa "
    "JOIN alimenti a ON a.id = pa.id_alimento "
    "WHERE pa.id_pasto = ? "
    "ORDER BY pa.id ASC";

// --------------------------------------------------------------------------
// Query — EXISTS / COUNT
// --------------------------------------------------------------------------

constexpr std::string_view SQL_EXISTS_PIANO =
    "SELECT 1 FROM piani_nutrizionali WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_ALIMENTO =
    "SELECT 1 FROM alimenti WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_CLIENTE =
    "SELECT 1 FROM utenti WHERE id = ? AND ruolo = 'cliente' LIMIT 1";

constexpr std::string_view SQL_EXISTS_PASTO =
    "SELECT 1 FROM pasti WHERE id = ? AND id_piano = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_VOCE =
    "SELECT 1 FROM pasto_alimenti WHERE id = ? AND id_pasto = ? LIMIT 1";

constexpr std::string_view SQL_EXISTS_ASSEGNAZIONE =
    "SELECT 1 FROM assegnazioni_piani WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_GET_NUTRIZIONISTA_PIANO =
    "SELECT id_nutrizionista FROM piani_nutrizionali WHERE id = ? LIMIT 1";

constexpr std::string_view SQL_COUNT_ASSEGNAZIONI_ATTIVE =
    "SELECT COUNT(*) FROM assegnazioni_piani "
    "WHERE id_piano = ? AND stato = 'attivo'";

constexpr std::string_view SQL_GET_STATO_ASSEGNAZIONE =
    "SELECT stato FROM assegnazioni_piani WHERE id = ? LIMIT 1";

// --------------------------------------------------------------------------
// Query — INSERT
// --------------------------------------------------------------------------

constexpr std::string_view SQL_INSERT_PIANO =
    "INSERT INTO piani_nutrizionali "
    "    (titolo, descrizione, kcal_giornaliere, id_nutrizionista, pubblico) "
    "VALUES (?, ?, ?, ?, ?)";

constexpr std::string_view SQL_INSERT_PASTO =
    "INSERT INTO pasti (id_piano, nome, ordine, orario_suggerito) "
    "VALUES (?, ?, ?, ?)";

constexpr std::string_view SQL_INSERT_VOCE =
    "INSERT INTO pasto_alimenti (id_pasto, id_alimento, quantita_g, note) "
    "VALUES (?, ?, ?, ?)";

constexpr std::string_view SQL_INSERT_ASSEGNAZIONE =
    "INSERT INTO assegnazioni_piani "
    "    (id_piano, id_cliente, id_nutrizionista, data_inizio, data_fine, stato) "
    "VALUES (?, ?, ?, ?, ?, 'attivo')";

// --------------------------------------------------------------------------
// Query — UPDATE piano (PATCH semantics: campi separati)
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPDATE_TITOLO_PIANO =
    "UPDATE piani_nutrizionali SET titolo = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_DESCRIZIONE_PIANO =
    "UPDATE piani_nutrizionali SET descrizione = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_KCAL_PIANO =
    "UPDATE piani_nutrizionali SET kcal_giornaliere = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_PUBBLICO_PIANO =
    "UPDATE piani_nutrizionali SET pubblico = ? WHERE id = ?";

// --------------------------------------------------------------------------
// Query — UPDATE pasto
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPDATE_NOME_PASTO =
    "UPDATE pasti SET nome = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_ORDINE_PASTO =
    "UPDATE pasti SET ordine = ? WHERE id = ?";
constexpr std::string_view SQL_UPDATE_ORARIO_PASTO =
    "UPDATE pasti SET orario_suggerito = ? WHERE id = ?";

// --------------------------------------------------------------------------
// Query — UPDATE voce alimentare
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPDATE_QUANTITA_VOCE =
    "UPDATE pasto_alimenti SET quantita_g = ?, note = ? WHERE id = ?";

// --------------------------------------------------------------------------
// Query — DELETE
// --------------------------------------------------------------------------

constexpr std::string_view SQL_DELETE_PASTO =
    "DELETE FROM pasti WHERE id = ?";  // ON DELETE CASCADE su pasto_alimenti

constexpr std::string_view SQL_DELETE_VOCE =
    "DELETE FROM pasto_alimenti WHERE id = ?";

// --------------------------------------------------------------------------
// Query — stato assegnazione
// --------------------------------------------------------------------------

constexpr std::string_view SQL_UPDATE_STATO_ASSEGNAZIONE =
    "UPDATE assegnazioni_piani SET stato = ? WHERE id = ?";

// --------------------------------------------------------------------------
// Helper: safe getter su Row
// --------------------------------------------------------------------------

[[nodiscard]] std::string safeGet(const Row& row, const std::string& key) {
    auto it = row.find(key);
    return (it != row.end()) ? it->second : "";
}

[[nodiscard]] const std::string& reqGet(const Row& row, const std::string& key) {
    auto it = row.find(key);
    if (it == row.end() || it->second.empty())
        throw std::runtime_error(
            "NutritionController: campo obbligatorio '" + key + "' mancante.");
    return it->second;
}

// --------------------------------------------------------------------------
// Helper: lowercase
// --------------------------------------------------------------------------

[[nodiscard]] std::string toLower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c){ return std::tolower(c); });
    return out;
}

// --------------------------------------------------------------------------
// Helper: validazioni formato
// --------------------------------------------------------------------------

[[nodiscard]] bool isDataISO8601(std::string_view s) {
    static const std::regex RE(R"(\d{4}-\d{2}-\d{2})",
                                std::regex::ECMAScript | std::regex::optimize);
    return std::regex_match(std::string(s), RE);
}

[[nodiscard]] bool isOrarioHHMM(std::string_view s) {
    static const std::regex RE(R"(\d{2}:\d{2})",
                                std::regex::ECMAScript | std::regex::optimize);
    return std::regex_match(std::string(s), RE);
}

} // namespace anonimo


// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

NutritionController::NutritionController(DatabaseManager& db)
    : m_db(db)
{
    PFORCE_LOG_INFO(CTX, "NutritionController istanziato");
}


// =============================================================================
// SEZIONE 2 — CREA PIANO ALIMENTARE
//
// Transazione a tre livelli: piano → pasti → voci.
// Tutti gli INSERT avvengono in un'unica transazione; se uno fallisce
// il ROLLBACK garantisce che il DB non rimanga in uno stato parziale.
// =============================================================================

int64_t NutritionController::creaPiano(const CreaPianoInput& input)
{
    requireAuthenticated();
    requireNutrizionistaOrAdmin("creaPiano");
    validaInputCreazione(input);

    // Verifica esistenza di ogni alimento referenziato nei pasti
    for (const auto& pasto : input.pasti) {
        for (const auto& voce : pasto.voci) {
            requireAlimentoEsiste(voce.idAlimento);
        }
    }

    const auto& session       = SessionManager::instance().currentSession();
    const int   idNutrizionista = session.id;

    int64_t nuovoId = 0;

    m_db.withTransaction([&]() {

        // -------------------------------------------------------------------
        // 2a. INSERT piano principale
        // -------------------------------------------------------------------
        nuovoId = m_db.insert(std::string(SQL_INSERT_PIANO), {
            input.titolo,
            input.descrizione.value_or(""),
            input.kcalGiornaliere.has_value()
                ? std::to_string(*input.kcalGiornaliere) : "",
            std::to_string(idNutrizionista),
            input.pubblico ? "1" : "0"
        });

        // -------------------------------------------------------------------
        // 2b. INSERT pasti e relative voci alimentari
        // -------------------------------------------------------------------
        for (const auto& pasto : input.pasti) {
            inserisciPasto(nuovoId, pasto);
            // inserisciPasto chiama inserisciVoce per ogni voce internamente
        }
    });

    PFORCE_LOG_INFO(CTX, "Piano nutrizionale creato",
                    "id=" + std::to_string(nuovoId) +
                    " titolo=" + input.titolo +
                    " nutrizionista_id=" + std::to_string(idNutrizionista) +
                    " pasti=" + std::to_string(input.pasti.size()));

    return nuovoId;
}


// =============================================================================
// SEZIONE 3 — MODIFICA PIANO
//
// PATCH semantics a tre livelli:
//   — metadati piano    : UPDATE per campo se valorizzato
//   — pasti aggiunti    : INSERT pasto + voci
//   — pasti modificati  : UPDATE pasto + diff voci (add/update/delete)
//   — pasti rimossi     : DELETE pasto (CASCADE elimina voci automaticamente)
//
// Il trigger trg_piani_after_update_timestamp aggiorna data_modifica
// automaticamente a ogni UPDATE su piani_nutrizionali.
// =============================================================================

void NutritionController::modificaPiano(int                     idPiano,
                                          const ModificaPianoInput& input)
{
    requireAuthenticated();
    requireOwnerOrAdmin(idPiano, "modificaPiano");
    validaInputModifica(input);

    // -----------------------------------------------------------------------
    // 3a. Blocco "piano modificabile"
    //     Se ci sono assegnazioni attive, solo Admin può procedere.
    // -----------------------------------------------------------------------
    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    if (!isAdmin) {
        const int64_t attive = m_db.count(
            std::string(SQL_COUNT_ASSEGNAZIONI_ATTIVE),
            { std::to_string(idPiano) });

        if (attive > 0) {
            throw makeAppException(
                "Il piano ha " + std::to_string(attive) +
                " assegnazione/i attiva/e. "
                "Completa o sospendi le assegnazioni prima di modificare il piano.",
                "id_piano=" + std::to_string(idPiano) +
                " assegnazioni_attive=" + std::to_string(attive),
                std::string(CTX) + "::modificaPiano");
        }
    }

    // -----------------------------------------------------------------------
    // 3b. Verifica alimenti per i nuovi pasti
    // -----------------------------------------------------------------------
    for (const auto& pasto : input.pastiAggiunti) {
        for (const auto& voce : pasto.voci) {
            requireAlimentoEsiste(voce.idAlimento);
        }
    }
    for (const auto& pastoMod : input.pastiModificati) {
        for (const auto& voce : pastoMod.vociAggiunte) {
            requireAlimentoEsiste(voce.idAlimento);
        }
    }

    const std::string idStr = std::to_string(idPiano);

    m_db.withTransaction([&]() {

        bool algoCambiato = false;

        // -------------------------------------------------------------------
        // 3c. UPDATE metadati piano (PATCH)
        // -------------------------------------------------------------------
        if (input.titolo.has_value()) {
            if (input.titolo->size() < 3 || input.titolo->size() > 200)
                throw makeValidationException(ValidationErrorCode::InvalidFormat,
                    "Il titolo deve essere tra 3 e 200 caratteri.",
                    "titolo", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_TITOLO_PIANO), { *input.titolo, idStr });
            algoCambiato = true;
        }
        if (input.descrizione.has_value()) {
            if (input.descrizione->size() > 2000)
                throw makeValidationException(ValidationErrorCode::InvalidFormat,
                    "La descrizione non può superare 2000 caratteri.",
                    "descrizione", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_DESCRIZIONE_PIANO),
                         { *input.descrizione, idStr });
            algoCambiato = true;
        }
        if (input.kcalGiornaliere.has_value()) {
            if (*input.kcalGiornaliere < 0.0 || *input.kcalGiornaliere > 10000.0)
                throw makeValidationException(ValidationErrorCode::OutOfRange,
                    "Le kcal giornaliere devono essere tra 0 e 10000.",
                    "kcal_giornaliere", std::string(CTX));
            m_db.execute(std::string(SQL_UPDATE_KCAL_PIANO),
                         { std::to_string(*input.kcalGiornaliere), idStr });
            algoCambiato = true;
        }
        if (input.pubblico.has_value()) {
            m_db.execute(std::string(SQL_UPDATE_PUBBLICO_PIANO),
                         { *input.pubblico ? "1" : "0", idStr });
            algoCambiato = true;
        }

        // -------------------------------------------------------------------
        // 3d. INSERT pasti aggiunti (con le relative voci)
        // -------------------------------------------------------------------
        for (const auto& pasto : input.pastiAggiunti) {
            validaPasto(pasto, "pastiAggiunti");
            inserisciPasto(idPiano, pasto);
            algoCambiato = true;
        }

        // -------------------------------------------------------------------
        // 3e. UPDATE pasti modificati + diff voci
        // -------------------------------------------------------------------
        for (const auto& pastoMod : input.pastiModificati) {
            // Verifica che il pasto appartenga a questo piano
            if (!m_db.exists(std::string(SQL_EXISTS_PASTO),
                             { std::to_string(pastoMod.id), idStr })) {
                throw EntityNotFoundException(
                    "Pasto ID " + std::to_string(pastoMod.id) +
                    " non trovato nel piano " + idStr + ".",
                    "pasto_id=" + std::to_string(pastoMod.id));
            }
            aggiornaPasto(pastoMod);

            // Voci aggiunte al pasto
            for (const auto& voce : pastoMod.vociAggiunte) {
                validaVoce(voce, "vociAggiunte");
                inserisciVoce(pastoMod.id, voce);
            }
            // Voci aggiornate (quantità)
            for (const auto& voce : pastoMod.vociModificate) {
                validaVoce(voce, "vociModificate");
                // Verifica appartenenza voce al pasto
                if (!m_db.exists(std::string(SQL_EXISTS_VOCE),
                                 { std::to_string(voce.id),
                                   std::to_string(pastoMod.id) })) {
                    throw EntityNotFoundException(
                        "Voce ID " + std::to_string(voce.id) +
                        " non trovata nel pasto " + std::to_string(pastoMod.id) + ".",
                        "voce_id=" + std::to_string(voce.id));
                }
                aggiornaVoce(voce);
            }
            // Voci rimosse
            for (int idVoce : pastoMod.vociRimosse) {
                eliminaVoce(idVoce, pastoMod.id);
            }

            algoCambiato = true;
        }

        // -------------------------------------------------------------------
        // 3f. DELETE pasti rimossi
        //     ON DELETE CASCADE in SQL elimina automaticamente le voci.
        // -------------------------------------------------------------------
        for (int idPasto : input.pastiRimossi) {
            if (!m_db.exists(std::string(SQL_EXISTS_PASTO),
                             { std::to_string(idPasto), idStr })) {
                throw EntityNotFoundException(
                    "Pasto ID " + std::to_string(idPasto) +
                    " non trovato nel piano " + idStr + ".",
                    "pasto_id=" + std::to_string(idPasto));
            }
            m_db.execute(std::string(SQL_DELETE_PASTO), { std::to_string(idPasto) });
            algoCambiato = true;
        }

        if (!algoCambiato) {
            PFORCE_LOG_INFO(CTX, "modificaPiano no-op", "id=" + idStr);
        }
    });

    PFORCE_LOG_INFO(CTX, "Piano modificato",
                    "id=" + idStr +
                    " pasti_add=" + std::to_string(input.pastiAggiunti.size()) +
                    " pasti_mod=" + std::to_string(input.pastiModificati.size()) +
                    " pasti_del=" + std::to_string(input.pastiRimossi.size()));
}


// =============================================================================
// SEZIONE 4 — ASSEGNA PIANO
//
// Speculare ad AssegnaAllenamento in WorkoutController.
// Business rule max-1-piano-attivo gestita via trigger DB:
//   trg_piani_before_insert_unicita_attivo → RAISE(ABORT,'PIANO_CLIENTE_HA_PIANO_ATTIVO')
// =============================================================================

int64_t NutritionController::assegnaPiano(const AssegnaPianoInput& input)
{
    requireAuthenticated();
    requireNutrizionistaOrAdmin("assegnaPiano");
    requirePianoEsiste(input.idPiano);
    requireClienteEsiste(input.idCliente);
    requireDataValida(input.dataInizio, "data_inizio");

    if (input.dataFine.has_value()) {
        requireDataValida(*input.dataFine, "data_fine");
        if (*input.dataFine < input.dataInizio) {
            throw makeValidationException(
                ValidationErrorCode::InvalidFormat,
                "La data di fine non può essere precedente alla data di inizio.",
                "data_fine", std::string(CTX) + "::assegnaPiano");
        }
    }

    // Il Nutrizionista può assegnare solo propri piani.
    requireOwnerOrAdmin(input.idPiano, "assegnaPiano");

    const auto& session         = SessionManager::instance().currentSession();
    const int   idNutrizionista = session.id;

    int64_t nuovaAssegnazioneId = 0;

    try {
        nuovaAssegnazioneId = m_db.insert(std::string(SQL_INSERT_ASSEGNAZIONE), {
            std::to_string(input.idPiano),
            std::to_string(input.idCliente),
            std::to_string(idNutrizionista),
            input.dataInizio,
            input.dataFine.value_or("")
        });

    } catch (const DatabaseConstraintException& ex) {
        // -------------------------------------------------------------------
        // Intercetta i RAISE del trigger di unicità piano attivo
        // -------------------------------------------------------------------
        const std::string detail = ex.detail();

        if (detail.find("PIANO_CLIENTE_HA_PIANO_ATTIVO") != std::string::npos) {
            throw makeAppException(
                "Il cliente ha già un piano nutrizionale attivo. "
                "Completa o sospendi il piano in corso prima di assegnarne uno nuovo.",
                detail,
                std::string(CTX) + "::assegnaPiano");
        }
        if (detail.find("UNIQUE") != std::string::npos) {
            throw makeAppException(
                "Questo piano è già stato assegnato al cliente con la stessa data di inizio.",
                detail,
                std::string(CTX) + "::assegnaPiano");
        }
        throw;
    }

    PFORCE_LOG_INFO(CTX, "Piano assegnato",
                    "assegnazione_id=" + std::to_string(nuovaAssegnazioneId) +
                    " piano_id=" + std::to_string(input.idPiano) +
                    " cliente_id=" + std::to_string(input.idCliente) +
                    " nutrizionista_id=" + std::to_string(idNutrizionista) +
                    " data_inizio=" + input.dataInizio);

    return nuovaAssegnazioneId;
}


// =============================================================================
// SEZIONE 5 — VISUALIZZA PIANO
//
// Tre query sequenziali:
//   1. Piano + JOIN utenti + LEFT JOIN v_rating_piani
//   2. Pasti del piano ordinati per ordine ASC
//   3. Per ogni pasto: voci con JOIN alimenti (kcal/macro per 100g)
//
// Il calcolo kcal/macro per porzione avviene nel mapper rowToVoceAlimentare.
// Il Controller aggrega poi le macro totali del piano (sum di tutti i pasti).
// =============================================================================

std::optional<PianoDettaglio>
NutritionController::visualizzaPiano(int idPiano) const
{
    requireAuthenticated();

    // -----------------------------------------------------------------------
    // 5a. Recupera metadati piano
    // -----------------------------------------------------------------------
    const Row rowPiano = m_db.queryOne(std::string(SQL_SELECT_PIANO_BY_ID),
                                       { std::to_string(idPiano) });
    if (rowPiano.empty()) return std::nullopt;

    PianoRecord record = rowToPianoRecord(rowPiano);

    // -----------------------------------------------------------------------
    // 5b. RBAC visibilità
    // -----------------------------------------------------------------------
    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    if (!isAdmin) {
        if (session.isCliente()) {
            const bool assegnato = m_db.exists(
                "SELECT 1 FROM assegnazioni_piani "
                "WHERE id_cliente = ? AND id_piano = ? LIMIT 1",
                { std::to_string(session.id), std::to_string(idPiano) });
            if (!assegnato) return std::nullopt;

        } else if (session.isTrainer()) {
            if (!record.pubblico) return std::nullopt;

        } else if (session.isNutrizionista()) {
            // Nutrizionista vede propri + pubblici altrui
            if (record.idNutrizionista != session.id && !record.pubblico) {
                return std::nullopt;
            }
        }
    }

    // -----------------------------------------------------------------------
    // 5c. Recupera pasti del piano
    // -----------------------------------------------------------------------
    const ResultSet rowsPasti = m_db.query(std::string(SQL_SELECT_PASTI),
                                            { std::to_string(idPiano) });

    std::vector<PastoRecord> pasti;
    pasti.reserve(rowsPasti.size());

    // Accumulatori per le macro del piano intero
    double kcalTotPiano    = 0.0;
    double proteineTotPiano = 0.0;
    double carbTotPiano    = 0.0;
    double grassiTotPiano  = 0.0;

    for (const auto& rowPasto : rowsPasti) {
        PastoRecord pastoRec = rowToPastoRecord(rowPasto);

        // -------------------------------------------------------------------
        // 5d. Recupera voci alimentari del pasto
        // -------------------------------------------------------------------
        const ResultSet rowsVoci = m_db.query(
            std::string(SQL_SELECT_VOCI),
            { std::to_string(pastoRec.id) });

        double kcalPasto = 0.0;
        for (const auto& rowVoce : rowsVoci) {
            VoceAlimentare voce = rowToVoceAlimentare(rowVoce);
            kcalPasto += voce.kcalPorzione;

            if (voce.proteineG.has_value())    proteineTotPiano += *voce.proteineG;
            if (voce.carboidratiG.has_value())  carbTotPiano    += *voce.carboidratiG;
            if (voce.grassiG.has_value())       grassiTotPiano  += *voce.grassiG;

            pastoRec.voci.push_back(std::move(voce));
        }
        pastoRec.kcalPasto = kcalPasto;
        kcalTotPiano += kcalPasto;

        pasti.push_back(std::move(pastoRec));
    }

    // -----------------------------------------------------------------------
    // 5e. Aggrega macro nel PianoRecord (utili per la View/dashboard)
    // -----------------------------------------------------------------------
    record.kcalEffettive      = kcalTotPiano;
    record.proteineGTotali    = proteineTotPiano;
    record.carboidratiGTotali  = carbTotPiano;
    record.grassiGTotali      = grassiTotPiano;

    PFORCE_LOG_INFO(CTX, "Piano visualizzato",
                    "id=" + std::to_string(idPiano) +
                    " pasti=" + std::to_string(pasti.size()) +
                    " kcal_effettive=" + std::to_string(static_cast<int>(kcalTotPiano)));

    return PianoDettaglio{ std::move(record), std::move(pasti) };
}


// =============================================================================
// SEZIONE 6 — CERCA PIANI (query dinamica)
// =============================================================================

std::vector<PianoRecord>
NutritionController::cercaPiani(const FiltroRicercaPiani& filtro) const
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();
    const bool  isAdmin = (!session.isCliente() &&
                            !session.isTrainer() &&
                            !session.isNutrizionista());

    std::ostringstream       sql;
    std::vector<std::string> params;

    sql << "SELECT pn.id, pn.titolo, pn.descrizione, pn.kcal_giornaliere, "
        << "       pn.id_nutrizionista, (u.nome || ' ' || u.cognome) AS nome_nutrizionista, "
        << "       pn.pubblico, pn.data_creazione, pn.data_modifica, "
        << "       COALESCE(vr.num_feedback, 0) AS num_feedback, "
        << "       vr.rating_medio, "
        << "       COALESCE(cnt.n, 0) AS num_assegnazioni "
        << "FROM piani_nutrizionali pn "
        << "JOIN utenti u ON u.id = pn.id_nutrizionista "
        << "LEFT JOIN v_rating_piani vr ON vr.id_piano = pn.id "
        << "LEFT JOIN (SELECT id_piano, COUNT(*) AS n "
        << "           FROM assegnazioni_piani GROUP BY id_piano) "
        << "       cnt ON cnt.id_piano = pn.id "
        << "WHERE 1=1 ";

    // RBAC implicito
    if (session.isCliente()) {
        sql << "AND pn.id IN ("
            << "    SELECT id_piano FROM assegnazioni_piani "
            << "    WHERE id_cliente = ?) ";
        params.push_back(std::to_string(session.id));
    } else if (session.isTrainer()) {
        sql << "AND pn.pubblico = 1 ";
    } else if (session.isNutrizionista() && !isAdmin) {
        sql << "AND (pn.id_nutrizionista = ? OR pn.pubblico = 1) ";
        params.push_back(std::to_string(session.id));
    }

    // Filtri opzionali
    if (filtro.soloPublici.has_value() && *filtro.soloPublici) {
        sql << "AND pn.pubblico = 1 ";
    }
    if (filtro.idNutrizionista.has_value()) {
        sql << "AND pn.id_nutrizionista = ? ";
        params.push_back(std::to_string(*filtro.idNutrizionista));
    }
    if (filtro.kcalMin.has_value()) {
        sql << "AND pn.kcal_giornaliere >= ? ";
        params.push_back(std::to_string(*filtro.kcalMin));
    }
    if (filtro.kcalMax.has_value()) {
        sql << "AND pn.kcal_giornaliere <= ? ";
        params.push_back(std::to_string(*filtro.kcalMax));
    }
    if (filtro.testoLibero.has_value() && !filtro.testoLibero->empty()) {
        const std::string pat = "%" + toLower(*filtro.testoLibero) + "%";
        sql << "AND (LOWER(pn.titolo) LIKE ? OR LOWER(pn.descrizione) LIKE ?) ";
        params.push_back(pat);
        params.push_back(pat);
    }

    sql << "ORDER BY pn.data_creazione DESC LIMIT ? OFFSET ?";
    params.push_back(std::to_string(filtro.limite));
    params.push_back(std::to_string(filtro.offset));

    const ResultSet rows = m_db.query(sql.str(), params);

    std::vector<PianoRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToPianoRecord(row));
    }

    PFORCE_LOG_INFO(CTX, "cercaPiani: " + std::to_string(risultati.size()) + " risultati");
    return risultati;
}


// =============================================================================
// SEZIONE 7 — PIANI DEL NUTRIZIONISTA
// =============================================================================

std::vector<PianoRecord>
NutritionController::pianiDelNutrizionista(int idNutrizionista) const
{
    requireAuthenticated();
    FiltroRicercaPiani f;
    f.idNutrizionista = idNutrizionista;
    f.limite = 200;
    return cercaPiani(f);
}


// =============================================================================
// SEZIONE 8 — ASSEGNAZIONI CLIENTE
// =============================================================================

std::vector<AssegnazionePianoRecord>
NutritionController::assegnazioniCliente(int idCliente) const
{
    requireAuthenticated();

    const auto& session = SessionManager::instance().currentSession();
    if (session.isCliente() && session.id != idCliente) {
        throw makeAuthorizationException(
            "Puoi visualizzare solo le tue assegnazioni.",
            std::string(CTX) + "::assegnazioniCliente");
    }

    constexpr std::string_view SQL_ASSEGNAZIONI_CLIENTE =
        "SELECT ap.id, ap.id_piano, pn.titolo AS titolo_piano, "
        "       ap.id_cliente, (uc.nome || ' ' || uc.cognome) AS nome_cliente, "
        "       ap.id_nutrizionista, (un.nome || ' ' || un.cognome) AS nome_nutrizionista, "
        "       ap.data_inizio, ap.data_fine, ap.stato "
        "FROM assegnazioni_piani ap "
        "JOIN piani_nutrizionali pn ON pn.id = ap.id_piano "
        "JOIN utenti uc ON uc.id = ap.id_cliente "
        "JOIN utenti un ON un.id = ap.id_nutrizionista "
        "WHERE ap.id_cliente = ? "
        "ORDER BY ap.data_inizio DESC";

    const ResultSet rows = m_db.query(std::string(SQL_ASSEGNAZIONI_CLIENTE),
                                       { std::to_string(idCliente) });

    std::vector<AssegnazionePianoRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToAssegnazionePianoRecord(row));
    }
    return risultati;
}

// AGGIUNTA: vedi doc-comment in NutritionController.h — direzione inversa
// di assegnazioniCliente() (per nutrizionista invece che per cliente).
std::vector<AssegnazionePianoRecord>
NutritionController::assegnazioniDelNutrizionista(int idNutrizionista) const
{
    requireAuthenticated();

    constexpr std::string_view SQL_ASSEGNAZIONI_NUTRIZIONISTA =
        "SELECT ap.id, ap.id_piano, pn.titolo AS titolo_piano, "
        "       ap.id_cliente, (uc.nome || ' ' || uc.cognome) AS nome_cliente, "
        "       ap.id_nutrizionista, (un.nome || ' ' || un.cognome) AS nome_nutrizionista, "
        "       ap.data_inizio, ap.data_fine, ap.stato "
        "FROM assegnazioni_piani ap "
        "JOIN piani_nutrizionali pn ON pn.id = ap.id_piano "
        "JOIN utenti uc ON uc.id = ap.id_cliente "
        "JOIN utenti un ON un.id = ap.id_nutrizionista "
        "WHERE ap.id_nutrizionista = ? "
        "ORDER BY ap.data_inizio DESC";

    const ResultSet rows = m_db.query(std::string(SQL_ASSEGNAZIONI_NUTRIZIONISTA),
                                       { std::to_string(idNutrizionista) });

    std::vector<AssegnazionePianoRecord> risultati;
    risultati.reserve(rows.size());
    for (const auto& row : rows) {
        risultati.push_back(rowToAssegnazionePianoRecord(row));
    }
    return risultati;
}


// =============================================================================
// SEZIONE 9 — CAMBIA STATO ASSEGNAZIONE
// =============================================================================

void NutritionController::cambiaStatoAssegnazione(int              idAssegnazione,
                                                    std::string_view nuovoStato)
{
    requireAuthenticated();
    requireNutrizionistaOrAdmin("cambiaStatoAssegnazione");

    if (!m_db.exists(std::string(SQL_EXISTS_ASSEGNAZIONE),
                     { std::to_string(idAssegnazione) })) {
        throw EntityNotFoundException(
            "Assegnazione ID " + std::to_string(idAssegnazione) + " non trovata.",
            "id=" + std::to_string(idAssegnazione));
    }

    const Row rowStato = m_db.queryOne(std::string(SQL_GET_STATO_ASSEGNAZIONE),
                                        { std::to_string(idAssegnazione) });
    const std::string statoCorrente = safeGet(rowStato, "stato");
    const std::string target        = toLower(nuovoStato);

    // Stati finali: immutabili
    if (statoCorrente == "completato" || statoCorrente == "annullato") {
        throw makeAppException(
            "L'assegnazione è nello stato '" + statoCorrente +
            "' e non può essere modificata.",
            "id=" + std::to_string(idAssegnazione),
            std::string(CTX) + "::cambiaStatoAssegnazione");
    }

    // Matrice di transizioni
    bool lecita = false;
    if (statoCorrente == "attivo" &&
        (target == "completato" || target == "sospeso" || target == "annullato"))
        lecita = true;
    if (statoCorrente == "sospeso" &&
        (target == "attivo" || target == "annullato"))
        lecita = true;

    if (!lecita) {
        throw makeAppException(
            "Transizione non permessa: '" + statoCorrente + "' → '" + target + "'.",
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
// SEZIONE 10 — METODI PRIVATI RBAC
// =============================================================================

void NutritionController::requireAuthenticated() const {
    if (!SessionManager::instance().isAuthenticated())
        throw makeAuthenticationException(
            "Devi effettuare il login per accedere a questa funzione.",
            std::string(CTX));
}

void NutritionController::requireNutrizionistaOrAdmin(std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    if (s.isCliente() || s.isTrainer())
        throw makeAuthorizationException(
            "Operazione riservata a Nutrizionisti e Admin: " + std::string(op),
            std::string(CTX));
}

void NutritionController::requireOwnerOrAdmin(int idPiano, std::string_view op) const {
    const auto& s = SessionManager::instance().currentSession();
    const bool  isAdmin = (!s.isCliente() && !s.isTrainer() && !s.isNutrizionista());
    if (isAdmin) return;

    const Row row = m_db.queryOne(std::string(SQL_GET_NUTRIZIONISTA_PIANO),
                                   { std::to_string(idPiano) });
    if (row.empty())
        throw EntityNotFoundException(
            "Piano ID " + std::to_string(idPiano) + " non trovato.",
            "id=" + std::to_string(idPiano));

    int idOwner = 0;
    try { idOwner = std::stoi(safeGet(row, "id_nutrizionista")); } catch(...) {}

    if (s.id != idOwner)
        throw makeAuthorizationException(
            "Non sei il Nutrizionista proprietario di questo piano: " + std::string(op),
            std::string(CTX));
}

void NutritionController::requirePianoEsiste(int idPiano) const {
    if (!m_db.exists(std::string(SQL_EXISTS_PIANO), { std::to_string(idPiano) }))
        throw EntityNotFoundException(
            "Piano ID " + std::to_string(idPiano) + " non trovato.",
            "id=" + std::to_string(idPiano));
}

void NutritionController::requireClienteEsiste(int idCliente) const {
    if (!m_db.exists(std::string(SQL_EXISTS_CLIENTE), { std::to_string(idCliente) }))
        throw EntityNotFoundException(
            "Cliente ID " + std::to_string(idCliente) +
            " non trovato o non ha ruolo 'cliente'.",
            "id=" + std::to_string(idCliente));
}

void NutritionController::requireAlimentoEsiste(int idAlimento) const {
    if (!m_db.exists(std::string(SQL_EXISTS_ALIMENTO), { std::to_string(idAlimento) }))
        throw EntityNotFoundException(
            "Alimento ID " + std::to_string(idAlimento) +
            " non trovato nella libreria alimenti.",
            "id=" + std::to_string(idAlimento));
}

void NutritionController::requireDataValida(std::string_view data,
                                              std::string_view campo) const {
    if (!isDataISO8601(data))
        throw makeValidationException(
            ValidationErrorCode::InvalidFormat,
            "La data '" + std::string(data) +
            "' non è nel formato richiesto YYYY-MM-DD.",
            std::string(campo), std::string(CTX));
}


// =============================================================================
// SEZIONE 11 — VALIDAZIONI INPUT
// =============================================================================

void NutritionController::validaInputCreazione(const CreaPianoInput& input) const {
    if (input.titolo.size() < 3 || input.titolo.size() > 200)
        throw makeValidationException(ValidationErrorCode::InvalidFormat,
            "Il titolo deve essere tra 3 e 200 caratteri.",
            "titolo", std::string(CTX));

    if (input.descrizione.has_value() && input.descrizione->size() > 2000)
        throw makeValidationException(ValidationErrorCode::InvalidFormat,
            "La descrizione non può superare 2000 caratteri.",
            "descrizione", std::string(CTX));

    if (input.kcalGiornaliere.has_value() &&
        (*input.kcalGiornaliere < 0.0 || *input.kcalGiornaliere > 10000.0))
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "Le kcal giornaliere devono essere tra 0 e 10000.",
            "kcal_giornaliere", std::string(CTX));

    // Verifica ordini pasti univoci in-memory (UNIQUE(id_piano, ordine) è anche nel DB)
    std::set<int> ordiniUsati;
    for (const auto& pasto : input.pasti) {
        validaPasto(pasto, "pasti");
        if (!ordiniUsati.insert(pasto.ordine).second)
            throw makeValidationException(ValidationErrorCode::DuplicateEntry,
                "Due pasti non possono avere lo stesso ordine: " +
                std::to_string(pasto.ordine) + ".",
                "pasti.ordine", std::string(CTX));
    }
}

void NutritionController::validaInputModifica(const ModificaPianoInput& input) const {
    for (const auto& pasto : input.pastiAggiunti)     validaPasto(pasto, "pastiAggiunti");
    for (const auto& pastoMod : input.pastiModificati) {
        for (const auto& v : pastoMod.vociAggiunte)    validaVoce(v, "vociAggiunte");
        for (const auto& v : pastoMod.vociModificate)  validaVoce(v, "vociModificate");
    }
}

void NutritionController::validaPasto(const PastoInput& pasto,
                                        std::string_view contesto) const {
    if (pasto.nome.empty() || pasto.nome.size() > 100)
        throw makeValidationException(ValidationErrorCode::EmptyField,
            pasto.nome.empty() ? "Il nome del pasto non può essere vuoto."
                               : "Il nome del pasto non può superare 100 caratteri.",
            std::string(contesto) + ".nome", std::string(CTX));

    if (pasto.ordine < 1)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "L'ordine del pasto deve essere ≥ 1.",
            std::string(contesto) + ".ordine", std::string(CTX));

    if (pasto.orarioSuggerito.has_value() && !isOrarioHHMM(*pasto.orarioSuggerito))
        throw makeValidationException(ValidationErrorCode::InvalidFormat,
            "L'orario deve essere nel formato HH:MM.",
            std::string(contesto) + ".orario_suggerito", std::string(CTX));

    for (const auto& voce : pasto.voci)
        validaVoce(voce, contesto);
}

void NutritionController::validaVoce(const VoceAlimentare& voce,
                                       std::string_view contesto) const {
    if (voce.idAlimento <= 0)
        throw makeValidationException(ValidationErrorCode::EmptyField,
            "idAlimento deve essere un ID positivo.",
            std::string(contesto) + ".idAlimento", std::string(CTX));

    if (voce.quantitaG <= 0.0 || voce.quantitaG > 5000.0)
        throw makeValidationException(ValidationErrorCode::OutOfRange,
            "La quantità deve essere tra 0 e 5000 grammi. Ricevuto: " +
            std::to_string(voce.quantitaG) + "g.",
            std::string(contesto) + ".quantita_g", std::string(CTX));
}


// =============================================================================
// SEZIONE 12 — OPERAZIONI INTERNE SU PASTO / VOCE
// =============================================================================

int64_t NutritionController::inserisciPasto(int64_t idPiano, const PastoInput& pasto) {
    const int64_t idPasto = m_db.insert(std::string(SQL_INSERT_PASTO), {
        std::to_string(idPiano),
        pasto.nome,
        std::to_string(pasto.ordine),
        pasto.orarioSuggerito.value_or("")
    });

    for (const auto& voce : pasto.voci) {
        inserisciVoce(idPasto, voce);
    }
    return idPasto;
}

void NutritionController::inserisciVoce(int64_t idPasto, const VoceAlimentare& voce) {
    (void)m_db.insert(std::string(SQL_INSERT_VOCE), {
        std::to_string(idPasto),
        std::to_string(voce.idAlimento),
        std::to_string(voce.quantitaG),
        voce.note.value_or("")
    });
}

void NutritionController::aggiornaPasto(const PastoModifica& mod) {
    const std::string idStr = std::to_string(mod.id);
    if (mod.nome.has_value())
        m_db.execute(std::string(SQL_UPDATE_NOME_PASTO), { *mod.nome, idStr });
    if (mod.ordine.has_value())
        m_db.execute(std::string(SQL_UPDATE_ORDINE_PASTO),
                     { std::to_string(*mod.ordine), idStr });
    if (mod.orarioSuggerito.has_value())
        m_db.execute(std::string(SQL_UPDATE_ORARIO_PASTO), { *mod.orarioSuggerito, idStr });
}

void NutritionController::aggiornaVoce(const VoceAlimentare& voce) {
    m_db.execute(std::string(SQL_UPDATE_QUANTITA_VOCE), {
        std::to_string(voce.quantitaG),
        voce.note.value_or(""),
        std::to_string(voce.id)
    });
}

void NutritionController::eliminaVoce(int idVoce, int idPastoContesto) {
    if (!m_db.exists(std::string(SQL_EXISTS_VOCE),
                     { std::to_string(idVoce), std::to_string(idPastoContesto) }))
        throw EntityNotFoundException(
            "Voce ID " + std::to_string(idVoce) +
            " non trovata nel pasto " + std::to_string(idPastoContesto) + ".",
            "voce_id=" + std::to_string(idVoce));
    m_db.execute(std::string(SQL_DELETE_VOCE), { std::to_string(idVoce) });
}


// =============================================================================
// SEZIONE 13 — MAPPER: Row → DTO
// =============================================================================

PianoRecord NutritionController::rowToPianoRecord(const Row& row) const {
    PianoRecord r;
    try {
        r.id               = std::stoi(reqGet(row, "id"));
        r.titolo           = reqGet(row, "titolo");
        r.idNutrizionista  = std::stoi(reqGet(row, "id_nutrizionista"));
        r.nomeNutrizionista = safeGet(row, "nome_nutrizionista");
        r.pubblico         = (safeGet(row, "pubblico") == "1");
        r.dataCreazione    = safeGet(row, "data_creazione");

        const std::string desc = safeGet(row, "descrizione");
        if (!desc.empty()) r.descrizione = desc;

        const std::string kcal = safeGet(row, "kcal_giornaliere");
        if (!kcal.empty()) { try { r.kcalGiornaliere = std::stod(kcal); } catch(...){} }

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
            std::string("NutritionController::rowToPianoRecord — ") + ex.what());
    }
    return r;
}

PastoRecord NutritionController::rowToPastoRecord(const Row& row) const {
    PastoRecord p;
    try {
        p.id      = std::stoi(reqGet(row, "id"));
        p.idPiano = std::stoi(reqGet(row, "id_piano"));
        p.nome    = reqGet(row, "nome");
        p.ordine  = std::stoi(reqGet(row, "ordine"));
        const std::string or_ = safeGet(row, "orario_suggerito");
        if (!or_.empty()) p.orarioSuggerito = or_;
    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("NutritionController::rowToPastoRecord — ") + ex.what());
    }
    return p;
}

VoceAlimentare NutritionController::rowToVoceAlimentare(const Row& row) const {
    VoceAlimentare v;
    try {
        v.id          = std::stoi(reqGet(row, "id"));
        v.idAlimento  = std::stoi(reqGet(row, "id_alimento"));
        v.nomeAlimento = safeGet(row, "nome_alimento");
        v.quantitaG   = std::stod(reqGet(row, "quantita_g"));

        const std::string nt = safeGet(row, "note");
        if (!nt.empty()) v.note = nt;

        // Calcolo kcal / macro per la porzione specifica
        // Formula: nutriente_per_100g * quantita_g / 100.0
        const std::string kcalStr = safeGet(row, "kcal_per_100g");
        if (!kcalStr.empty()) {
            const double kcal100 = std::stod(kcalStr);
            v.kcalPorzione = kcal100 * v.quantitaG / 100.0;
        }
        const std::string protStr = safeGet(row, "proteine_g");
        if (!protStr.empty()) {
            v.proteineG = std::stod(protStr) * v.quantitaG / 100.0;
        }
        const std::string carbStr = safeGet(row, "carboidrati_g");
        if (!carbStr.empty()) {
            v.carboidratiG = std::stod(carbStr) * v.quantitaG / 100.0;
        }
        const std::string grasStr = safeGet(row, "grassi_g");
        if (!grasStr.empty()) {
            v.grassiG = std::stod(grasStr) * v.quantitaG / 100.0;
        }

    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("NutritionController::rowToVoceAlimentare — ") + ex.what());
    }
    return v;
}

AssegnazionePianoRecord
NutritionController::rowToAssegnazionePianoRecord(const Row& row) const {
    AssegnazionePianoRecord a;
    try {
        a.id               = std::stoi(reqGet(row, "id"));
        a.idPiano          = std::stoi(reqGet(row, "id_piano"));
        a.titoloPiano      = safeGet(row, "titolo_piano");
        a.idCliente        = std::stoi(reqGet(row, "id_cliente"));
        a.nomeCliente      = safeGet(row, "nome_cliente");
        a.idNutrizionista  = std::stoi(reqGet(row, "id_nutrizionista"));
        a.nomeNutrizionista = safeGet(row, "nome_nutrizionista");
        a.dataInizio       = reqGet(row, "data_inizio");
        a.stato            = reqGet(row, "stato");

        const std::string df = safeGet(row, "data_fine");
        if (!df.empty()) a.dataFine = df;
    } catch (const std::exception& ex) {
        throw std::runtime_error(
            std::string("NutritionController::rowToAssegnazionePianoRecord — ") + ex.what());
    }
    return a;
}

} // namespace pforce
