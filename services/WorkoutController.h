// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : controllers/WorkoutController.h
//  Ruolo    : Controller MVC per la gestione dei programmi di allenamento.
//             Espone le quattro operazioni fondamentali richieste:
//               — creaAllenamento   : INSERT in programmi_allenamento + slot in programma_esercizi
//               — modificaAllenamento : UPDATE programma + gestione slot (add/remove/reorder)
//               — assegnaAllenamento : INSERT in assegnazioni_programmi con RBAC e business rule
//               — visualizzaAllenamento : SELECT con JOIN verso esercizi e vista v_rating_programmi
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
//    WorkoutController              ← questo file
//         │  usa
//         ├── DatabaseManager        (query programmi / esercizi / assegnazioni)
//         ├── SessionManager         (RBAC: chi può creare, modificare, assegnare)
//         ├── Validator              (input sanitization)
//         └── Logger                 (audit trail operazioni)
//
//  Tabelle interessate (pforce_schema_v2.sql):
//    — programmi_allenamento    (Sezione 5)
//    — programma_esercizi       (Sezione 6)
//    — assegnazioni_programmi   (Sezione 7)
//    — sessioni                 (Sezione 8, usata per conteggio)
//    — v_rating_programmi       (Vista 12, per visualizzazione con rating)
//
//  RBAC (Role-Based Access Control):
//    — Trainer     : crea, modifica (solo propri), assegna (ai propri clienti)
//    — Admin       : tutte le operazioni su qualunque programma
//    — Cliente     : solo visualizzazione programmi assegnati
//    — Nutrizionista : solo visualizzazione catalogo pubblico
//
//  Business rule critica — max 1 programma attivo per cliente:
//    Il trigger trg_ap_before_insert_unicita_attivo (pforce_triggers.sql)
//    solleva RAISE(ABORT, 'AP_CLIENTE_HA_PROGRAMMA_ATTIVO') se si tenta
//    di assegnare un secondo programma attivo. Il Controller intercetta
//    questo errore e lo converte in un messaggio UI appropriato.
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
// SEZIONE 1 — DTO: SlotEsercizio
//
// Rappresenta una riga della tabella ponte programma_esercizi.
// Usato sia in input (CreaAllenamentoInput) che in output (WorkoutDettaglio).
//
// Terminologia:
//   — "slot" = posizione prescritta nel programma (giorno X, ordine Y)
//   — "slot" ≠ "ExerciseLog" (quello è ciò che il cliente ha realmente fatto)
// =============================================================================

struct SlotEsercizio {
    int                        id{0};           ///< PK di programma_esercizi (0 = nuovo)
    int                        idEsercizio{0};  ///< FK → esercizi.id (obbligatorio)
    std::string                nomeEsercizio;   ///< Denormalizzato dopo JOIN (solo in output)
    int                        settimana{1};    ///< Settimana del programma (≥ 1)
    int                        giorno{1};       ///< Giorno della settimana (1=Lun … 7=Dom)
    int                        ordine{1};       ///< Posizione nell'elenco del giorno (≥ 1)
    int                        serie{3};        ///< Numero di serie prescritte
    std::optional<int>         ripetizioni;     ///< Ripetizioni target (nullopt = AMRAP/tempo)
    std::optional<int>         durataSec;       ///< Durata in secondi (alternativa alle rip.)
    std::optional<double>      pesoKg;          ///< Peso suggerito (facoltativo)
    int                        riposoSec{60};   ///< Recupero in secondi tra le serie
    std::optional<std::string> note;            ///< Note trainer sullo slot
};

// =============================================================================
// SEZIONE 2 — DTO: CreaAllenamentoInput
//
// Parametri per la creazione di un nuovo programma di allenamento.
// Raccoglie metadati + lista iniziale di slot esercizi.
// Il Trainer può creare il programma senza slot (lista vuota) e aggiungerli
// successivamente tramite aggiungiSlot().
// =============================================================================

