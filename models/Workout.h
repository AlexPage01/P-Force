/**
 * @file    Workout.h
 * @brief   Entità che rappresenta un programma di allenamento in P-Force.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   Workout modella la tabella `programmi_allenamento` e la tabella ponte
 *   `programma_esercizi`.  Un Workout è creato da un Trainer e può essere
 *   assegnato a più Clienti tramite `assegnazioni_programmi` (non modellata
 *   qui: responsabilità di AssigmentService + Assegnazione<Workout>).
 *
 *   Il Workout contiene una collezione di WorkoutExerciseSlot: ogni slot
 *   rappresenta una riga della tabella ponte con tutti i parametri di
 *   prescrizione (serie, ripetizioni, peso, recupero, ordine, giorno).
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 5-6) ───────────
 *   programmi_allenamento → id, titolo, descrizione, obiettivo_id, livello,
 *                           durata_settimane, sessioni_settimana,
 *                           id_trainer, pubblico, data_creazione
 *   programma_esercizi    → id, id_programma, id_esercizio, settimana,
 *                           giorno, ordine, serie, ripetizioni_target,
 *                           peso_kg, recupero_sec, note
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • WorkoutExerciseSlot è una struct interna che aggrega tutti i parametri
 *     di prescrizione. Espone anche il nome dell'esercizio (denormalizzato
 *     dopo la JOIN nel DAO) per evitare lookup aggiuntivi nella View.
 *   • Il Workout non contiene oggetti Exercise completi: solo
 *     WorkoutExerciseSlot con l'id FK. Questo rispetta la separazione di
 *     carico ("lazy" in ottica DAO): il Service decide se caricare i dettagli.
 *   • Copy DELETED, Move ENABLED — coerente con il resto della gerarchia.
 *   • getLivello() restituisce LivelloDifficolta (riuso enum da Exercise.h).
 *
 * POSIZIONE NEL PROGETTO: models/Workout.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include "Exercise.h"  // per LivelloDifficolta (enum riusato)

#include <string>
#include <vector>
#include <optional>
#include <chrono>
#include <cstdint>

namespace pforce {

// ─── Struct ausiliaria: slot di prescrizione ─────────────────────────────────

/**
 * @brief Rappresenta una riga della tabella ponte `programma_esercizi`.
 *
 * Ogni slot prescrive un esercizio specifico per una determinata
 * settimana, giorno e posizione (ordine) nel programma.
 * I campi numerici hanno valori di default ragionevoli per non appesantire
 * la costruzione nel DAO quando alcuni campi sono NULL nel DB.
 */
struct WorkoutExerciseSlot {
    int         id;                  ///< PK della riga in programma_esercizi
    int         idEsercizio;         ///< FK → esercizi.id
    std::string nomeEsercizio;       ///< Denormalizzato (JOIN DAO) per la View
    int         settimana;           ///< Numero settimana del programma (1-based)
    int         giorno;              ///< Giorno della settimana (1=Lun … 7=Dom)
    int         ordine;              ///< Posizione nello slot del giorno (1-based)
    int         serie;               ///< Numero di serie prescritte
    int         ripetizioni;         ///< Ripetizioni per serie (0 = AMRAP/time-based)
    double      pesoKg;              ///< Peso prescritto in kg (0.0 = corpo libero)
    int         recuperoSec;         ///< Recupero in secondi tra le serie
    std::string note;                ///< Note aggiuntive del Trainer (opzionale)
};

// ─── Classe Workout ───────────────────────────────────────────────────────────

/**
 * @brief Rappresenta un programma di allenamento strutturato.
 *
 * Un Workout è composto da N WorkoutExerciseSlot organizzati per settimana
 * e giorno. La struttura permette programmi multisettimanali con progressione
 * (settimana 1: carichi bassi → settimana 4: massimali).
 *
 * Il Workout è creato da un Trainer (getIdTrainer()) e può essere reso
 * pubblico (isPubblico()) per condividerlo con altri Trainer della piattaforma.
 */
class Workout {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO.
     *
     * @param id               PK della tabella programmi_allenamento (0 = nuovo)
     * @param titolo           Nome del programma (es. "Push Pull Legs 6gg")
     * @param descrizione      Descrizione testuale degli obiettivi
     * @param idObiettivo      FK → obiettivi.id
     * @param livello          Livello di difficoltà (riusa LivelloDifficolta)
     * @param durataSettimane  Durata del ciclo in settimane
     * @param sessioniSettimana Frequenza settimanale consigliata
     * @param idTrainer        FK → utenti.id (Trainer proprietario)
     * @param pubblico         true = visibile ad altri Trainer
     */
    Workout(int               id,
            std::string       titolo,
            std::string       descrizione,
            int               idObiettivo,
            LivelloDifficolta livello,
            int               durataSettimane,
            int               sessioniSettimana,
            int               idTrainer,
            bool              pubblico);

