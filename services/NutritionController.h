// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/NutritionController.h
//  Ruolo    : Controller MVC per la gestione dei piani nutrizionali.
//             Espone tre operazioni fondamentali:
//               — creaPiano        : INSERT in piani_nutrizionali + pasti + pasto_alimenti
//               — modificaPiano    : UPDATE/INSERT/DELETE su piano, pasti e composizione
//               — assegnaPiano     : INSERT in assegnazioni_piani con RBAC e business rule
//             Più operazioni di lettura complementari per View e dashboard.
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
//    NutritionController          ← questo file
//         │  usa
//         ├── DatabaseManager      (query piani / pasti / alimenti / assegnazioni)
//         ├── SessionManager       (RBAC: solo Nutrizionista o Admin)
//         ├── Validator            (validazione input)
//         └── Logger               (audit trail)
//
//  Tabelle interessate (pforce_schema_v2.sql):
//    — piani_nutrizionali   (Sezione 9): piano padre con kcal target
//    — pasti                (Sezione 9): pasti del piano (Colazione, Pranzo…)
//    — pasto_alimenti       (Sezione 9): composizione pasto — grammature alimenti
//    — alimenti             (Sezione 9): libreria globale alimenti (read-only qui)
//    — assegnazioni_piani   (Sezione 10): Nutrizionista → Cliente
//    — v_rating_piani       (Vista 12): rating aggregato feedback
//
//  Struttura gerarchica dati:
//    PianoDettaglio
//      └── PianoRecord             (metadati piano + rating)
//      └── vector<PastoRecord>     (pasti ordinati)
//            └── vector<VoceAlimentare>  (alimenti con grammatura e kcal calcolate)
//
//  RBAC:
//    — Nutrizionista : crea/modifica solo propri piani; assegna ai propri clienti
//    — Admin         : tutte le operazioni su qualunque piano
//    — Cliente       : solo lettura piani assegnati a lui
//    — Trainer       : solo lettura catalogo pubblico
//
//  Business rule critica — max 1 piano attivo per cliente:
//    Il trigger trg_piani_before_insert_unicita_attivo (pforce_triggers.sql)
//    intercetta un secondo INSERT attivo e fa RAISE(ABORT,'PIANO_CLIENTE_HA_PIANO_ATTIVO').
//    NutritionController cattura DatabaseConstraintException, ispeziona il
//    messaggio e lo converte in AppException leggibile dalla View.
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
// SEZIONE 1 — DTO: VoceAlimentare
//
// Rappresenta una riga della tabella pasto_alimenti arricchita con i dati
// nutrizionali dell'alimento (JOIN con alimenti) e le kcal calcolate per
// la grammatura specificata.
//
// Calcolo kcal: kcal = kcal_per_100g * quantita_g / 100.0
// Calcolato nel mapper (rowToVoceAlimentare) dopo la JOIN, non nel DB
// (rispetta la 3NF: la calcolazione dipende da due tabelle distinte).
//
// In INPUT (CreaVoceAlimentare): solo idAlimento e quantitaG sono necessari.
// In OUTPUT (VoceAlimentare): nomeAlimento e kcalPorzione sono denormalizzati.
// =============================================================================

struct VoceAlimentare {
    int                        id{0};           ///< PK di pasto_alimenti (0 = nuovo)
    int                        idAlimento{0};   ///< FK → alimenti.id (obbligatorio)
    std::string                nomeAlimento;    ///< Denormalizzato da JOIN (output only)
    double                     quantitaG{0.0};  ///< Grammatura in grammi (> 0, ≤ 5000)
    std::optional<std::string> note;            ///< Note del nutrizionista sulla voce
    double                     kcalPorzione{0.0}; ///< Calcolato: kcal_100g * quantitaG / 100 (output)
    std::optional<double>      proteineG;       ///< g di proteine per la porzione (output)
    std::optional<double>      carboidratiG;    ///< g di carboidrati per la porzione (output)
    std::optional<double>      grassiG;         ///< g di grassi per la porzione (output)
};

// =============================================================================
// SEZIONE 2 — DTO: PastoInput
//
// Dati per la creazione o modifica di un singolo pasto.
// Usato dentro CreazioneInput e ModificaPianoInput.
// =============================================================================

