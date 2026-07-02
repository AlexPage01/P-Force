// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/FeedbackController.h
//  Ruolo    : Controller MVC per la gestione dei feedback di valutazione.
//             Espone tre operazioni fondamentali:
//               — inserisciFeedback  : INSERT con gestione exclusive arc e
//                                      verifica assegnazione completata
//               — modificaFeedback   : UPDATE voto/commento entro finestra 7gg
//               — visualizzaFeedback : READ con filtri per target, cliente,
//                                      con aggregazioni rating
//
//  Architettura : MVC — Controller Layer (controllers/)
//  Standard     : C++17
//  Dipendenze   : DatabaseManager.h, SessionManager.h, Feedback.h (Model),
//                 AppException.h, Logger.h, Validator.h
//
//  Tabella interessata (pforce_schema_v2.sql — Sezione 11):
//    feedback → id, id_cliente, id_programma (nullable), id_piano (nullable),
//               voto (1-5), commento (nullable, max 1000), data_feedback
//
//  Vincoli DB rilevanti:
//    — UNIQUE(id_cliente, id_programma)   → un solo feedback per programma
//    — UNIQUE(id_cliente, id_piano)       → un solo feedback per piano
//    — CHECK exclusive arc                → id_programma XOR id_piano
//    — trigger trg_feedback_before_insert_completato:
//        RAISE(ABORT,'FEEDBACK_PROGRAMMA_NON_COMPLETATO') se il programma
//        non ha un'assegnazione con stato='completato' per quel cliente.
//        RAISE(ABORT,'FEEDBACK_PIANO_NON_COMPLETATO') idem per i piani.
//    — trigger trg_feedback_before_update_finestra:
//        RAISE(ABORT,'FEEDBACK_FINESTRA_MODIFICA_SCADUTA') se l'UPDATE
//        avviene più di 7 giorni dopo data_feedback.
//
//  Defense-in-depth per l'inserimento:
//    L1 — Validator    : voto in [1,5], commento max 1000 char, target valido
//    L2 — Controller   : verifica esistenza programma/piano e ruolo cliente
//    L3 — Trigger DB   : assegnazione completata obbligatoria
//    L4 — Constraint   : UNIQUE e CHECK arc garantiti dal DB
//
//  Defense-in-depth per la modifica:
//    L1 — Model        : Feedback::isModificabile() controlla i 7 giorni
//    L2 — Controller   : verifica ownership e finestra prima di emettere UPDATE
//    L3 — Trigger DB   : trg_feedback_before_update_finestra come guardia finale
//
//  RBAC:
//    — Cliente         : inserisce e modifica SOLO i propri feedback
//    — Trainer         : legge feedback sui propri programmi
//    — Nutrizionista   : legge feedback sui propri piani
//    — Admin           : accesso completo in lettura; può eliminare feedback
//
//  Nota sull'eliminazione:
//    I feedback non sono modificabili dall'Admin ma sono eliminabili in caso
//    di contenuto inappropriato. L'eliminazione è esposta come metodo separato
//    con RBAC Admin-only e audit trail.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include "../database/DatabaseManager.h"
#include "../models/Feedback.h"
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
// SEZIONE 1 — DTO: InserisciFeedbackInput
//
// Dati inviati dalla View quando il Cliente pubblica un nuovo feedback.
// Il target è espresso tramite FeedbackTarget (enum class da Feedback.h)
// per type-safety sull'exclusive arc: è impossibile inviare entrambi gli ID
// o nessuno usando questo DTO.
//
// idTarget può essere:
//   — id di un programma_allenamento (se target == PROGRAMMA)
//   — id di un piano_nutrizionale    (se target == PIANO)
// =============================================================================

struct InserisciFeedbackInput {
    int            idCliente;          ///< FK → utenti.id (chi lascia il feedback)
    FeedbackTarget target;             ///< PROGRAMMA o PIANO (exclusive arc)
    int            idTarget;          ///< FK → programmi_allenamento.id OPPURE piani_nutrizionali.id
    int            voto;              ///< Valutazione 1-5
    std::optional<std::string> commento; ///< Testo libero (nullopt = nessun commento)
};