struct CreaAllenamentoInput {
    std::string                titolo;             ///< Obbligatorio (3-200 caratteri)
    std::optional<std::string> descrizione;        ///< Facoltativo, max 2000 caratteri
    std::optional<int>         idObiettivo;        ///< FK → obiettivi.id
    std::string                livello;            ///< "principiante"|"intermedio"|"avanzato"
    std::optional<int>         durataSettimane;    ///< Durata pianificata (1-104)
    std::optional<int>         sessioniSettimana;  ///< Frequenza settimanale (1-14)
    bool                       pubblico{false};    ///< Visibile nel catalogo pubblico?
    std::vector<SlotEsercizio> slots;              ///< Lista iniziale di esercizi (può essere vuota)
};

// =============================================================================
// SEZIONE 3 — DTO: ModificaAllenamentoInput
//
// Parametri per l'aggiornamento di un programma esistente.
// PATCH semantics: solo i campi optional valorizzati vengono aggiornati.
//
// La modifica degli slot avviene tramite tre sotto-operazioni distinte:
//   — slotsAggiunti   : nuove righe da INSERT in programma_esercizi
//   — slotsModificati : righe esistenti da UPDATE (riconosciute per slot.id)
//   — slotsRimossi    : id di slot da DELETE in programma_esercizi
//
// Design rationale: separare add/update/remove invece di "rimpiazza tutto"
// preserva gli ID degli slot esistenti, evitando di rompere eventuali
// riferimenti futuri nei log delle sessioni.
// =============================================================================

struct ModificaAllenamentoInput {
    std::optional<std::string> titolo;
    std::optional<std::string> descrizione;
    std::optional<int>         idObiettivo;
    std::optional<std::string> livello;
    std::optional<int>         durataSettimane;
    std::optional<int>         sessioniSettimana;
    std::optional<bool>        pubblico;

    std::vector<SlotEsercizio> slotsAggiunti;    ///< Nuovi slot da aggiungere
    std::vector<SlotEsercizio> slotsModificati;  ///< Slot esistenti da modificare (per slot.id)
    std::vector<int>           slotsRimossi;     ///< ID di slot da eliminare
};

// =============================================================================
// SEZIONE 4 — DTO: AssegnaAllenamentoInput
//
// Parametri per assegnare un programma a un cliente.
// Il Trainer che effettua l'assegnazione è determinato dalla sessione corrente.
// =============================================================================

struct AssegnaAllenamentoInput {
    int                        idProgramma;    ///< FK → programmi_allenamento.id
    int                        idCliente;      ///< FK → utenti.id (ruolo='cliente')
    std::string                dataInizio;     ///< ISO 8601 "YYYY-MM-DD"
    std::optional<std::string> dataFine;       ///< Data fine pianificata (facoltativa)
    std::optional<std::string> note;           ///< Note del Trainer sull'assegnazione
};

// =============================================================================
// SEZIONE 5 — DTO: WorkoutRecord
//
// Record piatto del programma per listing e card nella View.
// Non contiene gli slot (caricati separatamente con visualizzaAllenamento()).
// =============================================================================

struct WorkoutRecord {
    int                        id{0};
    std::string                titolo;
    std::optional<std::string> descrizione;
    std::optional<int>         idObiettivo;
    std::optional<std::string> nomeObiettivo;  ///< Denormalizzato da JOIN con obiettivi
    std::string                livello;
    std::optional<int>         durataSettimane;
    std::optional<int>         sessioniSettimana;
    int                        idTrainer{0};
    std::string                nomeTrainer;    ///< Denormalizzato: nome + cognome del trainer
    bool                       pubblico{false};
    std::string                dataCreazione;
    std::optional<std::string> dataModifica;

    // Campi aggregati dalla vista v_rating_programmi
    int                        numFeedback{0};
    std::optional<double>      ratingMedio;    ///< Media voti (nullopt se nessun feedback)
    int                        numAssegnazioni{0};  ///< Quante volte è stato assegnato
};

// =============================================================================
// SEZIONE 6 — DTO: WorkoutDettaglio
//
// Rappresentazione completa del programma: metadati + lista completa di slot.
// Restituito da visualizzaAllenamento().
// =============================================================================

struct WorkoutDettaglio {
    WorkoutRecord              record;   ///< Metadati del programma
    std::vector<SlotEsercizio> slots;    ///< Esercizi prescritti (ordinati per settimana, giorno, ordine)
};