struct PastoInput {
    int                        id{0};           ///< 0 = nuovo; > 0 = aggiornamento
    std::string                nome;            ///< Es. "Colazione", "Pranzo" (1-100 char)
    int                        ordine{1};       ///< Posizione nella giornata (≥ 1)
    std::optional<std::string> orarioSuggerito; ///< "HH:MM" — facoltativo
    std::vector<VoceAlimentare> voci;           ///< Alimenti con grammature
};

// =============================================================================
// SEZIONE 3 — DTO: CreaPianoInput
//
// Parametri per la creazione di un nuovo piano nutrizionale.
// Il Nutrizionista può creare il piano senza pasti (lista vuota) e
// aggiungerli successivamente tramite aggiungiPasto().
// =============================================================================

struct CreaPianoInput {
    std::string                  titolo;           ///< Obbligatorio (3-200 caratteri)
    std::optional<std::string>   descrizione;      ///< Facoltativo (max 2000 caratteri)
    std::optional<double>        kcalGiornaliere;  ///< Target calorico giornaliero (0-10000)
    bool                         pubblico{false};  ///< Visibile nel catalogo pubblico?
    std::vector<PastoInput>      pasti;            ///< Pasti iniziali (possono essere vuoti)
};

// =============================================================================
// SEZIONE 4 — DTO: ModificaPianoInput
//
// PATCH semantics: solo i campi optional valorizzati vengono aggiornati.
//
// La modifica dei pasti usa tre liste diff:
//   — pastiAggiunti   : nuovi pasti (PastoInput con id=0)
//   — pastiModificati : pasti esistenti da aggiornare (id > 0); le voci
//                       usano lo stesso pattern diff (vociAggiunte / vociRimosse)
//   — pastiRimossi    : ID di pasti da eliminare (CASCADE su pasto_alimenti)
//
// La modifica delle voci di un pasto esistente avviene a livello di singolo
// PastoInput.voci: voci con id=0 = nuove, voci con id>0 = aggiorna grammatura,
// vocIRimossi gestito tramite vocIRimossi separato (vedi PastoModifica).
// =============================================================================

struct PastoModifica {
    int                        id{0};              ///< ID del pasto esistente (obbligatorio)
    std::optional<std::string> nome;               ///< Nuovo nome (se valorizzato)
    std::optional<int>         ordine;             ///< Nuovo ordine (se valorizzato)
    std::optional<std::string> orarioSuggerito;    ///< Nuovo orario (se valorizzato)
    std::vector<VoceAlimentare> vociAggiunte;      ///< Nuove voci da INSERT
    std::vector<VoceAlimentare> vociModificate;    ///< Voci esistenti con quantita aggiornata
    std::vector<int>            vociRimosse;       ///< ID di voci da DELETE
};

struct ModificaPianoInput {
    std::optional<std::string> titolo;
    std::optional<std::string> descrizione;
    std::optional<double>      kcalGiornaliere;
    std::optional<bool>        pubblico;

    std::vector<PastoInput>    pastiAggiunti;    ///< Nuovi pasti da INSERT
    std::vector<PastoModifica> pastiModificati;  ///< Pasti esistenti da modificare
    std::vector<int>           pastiRimossi;     ///< ID pasti da DELETE (CASCADE sulle voci)
};

// =============================================================================
// SEZIONE 5 — DTO: AssegnaPianoInput
// =============================================================================

struct AssegnaPianoInput {
    int                        idPiano;       ///< FK → piani_nutrizionali.id
    int                        idCliente;     ///< FK → utenti.id (ruolo='cliente')
    std::string                dataInizio;    ///< ISO 8601 "YYYY-MM-DD"
    std::optional<std::string> dataFine;      ///< Data fine prevista (facoltativa)
};

// =============================================================================
// SEZIONE 6 — DTO: PianoRecord
//
// Record piatto per listing e card nella dashboard.
// Non contiene i pasti (caricati separatamente da visualizzaPiano()).
// =============================================================================

struct PianoRecord {
    int                        id{0};
    std::string                titolo;
    std::optional<std::string> descrizione;
    std::optional<double>      kcalGiornaliere;
    int                        idNutrizionista{0};
    std::string                nomeNutrizionista;   ///< nome + cognome (JOIN utenti)
    bool                       pubblico{false};
    std::string                dataCreazione;
    std::optional<std::string> dataModifica;

    // Aggregati dalla vista v_rating_piani
    int                        numFeedback{0};
    std::optional<double>      ratingMedio;
    int                        numAssegnazioni{0};

