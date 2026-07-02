/**
 * @file    WorkoutSession.h
 * @brief   Entità che rappresenta una singola sessione di allenamento eseguita.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   WorkoutSession modella la tabella `sessioni` e la tabella di dettaglio
 *   `sessione_esercizi`. Rappresenta l'esecuzione concreta di un Workout
 *   da parte di un Cliente in una data e ora specifica.
 *
 *   Mentre Workout è il "progetto" (cosa fare), WorkoutSession è il
 *   "diario" (cosa è stato effettivamente fatto): pesi reali, ripetizioni
 *   effettive, note personali del Cliente.
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 8) ─────────────
 *   sessioni          → id, id_cliente, id_assegnazione, data_inizio,
 *                       data_fine, durata_sec, calorie_bruciate,
 *                       stato, note_cliente
 *   sessione_esercizi → id, id_sessione, id_esercizio, ordine_esecuzione,
 *                       serie_eseguite, ripetizioni_eff (JSON), peso_eff_kg,
 *                       note_esercizio, completato
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • StatoSessione è un enum class che replica il CHECK constraint del DB.
 *   • ExerciseLog (struct interna) aggrega i dati di una riga sessione_esercizi.
 *     Il campo `ripetizioni_eff` è un vettore<int>: la serializzazione JSON
 *     (per il DB) è responsabilità del DAO, non del Model.
 *   • La durata in secondi è calcolata da getCalcolaDurata() usando
 *     std::chrono — non dipende dal DB: il DAO popola dataInizio/dataFine
 *     e il Model calcola la durata in modo lazy.
 *   • completaSessione() è l'unico metodo che impone una transizione di
 *     stato valida: ATTIVA → COMPLETATA. Le altre transizioni (es. INTERROTTA)
 *     passano per interrompiSessione(). Questo applica il pattern State
 *     senza la complessità di classi State separate.
 *
 * POSIZIONE NEL PROGETTO: models/WorkoutSession.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include <string>
#include <vector>
#include <chrono>
#include <optional>
#include <cstdint>

namespace pforce {

// ─── Enumerazioni di dominio ──────────────────────────────────────────────────

/**
 * @brief Stato del ciclo di vita di una sessione di allenamento.
 *
 * Replica il CHECK constraint del DB:
 *   CHECK(stato IN ('ATTIVA','COMPLETATA','INTERROTTA','PIANIFICATA'))
 *
 * Macchina a stati:
 *   PIANIFICATA ──► ATTIVA ──► COMPLETATA
 *                       └────► INTERROTTA
 */
enum class StatoSessione : uint8_t {
    PIANIFICATA = 0,  ///< Sessione schedulata ma non ancora iniziata
    ATTIVA      = 1,  ///< Sessione in corso (timer avviato)
    COMPLETATA  = 2,  ///< Sessione portata a termine con successo
    INTERROTTA  = 3   ///< Sessione abbandonata prima del completamento
};

// ─── Struct ausiliaria: log di un singolo esercizio ──────────────────────────

/**
 * @brief Rappresenta una riga di `sessione_esercizi` — il log di un esercizio
 *        eseguito durante la sessione.
 *
 * I dati qui sono "effettivi" (ciò che il Cliente ha realmente fatto),
 * a differenza di WorkoutExerciseSlot che contiene i valori "prescritti".
 */
struct ExerciseLog {
    int              id;               ///< PK di sessione_esercizi
    int              idEsercizio;      ///< FK → esercizi.id
    std::string      nomeEsercizio;    ///< Denormalizzato (JOIN DAO)
    int              ordineEsecuzione; ///< Ordine in cui è stato eseguito nella sessione
    int              serieEseguite;    ///< Numero di serie completate
    std::vector<int> ripetizioniEff;  ///< Ripetizioni per ogni serie [12, 10, 9]
    double           pesoEffKg;       ///< Peso usato effettivamente in kg
    std::string      noteEsercizio;   ///< Note libere del Cliente sull'esercizio
    bool             completato;       ///< true = l'esercizio è stato portato a termine
};

// ─── Classe WorkoutSession ────────────────────────────────────────────────────

/**
 * @brief Registra l'esecuzione di una sessione di allenamento da parte di un Cliente.
 *
 * WorkoutSession è il "diario" dell'allenamento: tiene traccia dei dati
 * reali (pesi, ripetizioni effettive, durata, calorie) in contrasto con
 * i valori prescritti nel Workout.
 *
 * Il Controller (WorkoutController) usa questa classe per:
 *   1. Creare una sessione PIANIFICATA al momento dell'assegnazione.
 *   2. Avviarla (→ ATTIVA) quando il Cliente fa click su "Inizia allenamento".
 *   3. Aggiungere ExerciseLog man mano che il Cliente completa gli esercizi.
 *   4. Completarla (→ COMPLETATA) o interromperla (→ INTERROTTA).
 */
class WorkoutSession {
public:
    // ── Tipo alias per chiarezza chrono ───────────────────────────────────
    using TimePoint = std::chrono::system_clock::time_point;

    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO per ricostruire dal DB.
     *
     * @param id              PK della tabella sessioni (0 = nuova, non persistita)
     * @param idCliente       FK → utenti.id (Cliente che esegue la sessione)
     * @param idAssegnazione  FK → assegnazioni_programmi.id (origine della sessione)
     * @param stato           Stato corrente del ciclo di vita
     * @param dataInizio      Timestamp inizio sessione
     */
    WorkoutSession(int         id,
                   int         idCliente,
                   int         idAssegnazione,
                   StatoSessione stato,
                   TimePoint   dataInizio);