// =============================================================================
// SEZIONE 7 — DTO: AssegnazioneRecord
//
// Record di un'assegnazione programma→cliente, usato nello storico.
// =============================================================================

struct AssegnazioneRecord {
    int                        id{0};
    int                        idProgramma{0};
    std::string                titoloPrograma;
    int                        idCliente{0};
    std::string                nomeCliente;
    int                        idTrainer{0};
    std::string                nomeTrainer;
    std::string                dataInizio;
    std::optional<std::string> dataFine;
    std::string                stato;       ///< "attivo"|"completato"|"sospeso"|"annullato"
    std::optional<std::string> note;
    int                        numSessioniCompletate{0};  ///< Conteggio da sessioni
};

// =============================================================================
// SEZIONE 8 — DTO: FiltroRicercaWorkout
//
// Criteri per la ricerca nel catalogo programmi.
// =============================================================================

struct FiltroRicercaWorkout {
    std::optional<std::string> testoLibero;     ///< Ricerca su titolo e descrizione (LIKE)
    std::optional<std::string> livello;         ///< "principiante"|"intermedio"|"avanzato"
    std::optional<int>         idObiettivo;     ///< Filtra per obiettivo
    std::optional<bool>        soloPublici;     ///< true = solo catalogo pubblico
    std::optional<int>         idTrainer;       ///< Filtra per trainer creatore
    int                        limite{20};
    int                        offset{0};
};

// =============================================================================
// SEZIONE 8b — DTO: SessioneRecord
//
// AGGIUNTA: rappresenta una sessione di allenamento "live" (tabella
// 'sessioni', pforce_schema_v2.sql Sezione 8). La tabella e i suoi trigger
// dedicati (pforce_triggers.sql, Gruppo 5: trg_sessioni_before_insert_
// assegnazione, trg_sessioni_after_update_completa, trg_sessioni_before_
// update_stato) esistevano già nello schema, ma nessun metodo del
// Controller li usava — assegnazioniCliente() interrogava 'sessioni' solo
// in aggregato per il conteggio numSessioniCompletate.
// =============================================================================

struct SessioneRecord {
    int                        id{0};
    int                        idCliente{0};
    std::optional<int>         idAssegnazione;   ///< FK → assegnazioni_programmi.id (nullable)
    std::string                dataInizio;       ///< "YYYY-MM-DD HH:MM:SS"
    std::optional<std::string> dataFine;         ///< valorizzato solo dopo completamento/interruzione
    std::optional<int>         durataSec;        ///< calcolato dal trigger, mai impostato dal Controller
    std::optional<double>      calorieStimate;
    std::string                stato;            ///< "in_corso" | "completata" | "interrotta"
    std::optional<std::string> noteCliente;
};

// =============================================================================
// SEZIONE 8c — DTO: RegistraEsercizioSessioneInput / EsercizioSessioneRecord
//
// Snapshot di quanto realmente eseguito dal cliente per un esercizio
// durante una sessione. Deliberatamente disaccoppiato dallo slot
// pianificato (programma_esercizi): nessuna FK tra le due tabelle nello
// schema, solo lo stesso id_esercizio in comune — un cliente può eseguire
// esercizi diversi da quelli prescritti, o nell'ordine che preferisce.
// =============================================================================

struct RegistraEsercizioSessioneInput {
    int                        idSessione{0};
    int                        idEsercizio{0};
    int                        ordine{1};
    int                        serieEseguite{0};
    std::optional<std::string> ripetizioniEff;   ///< CSV, es. "10,9,8"
    std::optional<double>      pesoKgEff;
    std::optional<int>         durataEffSec;
    bool                       completato{false};
};

struct EsercizioSessioneRecord {
    int                        id{0};
    int                        idSessione{0};
    int                        idEsercizio{0};
    std::string                nomeEsercizio;    ///< Denormalizzato da JOIN
    int                        ordine{1};
    int                        serieEseguite{0};
    std::optional<std::string> ripetizioniEff;
    std::optional<double>      pesoKgEff;
    std::optional<int>         durataEffSec;
    bool                       completato{false};
};

// =============================================================================
// SEZIONE 9 — CLASSE WorkoutController
// =============================================================================