// =============================================================================
// SEZIONE 2 — DTO: ModificaFeedbackInput
//
// PATCH semantics: solo i campi optional valorizzati vengono aggiornati.
// La finestra di 7 giorni è verificata sia dal Model (isModificabile())
// sia dal trigger DB (trg_feedback_before_update_finestra) — doppia difesa.
//
// Campi NON modificabili (immutabili per policy):
//   — id_cliente    : il proprietario non cambia mai
//   — id_programma / id_piano : il target non è riassegnabile
//   — data_feedback : timestamp di pubblicazione immutabile
// =============================================================================

struct ModificaFeedbackInput {
    int                        idFeedback;    ///< PK del record da modificare
    std::optional<int>         voto;          ///< Nuovo voto (nullopt = non cambiare)
    std::optional<std::string> commento;      ///< Nuovo testo (nullopt = non cambiare)
    bool                       rimuoviCommento{false}; ///< true = imposta commento a NULL
};

// =============================================================================
// SEZIONE 3 — DTO: FeedbackRecord
//
// Record piatto di un singolo feedback, pronto per serializzazione JSON
// o population di una card nella View.
// Contiene campi denormalizzati (nomeCliente, titoloTarget) per evitare
// JOIN aggiuntive nella View.
// =============================================================================

struct FeedbackRecord {
    int                        id{0};
    int                        idCliente{0};
    std::string                nomeCliente;        ///< nome + cognome (JOIN utenti)
    FeedbackTarget             target{FeedbackTarget::PROGRAMMA};
    int                        idTarget{0};
    std::string                titoloTarget;       ///< titolo programma o piano (JOIN)
    int                        voto{0};
    std::optional<std::string> commento;
    std::string                dataFeedback;       ///< datetime ISO come stringa "YYYY-MM-DD HH:MM:SS"
    bool                       modificabile{false}; ///< true se dentro la finestra di 7 giorni
    int                        giorniRimasti{0};   ///< giorni rimasti per la modifica (0 se scaduta)
    std::string                votoStelle;         ///< "★★★★☆" per la View (calcolato in C++)
};

// =============================================================================
// SEZIONE 4 — DTO: RatingAggregatoRecord
//
// Aggregazione rating per un singolo target (programma o piano).
// Restituito da ratingProgramma() e ratingPiano() e già disponibile
// nelle viste v_rating_programmi / v_rating_piani.
// =============================================================================

struct RatingAggregatoRecord {
    int                  idTarget{0};
    std::string          titoloTarget;
    FeedbackTarget       target{FeedbackTarget::PROGRAMMA};
    int                  numFeedback{0};
    std::optional<double> mediaVoti;       ///< AVG(voto) — nullopt se nessun feedback
    int                  dist1{0};         ///< Conteggio voti=1 (distribuzione)
    int                  dist2{0};
    int                  dist3{0};
    int                  dist4{0};
    int                  dist5{0};
};

// =============================================================================
// SEZIONE 5 — DTO: FiltroFeedback
//
// Criteri per la ricerca/visualizzazione feedback.
// Tutti i campi sono opzionali: un filtro vuoto restituisce tutti i feedback
// visibili al chiamante (RBAC implicito nella WHERE clause).
// =============================================================================

struct FiltroFeedback {
    std::optional<int>            idCliente;    ///< Filtra per cliente specifico
    std::optional<FeedbackTarget> target;       ///< Filtra per tipo target
    std::optional<int>            idTarget;     ///< Filtra per ID programma o piano
    std::optional<int>            votoMin;      ///< Filtra voto >= votoMin
    std::optional<int>            votoMax;      ///< Filtra voto <= votoMax
    int                           limite{20};
    int                           offset{0};
};

// =============================================================================
// SEZIONE 6 — CLASSE FeedbackController
// =============================================================================