    /**
     * @brief Costruttore "nuova sessione" — da usare quando il Cliente avvia
     *        un allenamento. Lo stato parte da ATTIVA, dataInizio = now().
     *
     * @param idCliente      FK → utenti.id
     * @param idAssegnazione FK → assegnazioni_programmi.id
     */
    WorkoutSession(int idCliente, int idAssegnazione);

    ~WorkoutSession() = default;

    WorkoutSession(const WorkoutSession&)            = delete;
    WorkoutSession& operator=(const WorkoutSession&) = delete;

    WorkoutSession(WorkoutSession&&) noexcept            = default;
    WorkoutSession& operator=(WorkoutSession&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int              getId()             const noexcept { return id_;             }
    [[nodiscard]] int              getIdCliente()      const noexcept { return idCliente_;      }
    [[nodiscard]] int              getIdAssegnazione() const noexcept { return idAssegnazione_; }
    [[nodiscard]] StatoSessione    getStato()          const noexcept { return stato_;          }
    [[nodiscard]] TimePoint        getDataInizio()     const noexcept { return dataInizio_;     }
    [[nodiscard]] double           getCalorieBruciate()const noexcept { return calorieBruciate_;}
    [[nodiscard]] const std::string& getNoteCliente()  const noexcept { return noteCliente_;   }

    /** @brief Data/ora di fine. Vuoto se la sessione non è ancora terminata. */
    [[nodiscard]] const std::optional<TimePoint>& getDataFine() const noexcept { return dataFine_; }

    /** @brief Log degli esercizi eseguiti (righe di sessione_esercizi). */
    [[nodiscard]] const std::vector<ExerciseLog>& getLogs() const noexcept { return exerciseLogs_; }

    // ── Setter di base ────────────────────────────────────────────────────

    void setId(int id)                         noexcept { id_               = id;    }
    void setCalorieBruciate(double cal)        noexcept { calorieBruciate_  = cal;   }
    void setNoteCliente(std::string_view note);

    // ── Ciclo di vita della sessione (State machine) ──────────────────────

    /**
     * @brief Avvia la sessione: PIANIFICATA → ATTIVA.
     *        Imposta dataInizio = now() se non già impostata.
     *        Lancia std::logic_error se lo stato non è PIANIFICATA.
     */
    void avviaSessione();

    /**
     * @brief Completa la sessione: ATTIVA → COMPLETATA.
     *        Imposta dataFine = now() e calcola la durata.
     *        Lancia std::logic_error se lo stato non è ATTIVA.
     *
     * @param calorieBruciate Calorie finali calcolate dal Service
     */
    void completaSessione(double calorieBruciate = 0.0);

    /**
     * @brief Interrompe la sessione: ATTIVA → INTERROTTA.
     *        Salva dataFine per calcolare la durata parziale.
     *        Lancia std::logic_error se lo stato non è ATTIVA.
     */
    void interrompiSessione();

    // ── Gestione log esercizi ─────────────────────────────────────────────

    /**
     * @brief Registra l'esecuzione di un esercizio durante la sessione.
     *        Lancia std::invalid_argument se i dati del log non sono validi.
     *        Lancia std::logic_error se la sessione non è ATTIVA.
     */
    void aggiungiLog(const ExerciseLog& log);

    /**
     * @brief Aggiorna il log di un esercizio già registrato (es. correzione
     *        delle ripetizioni dopo la serie).
     * @return true se il log è stato trovato e aggiornato
     */
    bool aggiornaLog(int idLog, const ExerciseLog& datiAggiornati);

    /** @brief Svuota tutti i log (usato esclusivamente dal DAO in ricostruzione). */
    void svuotaLogs() noexcept { exerciseLogs_.clear(); }

    // ── Query di convenienza ──────────────────────────────────────────────

    /**
     * @brief Calcola la durata della sessione in secondi.
     *        Se la sessione è ancora ATTIVA, calcola la durata fino a now().
     * @return Durata in secondi (0 se la sessione è PIANIFICATA)
     */
    [[nodiscard]] long long getDurataSec() const noexcept;

    /**
     * @brief Calcola il volume totale della sessione (somma di serie × rip × peso).
     *        Utile per il grafico progressi nella dashboard del Cliente.
     * @return Volume totale in kg
     */
    [[nodiscard]] double getVolumeTotaleKg() const noexcept;

    /**
     * @brief Restituisce il numero di esercizi completati (completato == true).
     */
    [[nodiscard]] int getNumEserciziCompletati() const noexcept;

    /**
     * @brief Converte lo stato in stringa leggibile per la View.
     * @return "Attiva" | "Completata" | "Interrotta" | "Pianificata"
     */
    [[nodiscard]] std::string statoToString() const;

    /**
     * @brief Ritorna true se la sessione è in uno stato terminale
     *        (COMPLETATA o INTERROTTA) — utile nei Service per decidere
     *        se consentire ulteriori modifiche.
     */
    [[nodiscard]] bool isTerminata() const noexcept;

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const WorkoutSession& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const WorkoutSession& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB (tabella sessioni) ────────────────────────

    int                      id_;               ///< PK tabella sessioni
    int                      idCliente_;        ///< FK → utenti.id (Cliente)
    int                      idAssegnazione_;   ///< FK → assegnazioni_programmi.id
    StatoSessione            stato_;            ///< Stato corrente
    TimePoint                dataInizio_;       ///< Timestamp avvio sessione
    std::optional<TimePoint> dataFine_;         ///< Timestamp fine (nullable nel DB)
    double                   calorieBruciate_;  ///< Calorie stimate bruciate
    std::string              noteCliente_;      ///< Note libere del Cliente

    // ── Relazioni caricate dal DAO (tabella sessione_esercizi) ────────────

    std::vector<ExerciseLog> exerciseLogs_;    ///< Log degli esercizi eseguiti
};

} // namespace pforce