class WorkoutController {
public:
    // =========================================================================
    // SEZIONE 9.1 — Costruttore
    // =========================================================================

    /**
     * @brief Costruisce il controller iniettando la dipendenza dal DB.
     * @param db  DatabaseManager aperto e inizializzato.
     */
    explicit WorkoutController(DatabaseManager& db);

    WorkoutController(const WorkoutController&)            = delete;
    WorkoutController& operator=(const WorkoutController&) = delete;
    WorkoutController(WorkoutController&&)                 = default;
    WorkoutController& operator=(WorkoutController&&)      = default;
    ~WorkoutController() = default;

    // =========================================================================
    // SEZIONE 9.2 — CREA ALLENAMENTO
    // =========================================================================

    /**
     * @brief Crea un nuovo programma di allenamento con i suoi slot esercizi.
     *
     * Flusso completo:
     *   1. Autenticazione e autorizzazione (solo Trainer o Admin).
     *   2. Validazione input (titolo, livello, durataSettimane, slots).
     *   3. Verifica esistenza esercizi referenziati negli slot.
     *   4. Transazione atomica:
     *        a. INSERT INTO programmi_allenamento → restituisce idProgramma.
     *        b. INSERT INTO programma_esercizi per ogni slot (se presenti).
     *   5. Log audit.
     *
     * @param input  DTO con tutti i dati del programma e degli slot.
     * @return       ID del programma appena creato.
     *
     * @throws AuthorizationException    Se il chiamante non è Trainer o Admin.
     * @throws FieldValidationException  Se titolo, livello o slot non sono validi.
     * @throws EntityNotFoundException   Se un id_esercizio negli slot non esiste.
     * @throws DatabaseException         Se la transazione DB fallisce.
     */
    [[nodiscard]] int64_t creaAllenamento(const CreaAllenamentoInput& input);

    // =========================================================================
    // SEZIONE 9.3 — MODIFICA ALLENAMENTO
    // =========================================================================

    /**
     * @brief Aggiorna metadati e composizione di un programma esistente.
     *
     * Flusso:
     *   1. Autenticazione + autorizzazione (Trainer = solo propri; Admin = tutti).
     *   2. Verifica esistenza programma.
     *   3. Controllo "modificabile": blocca se ci sono assegnazioni attive
     *      (policy: non si modifica un programma che un cliente sta seguendo).
     *      L'Admin può forzare la modifica ignorando questo blocco.
     *   4. Validazione PATCH (solo campi valorizzati).
     *   5. Transazione atomica:
     *        a. UPDATE programmi_allenamento (solo campi non-nullopt).
     *        b. INSERT slot aggiunti.
     *        c. UPDATE slot modificati.
     *        d. DELETE slot rimossi.
     *   6. Il trigger trg_programmi_after_update_timestamp aggiorna data_modifica.
     *
     * @param idProgramma  ID del programma da modificare.
     * @param input        DTO con i campi da aggiornare (PATCH semantics).
     *
     * @throws AuthorizationException   Se il Trainer tenta di modificare un programma altrui.
     * @throws EntityNotFoundException  Se il programma non esiste.
     * @throws AppException             Se il programma ha assegnazioni attive (e il chiamante non è Admin).
     * @throws FieldValidationException Se un campo non supera la validazione.
     * @throws DatabaseException        Se la transazione fallisce.
     */
    void modificaAllenamento(int idProgramma, const ModificaAllenamentoInput& input);

    // =========================================================================
    // SEZIONE 9.4 — ASSEGNA ALLENAMENTO
    // =========================================================================

