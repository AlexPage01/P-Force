/**
 * @file    Exercise.h
 * @brief   Entità che rappresenta un esercizio nella libreria di P-Force.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   Exercise è una pure entity class: incapsula lo stato di un record della
 *   tabella `esercizi` e della tabella ponte `esercizio_muscoli`.
 *   Non conosce il database, la View né i Controller (SRP rigoroso).
 *   Il DAO (ExerciseDAO, futuro layer) è il solo responsabile della
 *   persistenza: costruisce oggetti Exercise dai ResultSet SQLite e li
 *   restituisce al Service layer.
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 5) ─────────────
 *   esercizi       → id, nome, descrizione, istruzioni, video_url,
 *                    livello_difficolta, id_categoria, durata_stimata_sec,
 *                    calorie_stimate, pubblico, creato_da, data_creazione
 *   esercizio_muscoli → id_esercizio, id_muscolo, tipo  (PRIMARIO / SECONDARIO)
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • Copy constructor DELETED — come da convenzione progetto (evita slicing).
 *   • Move semantics ENABLED — trasferimento efficiente in container STL.
 *   • I muscoli coinvolti sono modellati come vettore di MuscleEntry (struct
 *     interna) anziché come due vettori separati, mantenendo la coerenza
 *     (id_muscolo + tipo) come unità atomica.
 *   • `livelloDifficolta` usa un enum class per type-safety; i valori
 *     corrispondono ai CHECK constraint del DB.
 *   • `operator==` basato solo su id (entity equality, non value equality).
 *   • `[[nodiscard]]` su tutti i getter: il compilatore avverte se il valore
 *     di ritorno viene ignorato accidentalmente.
 *
 * POSIZIONE NEL PROGETTO: models/Exercise.h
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
 * @brief Livello di difficoltà dell'esercizio.
 *
 * Corrisponde al CHECK constraint nel DB:
 *   CHECK(livello_difficolta IN ('PRINCIPIANTE','INTERMEDIO','AVANZATO'))
 */
enum class LivelloDifficolta : uint8_t {
    PRINCIPIANTE = 0,
    INTERMEDIO   = 1,
    AVANZATO     = 2
};

/**
 * @brief Tipo di coinvolgimento muscolare nell'esercizio.
 *
 * Corrisponde al CHECK constraint in esercizio_muscoli:
 *   CHECK(tipo IN ('PRIMARIO','SECONDARIO'))
 */
enum class TipoMuscolo : uint8_t {
    PRIMARIO    = 0,
    SECONDARIO  = 1
};

// ─── Struct ausiliarie ────────────────────────────────────────────────────────

/**
 * @brief Coppia (muscolo, ruolo) per la tabella ponte esercizio_muscoli.
 *
 * Mantiene insieme l'id del muscolo e il suo tipo di coinvolgimento,
 * rispecchiando fedelmente la struttura della tabella ponte nel DB.
 */
struct MuscleEntry {
    int          idMuscolo;   ///< FK → muscoli.id
    std::string  nomeMuscolo; ///< Denormalizzato per comodità della View (JOIN già eseguita dal DAO)
    TipoMuscolo  tipo;        ///< PRIMARIO o SECONDARIO
};

// ─── Classe Exercise ──────────────────────────────────────────────────────────

/**
 * @brief Rappresenta un esercizio nella libreria condivisa di P-Force.
 *
 * Un esercizio è creato da un Trainer (o dall'Admin) e può essere pubblico
 * (visibile a tutti i Trainer) o privato (visibile solo al creatore).
 * Viene inserito nei programmi tramite la tabella ponte programma_esercizi
 * (modellata in Workout come struct WorkoutExerciseSlot).
 */
class Exercise {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO per ricostruire l'entità
     *        a partire dai dati letti dal database.
     *
     * @param id                  PK della tabella esercizi (0 = oggetto nuovo,
     *                            non ancora persistito)
     * @param nome                Nome dell'esercizio (es. "Squat con bilanciere")
     * @param descrizione         Testo descrittivo breve
     * @param livello             Livello di difficoltà (enum LivelloDifficolta)
     * @param idCategoria         FK → categorie_esercizi.id
     * @param durataStimataSec    Durata media di esecuzione in secondi
     * @param calorieStimatePer   Stima calorie bruciate per ripetizione
     * @param pubblico            true = visibile a tutti i Trainer
     * @param creatoDa            FK → utenti.id del Trainer che ha creato l'esercizio
     */
    Exercise(int                 id,
             std::string         nome,
             std::string         descrizione,
             LivelloDifficolta   livello,
             int                 idCategoria,
             int                 durataStimataSec,
             double              calorieStimatePer,
             bool                pubblico,
             int                 creatoDa);

    /**
     * @brief Costruttore "nuovo esercizio" — da usare prima della persistenza.
     *
     * L'id viene impostato a 0 (sentinel); sarà aggiornato dal DAO dopo
     * l'INSERT tramite setId().
     */
    Exercise(std::string         nome,
             std::string         descrizione,
             LivelloDifficolta   livello,
             int                 idCategoria,
             int                 durataStimataSec,
             double              calorieStimatePer,
             bool                pubblico,
             int                 creatoDa);