class FeedbackController {
public:
    // =========================================================================
    // SEZIONE 6.1 — Costruttore
    // =========================================================================

    explicit FeedbackController(DatabaseManager& db);

    FeedbackController(const FeedbackController&)            = delete;
    FeedbackController& operator=(const FeedbackController&) = delete;
    FeedbackController(FeedbackController&&)                 = default;
    FeedbackController& operator=(FeedbackController&&)      = default;
    ~FeedbackController() = default;

    // =========================================================================
    // SEZIONE 6.2 — INSERISCI FEEDBACK
    // =========================================================================

    /**
     * @brief Pubblica un nuovo feedback su un programma o piano.
     *
     * Flusso (defense-in-depth a 4 livelli):
     *   [L1 — Validator]
     *     • voto in [1, 5]
     *     • commento max 1000 caratteri (se presente)
     *     • idTarget > 0
     *
     *   [L2 — Controller]
     *     • Autenticazione + RBAC (solo Cliente o Admin)
     *     • Verifica esistenza target (programma o piano)
     *     • Verifica unicità: nessun feedback precedente dello stesso cliente
     *       sullo stesso target (messaggio UI: "Hai già recensito questo X")
     *
     *   [L3 — Trigger DB trg_feedback_before_insert_completato]
     *     • RAISE(ABORT,'FEEDBACK_PROGRAMMA_NON_COMPLETATO') se non esiste
     *       assegnazione con stato='completato' per quel cliente
     *     • RAISE(ABORT,'FEEDBACK_PIANO_NON_COMPLETATO') idem per piani
     *     → Il Controller intercetta DatabaseConstraintException,
     *       legge triggerCode() e converte in messaggio UI appropriato.
     *
     *   [L4 — Constraint DB]
     *     • UNIQUE(id_cliente, id_programma) / UNIQUE(id_cliente, id_piano)
     *     • CHECK exclusive arc
     *
     * @param input  DTO con target, idTarget, voto, commento.
     * @return       ID del feedback creato.
     *
     * @throws AuthorizationException    Se il chiamante non è il cliente specificato.
     * @throws FieldValidationException  Se voto o commento non sono validi.
     * @throws EntityNotFoundException   Se il target non esiste.
     * @throws DuplicateEntryException   Se esiste già un feedback dello stesso cliente.
     * @throws AppException              Se il programma/piano non è stato completato.
     * @throws DatabaseException         Se un constraint DB fallisce.
     */
    [[nodiscard]] int64_t inserisciFeedback(const InserisciFeedbackInput& input);

    // =========================================================================
    // SEZIONE 6.3 — MODIFICA FEEDBACK
    // =========================================================================

    /**
     * @brief Aggiorna voto e/o commento di un feedback esistente.
     *
     * Flusso:
     *   1. Auth + RBAC (solo il Cliente autore, o Admin).
     *   2. Verifica esistenza feedback.
     *   3. Verifica ownership (il record appartiene al Cliente in sessione).
     *   4. Caricamento del record completo (per leggere data_feedback).
     *   5. Verifica finestra di modifica tramite Feedback::isModificabile()
     *      (calcolo chrono lato C++ — prima linea di difesa).
     *   6. Validazione nuovi valori (voto in [1,5], commento max 1000).
     *   7. UPDATE sul DB.
     *      → Il trigger trg_feedback_before_update_finestra è la seconda
     *        linea di difesa: RAISE(ABORT,'FEEDBACK_FINESTRA_MODIFICA_SCADUTA')
     *        se l'UPDATE avviene oltre 7 giorni da data_feedback.
     *
     * PATCH semantics:
     *   — input.voto valorizzato     → aggiorna il voto
     *   — input.commento valorizzato → aggiorna il commento
     *   — input.rimuoviCommento=true → imposta commento = NULL
     *   — tutti nullopt              → no-op (operazione loggata)
     *
     * @param input  DTO con idFeedback e campi da aggiornare.
     *
     * @throws AuthorizationException    Se il chiamante non è il proprietario né Admin.
     * @throws EntityNotFoundException   Se il feedback non esiste.
     * @throws AppException              Se la finestra di 7 giorni è scaduta.
     * @throws FieldValidationException  Se voto o commento non sono validi.
     * @throws DatabaseException         Se il trigger DB rileva la finestra scaduta.
     */
    void modificaFeedback(const ModificaFeedbackInput& input);