    /**
     * @brief Assegna un programma di allenamento a un cliente.
     *
     * Flusso:
     *   1. Autenticazione + autorizzazione (solo Trainer o Admin).
     *   2. Verifica esistenza programma e cliente.
     *   3. Verifica che il cliente abbia ruolo 'cliente'.
     *   4. Verifica che il programma appartenga al Trainer chiamante
     *      (o che il chiamante sia Admin).
     *   5. Verifica data_inizio valida (formato ISO 8601, non nel passato remoto).
     *   6. INSERT INTO assegnazioni_programmi.
     *      → Il trigger trg_ap_before_insert_unicita_attivo blocca se il cliente
     *        ha già un programma attivo. L'errore è intercettato e convertito
     *        in ProgrammaAttivoException con messaggio UI appropriato.
     *   7. Log audit.
     *
     * @param input  DTO con idProgramma, idCliente, dataInizio, dataFine, note.
     * @return       ID dell'assegnazione creata.
     *
     * @throws AuthorizationException   Se il Trainer tenta di assegnare un programma altrui.
     * @throws EntityNotFoundException  Se programma o cliente non esistono.
     * @throws FieldValidationException Se data_inizio non è valida.
     * @throws AppException             Se il cliente ha già un programma attivo (da trigger DB).
     * @throws DatabaseException        Se la query fallisce.
     */
    [[nodiscard]] int64_t assegnaAllenamento(const AssegnaAllenamentoInput& input);

    // =========================================================================
    // SEZIONE 9.5 — VISUALIZZA ALLENAMENTO
    // =========================================================================

    /**
     * @brief Restituisce il dettaglio completo di un programma con i suoi slot.
     *
     * Esegue due query:
     *   1. SELECT su programmi_allenamento con JOIN obiettivi e utenti (nomi).
     *   2. SELECT su programma_esercizi con JOIN esercizi (nome esercizio).
     * Il risultato è aggregato in WorkoutDettaglio.
     *
     * Visibilità (RBAC):
     *   — Admin    : tutti i programmi.
     *   — Trainer  : propri + pubblici altrui.
     *   — Cliente  : solo i programmi assegnati a lui.
     *   — Nutrizionista : solo i programmi pubblici.
     *
     * @param idProgramma  ID del programma da visualizzare.
     * @return             std::optional<WorkoutDettaglio> — nullopt se non trovato/non autorizzato.
     *
     * @throws AuthorizationException  Se l'utente non ha i permessi di lettura.
     * @throws DatabaseException       Se la query fallisce.
     */
    [[nodiscard]] std::optional<WorkoutDettaglio> visualizzaAllenamento(int idProgramma) const;

    // =========================================================================
    // SEZIONE 9.6 — RICERCA NEL CATALOGO
    // =========================================================================

    /**
     * @brief Ricerca programmi nel catalogo con filtri multipli opzionali.
     *
     * Costruisce la WHERE clause dinamicamente (Specification pattern).
     * Include il rating medio dalla vista v_rating_programmi tramite LEFT JOIN.
     *
     * @param filtro  Criteri di ricerca (tutti opzionali).
     * @return        Vettore di WorkoutRecord (senza slot — usare visualizzaAllenamento per quelli).
     *
     * @throws AuthorizationException  Se il cliente tenta di vedere tutti i programmi.
     */
    [[nodiscard]] std::vector<WorkoutRecord> cercaAllenamenti(
        const FiltroRicercaWorkout& filtro) const;

    /**
     * @brief Restituisce tutti i programmi creati da un Trainer specifico.
     *
     * Shortcut per cercaAllenamenti() con filtro.idTrainer valorizzato.
     * Usato dalla dashboard Trainer per il proprio elenco programmi.
     *
     * @param idTrainer  ID del Trainer.
     * @return           Vettore di WorkoutRecord.
     */
    [[nodiscard]] std::vector<WorkoutRecord> programmiDelTrainer(int idTrainer) const;

    /**
     * @brief Restituisce le assegnazioni attive di un cliente.
     *
     * Utile per la dashboard Cliente: mostra il programma in corso.
     *
     * @param idCliente  ID del cliente.
     * @return           Vettore di AssegnazioneRecord (di solito 0 o 1 elementi attivi).
     *
     * @throws AuthorizationException  Se il chiamante non ha i permessi.
     */
    [[nodiscard]] std::vector<AssegnazioneRecord> assegnazioniCliente(int idCliente) const;