    // Destructor di default: nessun puntatore grezzo da gestire
    ~Exercise() = default;

    // Copy DISABILITATO (convenzione progetto — evita clonazione accidentale)
    Exercise(const Exercise&)            = delete;
    Exercise& operator=(const Exercise&) = delete;

    // Move ABILITATO — efficiente per std::vector<Exercise> e std::move nel DAO
    Exercise(Exercise&&) noexcept            = default;
    Exercise& operator=(Exercise&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int                getId()               const noexcept { return id_;               }
    [[nodiscard]] const std::string& getNome()             const noexcept { return nome_;             }
    [[nodiscard]] const std::string& getDescrizione()      const noexcept { return descrizione_;      }
    [[nodiscard]] const std::string& getIstruzioni()       const noexcept { return istruzioni_;       }
    [[nodiscard]] LivelloDifficolta  getLivello()          const noexcept { return livello_;          }
    [[nodiscard]] int                getIdCategoria()      const noexcept { return idCategoria_;      }
    [[nodiscard]] int                getDurataStimataSec() const noexcept { return durataStimataSec_; }
    [[nodiscard]] double             getCalorieStimate()   const noexcept { return calorieStimatePer_;}
    [[nodiscard]] bool               isPubblico()          const noexcept { return pubblico_;         }
    [[nodiscard]] int                getCreatoDa()         const noexcept { return creatoDa_;         }

    /**
     * @brief Restituisce il video URL opzionale (può essere assente nel DB).
     * @return std::optional<std::string> vuoto se non impostato
     */
    [[nodiscard]] const std::optional<std::string>& getVideoUrl() const noexcept { return videoUrl_; }

    /**
     * @brief Restituisce i muscoli coinvolti (list join DAO già eseguita).
     */
    [[nodiscard]] const std::vector<MuscleEntry>& getMuscoli() const noexcept { return muscoli_; }

    // ── Setter (solo campi modificabili post-creazione) ───────────────────

    /** @brief Aggiorna l'id dopo INSERT nel DB (usato esclusivamente dal DAO). */
    void setId(int id) noexcept { id_ = id; }

    void setNome(std::string_view nome);
    void setDescrizione(std::string_view descrizione);
    void setIstruzioni(std::string_view istruzioni);
    void setVideoUrl(std::string_view url);
    void setLivello(LivelloDifficolta livello) noexcept { livello_ = livello; }
    void setPubblico(bool pubblico)            noexcept { pubblico_ = pubblico; }

    // ── Gestione muscoli (rispecchia tabella ponte esercizio_muscoli) ──────

    /**
     * @brief Aggiunge un muscolo coinvolto all'esercizio.
     *        Lancia std::invalid_argument se idMuscolo ≤ 0.
     */
    void aggiungiMuscolo(int idMuscolo, std::string_view nomeMuscolo, TipoMuscolo tipo);

    /** @brief Rimuove tutti i muscoli (utile prima di un aggiornamento completo). */
    void svuotaMuscoli() noexcept { muscoli_.clear(); }

    // ── Query di convenienza ──────────────────────────────────────────────

    /**
     * @brief Restituisce solo i muscoli primari (tipo == PRIMARIO).
     * @return Vettore di MuscleEntry filtrato per tipo primario
     */
    [[nodiscard]] std::vector<MuscleEntry> getMuscoliPrimari()    const;

    /**
     * @brief Restituisce solo i muscoli secondari (tipo == SECONDARIO).
     */
    [[nodiscard]] std::vector<MuscleEntry> getMuscoliSecondari()  const;

    /**
     * @brief Converte il livello enum in stringa leggibile per la View.
     * @return "Principiante" | "Intermedio" | "Avanzato"
     */
    [[nodiscard]] std::string livelloToString() const;

    // ── Entity equality ───────────────────────────────────────────────────

    /**
     * @brief Uguaglianza basata esclusivamente sull'id (entity equality).
     *        Due oggetti con lo stesso id rappresentano lo stesso record DB.
     */
    bool operator==(const Exercise& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const Exercise& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB ───────────────────────────────────────────

    int                       id_;                ///< PK tabella esercizi (0 = non ancora persistito)
    std::string               nome_;              ///< Nome dell'esercizio
    std::string               descrizione_;       ///< Descrizione breve
    std::string               istruzioni_;        ///< Istruzioni di esecuzione (testo lungo)
    std::optional<std::string> videoUrl_;         ///< URL video dimostrativo (nullable nel DB)
    LivelloDifficolta         livello_;           ///< Difficoltà: PRINCIPIANTE / INTERMEDIO / AVANZATO
    int                       idCategoria_;       ///< FK → categorie_esercizi.id
    int                       durataStimataSec_;  ///< Durata stimata in secondi per set medio
    double                    calorieStimatePer_; ///< Calorie stimate per ripetizione
    bool                      pubblico_;          ///< Visibile a tutti i Trainer se true
    int                       creatoDa_;          ///< FK → utenti.id (Trainer/Admin creatore)

    // ── Relazioni caricate dal DAO (tabella ponte) ────────────────────────

    std::vector<MuscleEntry>  muscoli_;           ///< Muscoli coinvolti (join esercizio_muscoli + muscoli)
};

} // namespace pforce