    // Macro aggregate calcolate dai pasti (popolate in visualizzaPiano, vuote nel listing)
    std::optional<double>      kcalEffettive;       ///< Somma kcal da tutti i pasti
    std::optional<double>      proteineGTotali;
    std::optional<double>      carboidratiGTotali;
    std::optional<double>      grassiGTotali;
};

// =============================================================================
// SEZIONE 7 — DTO: PastoRecord
//
// Record di un pasto con le sue voci alimentari.
// =============================================================================

struct PastoRecord {
    int                         id{0};
    int                         idPiano{0};
    std::string                 nome;
    int                         ordine{1};
    std::optional<std::string>  orarioSuggerito;
    std::vector<VoceAlimentare> voci;            ///< Alimenti + kcal calcolate
    double                      kcalPasto{0.0};  ///< Somma kcal di tutte le voci
};

// =============================================================================
// SEZIONE 8 — DTO: PianoDettaglio
//
// Vista completa del piano: metadati + tutti i pasti con le voci.
// =============================================================================

struct PianoDettaglio {
    PianoRecord              record;  ///< Metadati + macro aggregate
    std::vector<PastoRecord> pasti;   ///< Pasti ordinati per ordine ASC
};

// =============================================================================
// SEZIONE 9 — DTO: AssegnazionePianoRecord
// =============================================================================

struct AssegnazionePianoRecord {
    int                        id{0};
    int                        idPiano{0};
    std::string                titoloPiano;
    int                        idCliente{0};
    std::string                nomeCliente;
    int                        idNutrizionista{0};
    std::string                nomeNutrizionista;
    std::string                dataInizio;
    std::optional<std::string> dataFine;
    std::string                stato;     ///< "attivo"|"completato"|"sospeso"|"annullato"
};

// =============================================================================
// SEZIONE 10 — DTO: FiltroRicercaPiani
// =============================================================================

struct FiltroRicercaPiani {
    std::optional<std::string> testoLibero;      ///< LIKE su titolo/descrizione
    std::optional<bool>        soloPublici;
    std::optional<int>         idNutrizionista;
    std::optional<double>      kcalMin;          ///< Filtro kcal_giornaliere ≥
    std::optional<double>      kcalMax;          ///< Filtro kcal_giornaliere ≤
    int                        limite{20};
    int                        offset{0};
};

// =============================================================================
// SEZIONE 11 — CLASSE NutritionController
// =============================================================================

class NutritionController {
public:
    // =========================================================================
    // SEZIONE 11.1 — Costruttore
    // =========================================================================

    explicit NutritionController(DatabaseManager& db);

    NutritionController(const NutritionController&)            = delete;
    NutritionController& operator=(const NutritionController&) = delete;
    NutritionController(NutritionController&&)                 = default;
    NutritionController& operator=(NutritionController&&)      = default;
    ~NutritionController() = default;

    // =========================================================================
    // SEZIONE 11.2 — CREA PIANO ALIMENTARE
    // =========================================================================

    /**
     * @brief Crea un nuovo piano nutrizionale con i suoi pasti e voci alimentari.
     *
     * Flusso:
     *   1. Autenticazione + autorizzazione (solo Nutrizionista o Admin).
     *   2. Validazione input (titolo, kcal, pasti, ordini univoci, quantità voci).
     *   3. Verifica esistenza di tutti gli idAlimento referenziati.
     *   4. Transazione atomica a tre livelli:
     *        a. INSERT INTO piani_nutrizionali → idPiano
     *        b. Per ogni pasto: INSERT INTO pasti → idPasto
     *        c. Per ogni voce: INSERT INTO pasto_alimenti
     *
     * @param input  DTO con metadati del piano e struttura pasti/voci.
     * @return       ID del piano creato.
     *
     * @throws AuthorizationException    Se il chiamante non è Nutrizionista o Admin.
     * @throws FieldValidationException  Se titolo, kcal, ordini o quantità non sono validi.
     * @throws EntityNotFoundException   Se un idAlimento non esiste nella libreria.
     * @throws DuplicateEntryException   Se due pasti hanno lo stesso ordine.
     * @throws DatabaseException         Se la transazione fallisce.
     */
    [[nodiscard]] int64_t creaPiano(const CreaPianoInput& input);

    // =========================================================================
    // SEZIONE 11.3 — MODIFICA PIANO
    // =========================================================================