    /**
     * @brief Restituisce tutte le assegnazioni-programma dei clienti seguiti
     *        da un Trainer (una riga per ogni assegnazione, non deduplicata).
     *
     * AGGIUNTA: mancava un modo per un Trainer di sapere "quali sono i miei
     * clienti" — programmiDelTrainer() restituisce i PROGRAMMI creati dal
     * Trainer, non i clienti a cui sono stati assegnati. Un Trainer
     * neo-registrato (nessuna assegnazione) riceve correttamente un vettore
     * vuoto: prima di questa aggiunta la dashboard mostrava una tabella
     * statica demo indipendentemente dai dati reali (bug segnalato
     * dall'utente: "alla prima registrazione non devo trovare già dei
     * clienti che seguo").
     *
     * La View deriva la lista clienti distinti raggruppando per idCliente:
     * essendo il risultato ORDER BY data_inizio DESC, la prima occorrenza
     * di ciascun idCliente è già l'assegnazione più recente.
     *
     * @param idTrainer  FK → utenti.id del Trainer (va passato session.id,
     *                   mai un valore fornito dal client — stesso pattern
     *                   già usato per le sessioni di allenamento live).
     * @return Vettore di AssegnazioneRecord ordinato per data_inizio DESC.
     * @throws AuthenticationException  Se non autenticato.
     */
    [[nodiscard]] std::vector<AssegnazioneRecord> assegnazioniDelTrainer(int idTrainer) const;

    // =========================================================================
    // SEZIONE 9.7 — GESTIONE STATO ASSEGNAZIONE
    // =========================================================================

    /**
     * @brief Cambia lo stato di un'assegnazione (es. attivo → completato).
     *
     * Stati ammessi: "attivo" | "completato" | "sospeso" | "annullato"
     * Transizioni permesse (business rule):
     *   attivo → completato | sospeso | annullato
     *   sospeso → attivo | annullato
     *   completato → (immutabile)
     *   annullato  → (immutabile)
     *
     * @param idAssegnazione  ID dell'assegnazione.
     * @param nuovoStato      Nuovo stato target.
     *
     * @throws AuthorizationException   Se il chiamante non è Trainer o Admin.
     * @throws EntityNotFoundException  Se l'assegnazione non esiste.
     * @throws AppException             Se la transizione di stato non è permessa.
     */
    void cambiaStatoAssegnazione(int idAssegnazione, std::string_view nuovoStato);

    // =========================================================================
    // SEZIONE 9.7b — SESSIONI DI ALLENAMENTO (live)
    //
    // Flusso: scheda del giorno → avvio sessione → log per esercizio
    // (ripetuto per ogni esercizio svolto) → completamento/interruzione.
    // =========================================================================

    /**
     * @brief Restituisce gli esercizi pianificati "per oggi" nel programma
     *        attivo del cliente.
     *
     * AGGIUNTA: "oggi" è calcolato lato Controller così — giorno = giorno
     * della settimana ISO corrente (1=Lunedì...7=Domenica); settimana =
     * ciclo di durata_settimane del programma a partire dalla data_inizio
     * dell'assegnazione attiva (se durata_settimane non è impostata si
     * assume una singola settimana ripetuta). Nessuna decisione di design
     * precedente esisteva su questo punto (il campo era pensato solo per
     * la pianificazione del Trainer, mai per il "cosa faccio oggi" del
     * Cliente): scelta pragmatica, documentata qui per trasparenza.
     *
     * Nessuna assegnazione attiva, o nessuno slot per il giorno/settimana
     * calcolati, restituisce un vettore vuoto (rispettivamente "nessun
     * programma" e "giorno di riposo" — la View li distingue interrogando
     * anche assegnazioniCliente()).
     *
     * @param idCliente  ID del cliente.
     * @return           Slot pianificati per oggi (può essere vuoto).
     *
     * @throws AuthorizationException  Se il chiamante non è il cliente stesso o Admin.
     */
    [[nodiscard]] std::vector<SlotEsercizio> schedaOggi(int idCliente) const;

    /**
     * @brief Restituisce la sessione 'in_corso' del cliente, se esiste.
     *
     * Usata dalla View all'apertura della pagina per capire se riprendere
     * una sessione già avviata (es. dopo un refresh del browser) invece di
     * offrire di nuovo "Avvia sessione".
     *
     * @param idCliente  ID del cliente.
     * @return           std::optional<SessioneRecord> — nullopt se nessuna sessione attiva.
     * @throws AuthorizationException  Se il chiamante non è il cliente stesso o Admin.
     */
    [[nodiscard]] std::optional<SessioneRecord> sessioneAttivaCliente(int idCliente) const;