    /** @brief Costruttore "nuovo workout" — id = 0, sarà impostato dal DAO dopo INSERT. */
    Workout(std::string       titolo,
            std::string       descrizione,
            int               idObiettivo,
            LivelloDifficolta livello,
            int               durataSettimane,
            int               sessioniSettimana,
            int               idTrainer,
            bool              pubblico);

    ~Workout() = default;

    Workout(const Workout&)            = delete;
    Workout& operator=(const Workout&) = delete;

    Workout(Workout&&) noexcept            = default;
    Workout& operator=(Workout&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int                getId()               const noexcept { return id_;               }
    [[nodiscard]] const std::string& getTitolo()           const noexcept { return titolo_;           }
    [[nodiscard]] const std::string& getDescrizione()      const noexcept { return descrizione_;      }
    [[nodiscard]] int                getIdObiettivo()      const noexcept { return idObiettivo_;      }
    [[nodiscard]] LivelloDifficolta  getLivello()          const noexcept { return livello_;          }
    [[nodiscard]] int                getDurataSettimane()  const noexcept { return durataSettimane_;  }
    [[nodiscard]] int                getSessioniSettimana()const noexcept { return sessioniSettimana_;}
    [[nodiscard]] int                getIdTrainer()        const noexcept { return idTrainer_;        }
    [[nodiscard]] bool               isPubblico()          const noexcept { return pubblico_;         }

    /**
     * @brief Tutti gli slot esercizio del programma (tutte le settimane/giorni).
     */
    [[nodiscard]] const std::vector<WorkoutExerciseSlot>& getSlots() const noexcept { return slots_; }

    // ── Setter ────────────────────────────────────────────────────────────

    void setId(int id)                                 noexcept { id_       = id;       }
    void setPubblico(bool pubblico)                    noexcept { pubblico_ = pubblico; }
    void setLivello(LivelloDifficolta livello)         noexcept { livello_  = livello;  }

    void setTitolo(std::string_view titolo);
    void setDescrizione(std::string_view descrizione);

    // ── Gestione slot (tabella ponte programma_esercizi) ──────────────────

    /**
     * @brief Aggiunge uno slot di prescrizione al programma.
     *        Lancia std::invalid_argument se i parametri non sono validi
     *        (serie ≤ 0, giorno fuori range 1-7, settimana ≤ 0).
     */
    void aggiungiSlot(const WorkoutExerciseSlot& slot);

    /**
     * @brief Rimuove uno slot per id riga (PK di programma_esercizi).
     * @return true se lo slot era presente ed è stato rimosso
     */
    bool rimuoviSlot(int idSlot) noexcept;

    /** @brief Svuota tutti gli slot (utile per ricostruzione completa da DAO). */
    void svuotaSlots() noexcept { slots_.clear(); }

    // ── Query di convenienza ──────────────────────────────────────────────

    /**
     * @brief Restituisce gli slot di un giorno specifico per una data settimana.
     *
     * @param settimana  Numero settimana (1-based)
     * @param giorno     Giorno settimana (1=Lunedì … 7=Domenica)
     * @return Vettore ordinato per campo `ordine`
     */
    [[nodiscard]] std::vector<WorkoutExerciseSlot>
    getSlotsByGiorno(int settimana, int giorno) const;

    /**
     * @brief Restituisce tutti gli slot della settimana specificata.
     */
    [[nodiscard]] std::vector<WorkoutExerciseSlot>
    getSlotsBySettimana(int settimana) const;

    /**
     * @brief Calcola il numero totale di serie prescritte nel programma.
     *        Utile per la View nella card riepilogativa del programma.
     */
    [[nodiscard]] int getTotaleSeriePrescritte() const noexcept;

    /**
     * @brief Converte il livello in stringa leggibile per la View.
     */
    [[nodiscard]] std::string livelloToString() const;

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const Workout& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const Workout& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB ───────────────────────────────────────────

    int                             id_;                ///< PK programmi_allenamento
    std::string                     titolo_;            ///< Titolo del programma
    std::string                     descrizione_;       ///< Obiettivi e descrizione
    int                             idObiettivo_;       ///< FK → obiettivi.id
    LivelloDifficolta               livello_;           ///< Difficoltà
    int                             durataSettimane_;   ///< Ciclo in settimane
    int                             sessioniSettimana_; ///< Frequenza settimanale
    int                             idTrainer_;         ///< FK → utenti.id (Trainer)
    bool                            pubblico_;          ///< Visibilità pubblica

    // ── Relazioni caricate dal DAO ────────────────────────────────────────

    std::vector<WorkoutExerciseSlot> slots_;            ///< Tabella ponte programma_esercizi
};

} // namespace pforce