    /**
     * @brief Aggiorna metadati e composizione di un piano esistente (PATCH).
     *
     * Flusso:
     *   1. Auth + RBAC (Nutrizionista → solo propri; Admin → tutti).
     *   2. Verifica "piano modificabile": blocca se ha assegnazioni attive
     *      (solo Admin può forzare la modifica).
     *   3. Validazione dei campi valorizzati.
     *   4. Transazione atomica:
     *        a. UPDATE piani_nutrizionali (campi non-nullopt).
     *        b. INSERT pasti aggiunti + relative voci.
     *        c. UPDATE pasti modificati (nome, ordine, orario) + gestione diff voci.
     *        d. DELETE pasti rimossi (ON DELETE CASCADE elimina le voci automaticamente).
     *
     * Il trigger trg_piani_after_update_timestamp aggiorna data_modifica in automatico.
     *
     * @param idPiano  ID del piano da modificare.
     * @param input    DTO con diff (PATCH semantics).
     *
     * @throws AuthorizationException   Se il Nutrizionista tenta di modificare piano altrui.
     * @throws EntityNotFoundException  Se il piano non esiste.
     * @throws AppException             Se il piano ha assegnazioni attive (non Admin).
     * @throws FieldValidationException Se un campo non supera la validazione.
     * @throws DuplicateEntryException  Se due pasti risultano con lo stesso ordine.
     * @throws DatabaseException        Se la transazione fallisce.
     */
    void modificaPiano(int idPiano, const ModificaPianoInput& input);

    // =========================================================================
    // SEZIONE 11.4 — ASSEGNA PIANO
    // =========================================================================

    /**
     * @brief Assegna un piano nutrizionale a un cliente.
     *
     * Flusso:
     *   1. Auth + RBAC (solo Nutrizionista o Admin).
     *   2. Verifica esistenza piano e cliente.
     *   3. Verifica ownership (il Nutrizionista può assegnare solo propri piani).
     *   4. Validazione date.
     *   5. INSERT INTO assegnazioni_piani.
     *      → Il trigger trg_piani_before_insert_unicita_attivo blocca
     *        se il cliente ha già un piano attivo.
     *      → UNIQUE(id_piano, id_cliente, data_inizio) blocca duplicati.
     *
     * @param input  DTO con idPiano, idCliente, dataInizio, dataFine.
     * @return       ID dell'assegnazione creata.
     *
     * @throws AuthorizationException   Se il Nutrizionista assegna un piano altrui.
     * @throws EntityNotFoundException  Se piano o cliente non esistono.
     * @throws FieldValidationException Se le date non sono valide.
     * @throws AppException             Se il cliente ha già un piano attivo.
     * @throws DatabaseException        Se la query fallisce.
     */
    [[nodiscard]] int64_t assegnaPiano(const AssegnaPianoInput& input);

    // =========================================================================
    // SEZIONE 11.5 — LETTURA E RICERCA
    // =========================================================================

    /**
     * @brief Visualizza un piano completo con tutti i pasti e le voci alimentari.
     *
     * Esegue tre query (piano → pasti → voci) e aggrega in PianoDettaglio.
     * Calcola anche le macro totali del piano (kcalEffettive, proteineG, ecc.)
     * sommando le kcal/macro di ogni voce alimentare.
     *
     * @param idPiano  ID del piano.
     * @return         std::optional<PianoDettaglio> — nullopt se non trovato / non autorizzato.
     *
     * @throws AuthorizationException  Se il chiamante non ha visibilità sul piano.
     */
    [[nodiscard]] std::optional<PianoDettaglio> visualizzaPiano(int idPiano) const;

    /**
     * @brief Ricerca piani nel catalogo con filtri opzionali.
     *
     * @param filtro  Criteri di ricerca (tutti opzionali, con paginazione).
     * @return        Vettore di PianoRecord (senza pasti — usare visualizzaPiano per quelli).
     */
    [[nodiscard]] std::vector<PianoRecord> cercaPiani(const FiltroRicercaPiani& filtro) const;

    /**
     * @brief Tutti i piani creati da un Nutrizionista specifico.
     * @param idNutrizionista  ID del Nutrizionista.
     */
    [[nodiscard]] std::vector<PianoRecord> pianiDelNutrizionista(int idNutrizionista) const;