    /**
     * @brief Avvia una nuova sessione di allenamento per il cliente.
     *
     * id_assegnazione viene popolato automaticamente con l'assegnazione
     * 'attivo' del cliente, se presente (altrimenti resta NULL: sessione
     * libera, non legata a un programma).
     *
     * @param idCliente  ID del cliente che avvia la sessione.
     * @return           ID della nuova sessione.
     *
     * @throws AuthorizationException     Se il chiamante non è il cliente stesso o Admin.
     * @throws DatabaseConstraintException Se il cliente ha già una sessione 'in_corso',
     *         oppure se l'assegnazione attiva non appartiene al cliente
     *         (trigger trg_sessioni_before_insert_assegnazione, codici
     *         SESSIONE_CLIENTE_GIA_IN_CORSO / SESSIONE_ASSEGNAZIONE_NON_APPARTIENE_AL_CLIENTE).
     */
    [[nodiscard]] int64_t avviaSessione(int idCliente);

    /**
     * @brief Registra (o aggiorna) quanto eseguito per un esercizio nella sessione.
     *
     * Upsert applicativo su (id_sessione, id_esercizio, ordine): se esiste
     * già una riga per quella combinazione viene aggiornata (il cliente
     * può correggere i valori prima di passare all'esercizio successivo),
     * altrimenti viene inserita una nuova riga.
     *
     * @param input  Dati dell'esercizio eseguito.
     *
     * @throws AuthorizationException   Se la sessione non appartiene al chiamante (o Admin).
     * @throws EntityNotFoundException  Se la sessione o l'esercizio non esistono.
     * @throws AppException             Se la sessione non è 'in_corso'.
     */
    void registraEsercizioSessione(const RegistraEsercizioSessioneInput& input);

    /**
     * @brief Restituisce gli esercizi registrati per una sessione, ordinati per `ordine`.
     * @param idSessione  ID della sessione.
     * @return            Vettore di EsercizioSessioneRecord.
     * @throws AuthorizationException  Se la sessione non appartiene al chiamante (o Admin).
     */
    [[nodiscard]] std::vector<EsercizioSessioneRecord> eserciziSessione(int idSessione) const;

    /**
     * @brief Completa una sessione 'in_corso'.
     *
     * Aggiorna solo `stato` (+ opzionalmente note_cliente): data_fine e
     * durata_sec sono calcolati automaticamente dal trigger
     * trg_sessioni_after_update_completa — il Controller non li imposta
     * mai direttamente, per non rischiare disallineamenti con la logica
     * del trigger.
     *
     * @param idSessione   ID della sessione da completare.
     * @param noteCliente  Note facoltative del cliente sulla sessione.
     *
     * @throws AuthorizationException      Se la sessione non appartiene al chiamante (o Admin).
     * @throws EntityNotFoundException     Se la sessione non esiste.
     * @throws DatabaseConstraintException Se la transizione di stato non è permessa
     *         (trigger trg_sessioni_before_update_stato, codici
     *         SESSIONE_STATO_FINALE_NON_MODIFICABILE / SESSIONE_TRANSIZIONE_STATO_NON_VALIDA).
     */
    void completaSessione(int idSessione, std::optional<std::string> noteCliente = std::nullopt);

    /**
     * @brief Interrompe (abbandona) una sessione 'in_corso'.
     * Stessa semantica di completaSessione(), ma stato → 'interrotta'.
     * @param idSessione  ID della sessione da interrompere.
     */
    void interrompiSessione(int idSessione);

private:
    // =========================================================================
    // SEZIONE 9.8 — Metodi privati di supporto
    // =========================================================================

    /** Richiede sessione autenticata. */
    void requireAuthenticated() const;

    /** Richiede ruolo Trainer o Admin. */
    void requireTrainerOrAdmin(std::string_view op) const;

    /**
     * @brief Verifica che il chiamante sia il Trainer proprietario del programma
     *        oppure un Admin. Lancia AuthorizationException altrimenti.
     */
    void requireOwnerOrAdmin(int idProgramma, std::string_view op) const;