    // =========================================================================
    // SEZIONE 6.4 — VISUALIZZA FEEDBACK
    // =========================================================================

    /**
     * @brief Recupera un singolo feedback per ID.
     *
     * RBAC:
     *   — Cliente : solo i propri feedback.
     *   — Trainer : feedback dei propri programmi.
     *   — Nutrizionista : feedback dei propri piani.
     *   — Admin   : qualunque feedback.
     *
     * @param idFeedback  ID del record.
     * @return            std::optional<FeedbackRecord> — nullopt se non trovato.
     *
     * @throws AuthorizationException  Se il chiamante non ha visibilità.
     */
    [[nodiscard]] std::optional<FeedbackRecord> feedbackPerId(int idFeedback) const;

    /**
     * @brief Ricerca feedback con filtri multipli opzionali.
     *
     * Costruisce dinamicamente la WHERE clause in base ai campi valorizzati.
     * Il RBAC è incorporato nella WHERE: il chiamante vede solo i feedback
     * che gli competono (propri per i clienti, dei propri programmi/piani
     * per trainer/nutrizionisti).
     *
     * @param filtro  Criteri di ricerca + paginazione.
     * @return        Vettore di FeedbackRecord ordinati per data DESC.
     */
    [[nodiscard]] std::vector<FeedbackRecord> cercaFeedback(
        const FiltroFeedback& filtro) const;

    /**
     * @brief Tutti i feedback di un Cliente (propri o per un Trainer/Admin).
     * @param idCliente  ID del cliente.
     */
    [[nodiscard]] std::vector<FeedbackRecord> feedbackDelCliente(int idCliente) const;

    /**
     * @brief Tutti i feedback su un programma specifico.
     *
     * Accessibile da: Trainer proprietario, Admin.
     * @param idProgramma  ID del programma.
     */
    [[nodiscard]] std::vector<FeedbackRecord> feedbackSuProgramma(int idProgramma) const;

    /**
     * @brief Tutti i feedback su un piano nutrizionale specifico.
     *
     * Accessibile da: Nutrizionista proprietario, Admin.
     * @param idPiano  ID del piano.
     */
    [[nodiscard]] std::vector<FeedbackRecord> feedbackSuPiano(int idPiano) const;

    // =========================================================================
    // SEZIONE 6.5 — RATING AGGREGATO
    // =========================================================================

    /**
     * @brief Calcola il rating aggregato (media, distribuzione per stella)
     *        di un programma di allenamento.
     *
     * Esegue una singola query GROUP BY su feedback filtrata per id_programma.
     * Restituisce nullopt se il programma non ha ancora feedback.
     *
     * @param idProgramma  ID del programma.
     * @return             std::optional<RatingAggregatoRecord>
     */
    [[nodiscard]] std::optional<RatingAggregatoRecord>
        ratingProgramma(int idProgramma) const;

    /**
     * @brief Calcola il rating aggregato di un piano nutrizionale.
     * @param idPiano  ID del piano.
     */
    [[nodiscard]] std::optional<RatingAggregatoRecord>
        ratingPiano(int idPiano) const;

    // =========================================================================
    // SEZIONE 6.6 — ELIMINAZIONE (Admin-only)
    // =========================================================================