    /**
     * @brief Assegnazioni attive e storiche di un cliente.
     * @param idCliente  ID del cliente.
     */
    [[nodiscard]] std::vector<AssegnazionePianoRecord> assegnazioniCliente(int idCliente) const;

    /**
     * @brief Tutte le assegnazioni-piano dei clienti seguiti da un
     *        Nutrizionista (una riga per assegnazione, non deduplicata).
     *
     * AGGIUNTA: analogo a WorkoutController::assegnazioniDelTrainer() —
     * pianiDelNutrizionista() restituisce i PIANI creati, non i clienti a
     * cui sono assegnati. Un Nutrizionista neo-registrato riceve un
     * vettore vuoto (bug corretto: la dashboard mostrava clienti demo
     * indipendentemente dai dati reali). La View deduplica per idCliente
     * lato client, sfruttando l'ORDER BY data_inizio DESC.
     *
     * @param idNutrizionista  FK → utenti.id (va passato session.id).
     * @return Vettore di AssegnazionePianoRecord ordinato per data_inizio DESC.
     * @throws AuthenticationException  Se non autenticato.
     */
    [[nodiscard]] std::vector<AssegnazionePianoRecord> assegnazioniDelNutrizionista(int idNutrizionista) const;

    // =========================================================================
    // SEZIONE 11.6 — GESTIONE STATO ASSEGNAZIONE
    // =========================================================================

    /**
     * @brief Modifica lo stato di un'assegnazione piano.
     *
     * Transizioni lecite:
     *   attivo  → completato | sospeso | annullato
     *   sospeso → attivo | annullato
     *   completato / annullato → immutabili
     *
     * @param idAssegnazione  ID dell'assegnazione.
     * @param nuovoStato      Target: "attivo" | "completato" | "sospeso" | "annullato"
     */
    void cambiaStatoAssegnazione(int idAssegnazione, std::string_view nuovoStato);

private:
    // =========================================================================
    // SEZIONE 11.7 — Metodi privati di supporto
    // =========================================================================

    void requireAuthenticated() const;
    void requireNutrizionistaOrAdmin(std::string_view op) const;
    void requireOwnerOrAdmin(int idPiano, std::string_view op) const;
    void requirePianoEsiste(int idPiano) const;
    void requireClienteEsiste(int idCliente) const;
    void requireAlimentoEsiste(int idAlimento) const;
    void requireDataValida(std::string_view data, std::string_view campo) const;

    /** Valida CreaPianoInput: titolo, kcal, ordini pasti, quantità voci. */
    void validaInputCreazione(const CreaPianoInput& input) const;

    /** Valida ModificaPianoInput: campi PATCH + diff pasti. */
    void validaInputModifica(const ModificaPianoInput& input) const;

    /** Valida un singolo PastoInput: nome, ordine, voci. */
    void validaPasto(const PastoInput& pasto, std::string_view contesto) const;

    /** Valida una singola VoceAlimentare: idAlimento > 0, quantitaG in range. */
    void validaVoce(const VoceAlimentare& voce, std::string_view contesto) const;

    /**
     * @brief Inserisce un pasto e tutte le sue voci in transazione corrente.
     * @return ID del pasto inserito.
     */
    int64_t inserisciPasto(int64_t idPiano, const PastoInput& pasto);

    /** Inserisce una voce alimentare in pasto_alimenti. */
    void inserisciVoce(int64_t idPasto, const VoceAlimentare& voce);

    /** Aggiorna nome/ordine/orario di un pasto esistente (UPDATE singolo). */
    void aggiornaPasto(const PastoModifica& mod);

    /** Aggiorna la quantità di una voce esistente (UPDATE singolo). */
    void aggiornaVoce(const VoceAlimentare& voce);

    /** Elimina una voce da pasto_alimenti verificando il contesto. */
    void eliminaVoce(int idVoce, int idPastoContesto);

    // ── Mapper Row → DTO ──────────────────────────────────────────────────

    [[nodiscard]] PianoRecord              rowToPianoRecord(const Row& row) const;
    [[nodiscard]] PastoRecord              rowToPastoRecord(const Row& row) const;
    [[nodiscard]] VoceAlimentare           rowToVoceAlimentare(const Row& row) const;
    [[nodiscard]] AssegnazionePianoRecord  rowToAssegnazionePianoRecord(const Row& row) const;

    // =========================================================================
    // SEZIONE 11.8 — Attributi privati
    // =========================================================================

    DatabaseManager& m_db;
};

} // namespace pforce