    /** Verifica esistenza programma; lancia EntityNotFoundException se assente. */
    void requireProgrammaEsiste(int idProgramma) const;

    /** Verifica esistenza cliente con ruolo 'cliente'. */
    void requireClienteEsiste(int idCliente) const;

    /** Verifica esistenza esercizio nella libreria. */
    void requireEsercizioEsiste(int idEsercizio) const;

    /** Verifica che la data sia in formato ISO 8601 YYYY-MM-DD. */
    void requireDataValida(std::string_view data, std::string_view campo) const;

    /**
     * @brief Valida tutti i campi di CreaAllenamentoInput.
     * @throws FieldValidationException al primo campo non valido.
     */
    void validaInputCreazione(const CreaAllenamentoInput& input) const;

    /**
     * @brief Valida i campi valorizzati di ModificaAllenamentoInput.
     * @throws FieldValidationException al primo campo non valido.
     */
    void validaInputModifica(const ModificaAllenamentoInput& input) const;

    /**
     * @brief Valida un singolo SlotEsercizio (serie, giorno, ordine, settimana).
     * @throws FieldValidationException se i valori sono fuori range.
     */
    void validaSlot(const SlotEsercizio& slot, std::string_view contesto) const;

    /**
     * @brief Inserisce un singolo slot nella tabella programma_esercizi.
     * Chiamato all'interno di una transazione.
     */
    void inserisciSlot(int64_t idProgramma, const SlotEsercizio& slot);

    /**
     * @brief Aggiorna un singolo slot esistente (UPDATE per slot.id).
     * Chiamato all'interno di una transazione.
     */
    void aggiornaSlot(const SlotEsercizio& slot);

    /**
     * @brief Elimina uno slot per ID da programma_esercizi.
     * Chiamato all'interno di una transazione.
     * @throws EntityNotFoundException se lo slot non esiste.
     */
    void eliminaSlot(int idSlot, int idProgrammaContesto);

    /**
     * @brief Converte una Row DB in WorkoutRecord (con JOIN denormalized fields).
     */
    [[nodiscard]] WorkoutRecord rowToWorkoutRecord(const Row& row) const;

    /**
     * @brief Converte una Row DB in SlotEsercizio.
     */
    [[nodiscard]] SlotEsercizio rowToSlotEsercizio(const Row& row) const;

    /**
     * @brief Converte una Row DB in AssegnazioneRecord.
     */
    [[nodiscard]] AssegnazioneRecord rowToAssegnazioneRecord(const Row& row) const;

    /**
     * @brief Verifica che la sessione appartenga al cliente chiamante, oppure
     *        che il chiamante sia Admin. Lancia AuthorizationException
     *        altrimenti, EntityNotFoundException se la sessione non esiste.
     * @return id_cliente proprietario della sessione (utile ai chiamanti
     *         che devono comunque conoscerlo, es. avviaSessione-adiacenti).
     */
    int requireProprietarioSessioneOAdmin(int idSessione, std::string_view op) const;

    /**
     * @brief Implementazione condivisa di completaSessione()/interrompiSessione():
     *        aggiorna solo la colonna `stato` (+ note_cliente se fornite),
     *        lasciando data_fine/durata_sec al trigger DB.
     * @throws AppException  Se la transizione di stato non è permessa
     *         (intercetta e traduce il DatabaseConstraintException dal trigger).
     */
    void cambiaStatoSessione(int idSessione, std::string_view nuovoStato,
                              const std::optional<std::string>& noteCliente);

    /**
     * @brief Converte una Row DB in SessioneRecord.
     */
    [[nodiscard]] SessioneRecord rowToSessioneRecord(const Row& row) const;

    /**
     * @brief Converte una Row DB in EsercizioSessioneRecord (con JOIN nome esercizio).
     */
    [[nodiscard]] EsercizioSessioneRecord rowToEsercizioSessioneRecord(const Row& row) const;

    // =========================================================================
    // SEZIONE 9.9 — Attributi privati
    // =========================================================================

    DatabaseManager& m_db;  ///< Riferimento non-owned al DatabaseManager.
};

} // namespace pforce