    /**
     * @brief Elimina un feedback (contenuto inappropriato).
     *
     * Operazione riservata all'Admin con audit trail completo.
     * ON DELETE CASCADE nella tabella feedback non ha figli diretti,
     * ma l'eliminazione aggiorna automaticamente i rating nelle viste.
     *
     * @param idFeedback    ID del feedback da eliminare.
     * @param motivazione   Motivo dell'eliminazione (per il log di audit).
     *
     * @throws AuthorizationException   Se il chiamante non è Admin.
     * @throws EntityNotFoundException  Se il feedback non esiste.
     */
    void eliminaFeedback(int idFeedback, std::string_view motivazione);

private:
    // =========================================================================
    // SEZIONE 6.7 — Metodi privati di supporto
    // =========================================================================

    // ── RBAC helpers ─────────────────────────────────────────────────────

    void requireAuthenticated() const;

    /**
     * @brief Verifica che il chiamante sia il cliente specificato oppure Admin.
     * Usato per operazioni di scrittura (inserisci, modifica, elimina propri).
     */
    void requireClienteOAdmin(int idCliente, std::string_view op) const;

    /**
     * @brief Verifica che il chiamante sia Admin.
     * Usato per eliminaFeedback().
     */
    void requireAdmin(std::string_view op) const;

    /**
     * @brief Verifica che il chiamante abbia visibilità su questo feedback.
     * Implementa la matrice RBAC di lettura (Cliente/Trainer/Nutrizionista/Admin).
     */
    void requirePuoLeggere(const FeedbackRecord& rec, std::string_view op) const;

    // ── Existence checkers ────────────────────────────────────────────────

    void requireFeedbackEsiste(int idFeedback) const;
    void requireProgrammaEsiste(int idProgramma) const;
    void requirePianoEsiste(int idPiano) const;

    /**
     * @brief Verifica che il feedback specificato appartenga al cliente in sessione
     *        (o che il chiamante sia Admin). Lancia AuthorizationException altrimenti.
     */
    void requireFeedbackAppartiene(int idFeedback) const;

    // ── Validazioni input ─────────────────────────────────────────────────

    void validaInput(const InserisciFeedbackInput& input) const;
    void validaModifica(const ModificaFeedbackInput& input) const;

    /**
     * @brief Verifica che non esista già un feedback del cliente sullo stesso target.
     * Controlla il vincolo UNIQUE in anticipo per dare un messaggio UI chiaro.
     *
     * @throws DuplicateEntryException se esiste già un feedback.
     */
    void verificaUnicita(int idCliente, FeedbackTarget target, int idTarget) const;

    // ── Helpers per la finestra di modifica ──────────────────────────────

    /**
     * @brief Carica il record completo e verifica la finestra di modifica.
     * Usa Feedback::isModificabile() (calcolo chrono in C++) come L1.
     *
     * @param idFeedback  ID del record.
     * @return            FeedbackRecord completo (usato anche per il log).
     *
     * @throws AppException  Se la finestra è scaduta.
     */
    [[nodiscard]] FeedbackRecord caricaEVerificaFinestra(int idFeedback) const;

    // ── Helper per votoStelle ─────────────────────────────────────────────

    /**
     * @brief Genera la stringa ★★★☆☆ per un dato voto (1-5).
     * Riusa la logica di Feedback::votoToStelle() senza istanziare il Model.
     */
    [[nodiscard]] static std::string votoAStelle(int voto) noexcept;

    // ── Mapper Row → DTO ──────────────────────────────────────────────────

    /**
     * @brief Converte una Row DB in FeedbackRecord.
     * Calcola anche modificabile, giorniRimasti e votoStelle in C++.
     */
    [[nodiscard]] FeedbackRecord rowToFeedbackRecord(const Row& row) const;

    /**
     * @brief Converte una Row di aggregazione in RatingAggregatoRecord.
     */
    [[nodiscard]] RatingAggregatoRecord rowToRatingAggregato(
        const Row& row, FeedbackTarget target, int idTarget,
        const std::string& titoloTarget) const;

    // =========================================================================
    // SEZIONE 6.8 — Attributi privati
    // =========================================================================

    DatabaseManager& m_db;
};

} // namespace pforce
