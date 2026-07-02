/**
 * @file    NutritionPlan.h
 * @brief   Entità radice del layer nutrizionale: piano alimentare completo.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   NutritionPlan modella la tabella `piani_nutrizionali`.
 *   È l'aggregate root del sottodominio nutrizionale: contiene e gestisce
 *   la collezione di Meal (pasti), garantendo la coerenza della struttura
 *   (ordini unici, kcal calcolate, invarianti di business).
 *
 *   La gerarchia in memoria è:
 *     NutritionPlan
 *       └── vector<Meal>
 *             └── vector<MealFoodEntry>
 *                   └── Macros (value object calcolato)
 *
 *   Il DAO carica l'intero albero con tre query (una per livello) e lo
 *   assembla bottom-up: prima i FoodItem → poi i Meal con le entry →
 *   infine il NutritionPlan con i Meal già costruiti.
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 9) ─────────────
 *   piani_nutrizionali → id, titolo, descrizione, kcal_giornaliere,
 *                        id_nutrizionista, pubblico, data_creazione,
 *                        data_modifica
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • NutritionPlan possiede i Meal per valore (vector<Meal>): il Meal non
 *     ha senso al di fuori di un piano, quindi non viene condiviso tramite
 *     puntatori. Move semantics rendono il trasferimento nel DAO efficiente.
 *   • `kcalGiornaliereTarget` è il valore prescritto dal Nutrizionista.
 *     `getKcalGiornaliereEffettive()` ricalcola la somma reale dei Meal:
 *     la View può confrontare i due valori e mostrare un warning se divergono.
 *   • `getPastiOrdinati()` restituisce una copia ordinata per `ordine`:
 *     la View riceve sempre la lista nel giusto ordine di consumo.
 *   • UNIQUE(id_piano, ordine) sui Meal: aggiungiPasto() lancia se l'ordine
 *     è già occupato, replicando il constraint del DB in-memory.
 *
 * POSIZIONE NEL PROGETTO: models/NutritionPlan.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include "Meal.h"   // include transitivamente FoodItem.h e Macros

#include <string>
#include <vector>
#include <optional>
#include <chrono>

namespace pforce {

/**
 * @brief Rappresenta un piano nutrizionale completo creato da un Nutrizionista.
 *
 * Un NutritionPlan è composto da una sequenza ordinata di Meal (pasti).
 * Il Nutrizionista definisce un target calorico giornaliero (kcalGiornaliereTarget)
 * che la somma dei pasti dovrebbe rispettare. La View mostra lo scostamento
 * tramite getKcalGiornaliereEffettive() vs getKcalGiornaliereTarget().
 *
 * Il piano può essere reso pubblico (isPubblico() == true) per condividerlo
 * con altri Nutrizionisti della piattaforma.
 */
class NutritionPlan {
public:
    // ── Tipo alias chrono ──────────────────────────────────────────────────
    using TimePoint = std::chrono::system_clock::time_point;

    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO.
     *
     * @param id                   PK della tabella piani_nutrizionali (0 = nuovo)
     * @param titolo               Titolo del piano (es. "Ipertrofia 2800 kcal")
     * @param descrizione          Descrizione degli obiettivi del piano
     * @param kcalGiornaliereTarget Target calorico giornaliero prescritto
     * @param idNutrizionista      FK → utenti.id (Nutrizionista proprietario)
     * @param pubblico             true = visibile ad altri Nutrizionisti
     */
    NutritionPlan(int         id,
                  std::string titolo,
                  std::string descrizione,
                  double      kcalGiornaliereTarget,
                  int         idNutrizionista,
                  bool        pubblico);

    /**
     * @brief Costruttore "nuovo piano" — id = 0, dataCreazione = now().
     */
    NutritionPlan(std::string titolo,
                  std::string descrizione,
                  double      kcalGiornaliereTarget,
                  int         idNutrizionista,
                  bool        pubblico);

    ~NutritionPlan() = default;

    NutritionPlan(const NutritionPlan&)            = delete;
    NutritionPlan& operator=(const NutritionPlan&) = delete;

    NutritionPlan(NutritionPlan&&) noexcept            = default;
    NutritionPlan& operator=(NutritionPlan&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int                getId()                    const noexcept { return id_;                    }
    [[nodiscard]] const std::string& getTitolo()               const noexcept { return titolo_;               }
    [[nodiscard]] const std::string& getDescrizione()          const noexcept { return descrizione_;          }
    [[nodiscard]] double             getKcalGiornaliereTarget()const noexcept { return kcalGiornaliereTarget_; }
    [[nodiscard]] int                getIdNutrizionista()      const noexcept { return idNutrizionista_;      }
    [[nodiscard]] bool               isPubblico()              const noexcept { return pubblico_;             }
    [[nodiscard]] TimePoint          getDataCreazione()        const noexcept { return dataCreazione_;        }

    /** @brief Data/ora ultima modifica (nullable: assente se mai modificato). */
    [[nodiscard]] const std::optional<TimePoint>& getDataModifica()
        const noexcept { return dataModifica_; }

    /**
     * @brief Collezione completa dei pasti (non ordinata per performance).
     *        Usare getPastiOrdinati() per la View.
     */
    [[nodiscard]] const std::vector<Meal>& getPasti() const noexcept { return pasti_; }

    // ── Setter ────────────────────────────────────────────────────────────

    void setId(int id)                       noexcept { id_       = id;       }
    void setPubblico(bool pubblico)           noexcept { pubblico_ = pubblico; }
    void aggiornaDataModifica()               noexcept;

    void setTitolo(std::string_view titolo);
    void setDescrizione(std::string_view descrizione);
    void setKcalGiornaliereTarget(double kcal);

    // ── Gestione pasti ────────────────────────────────────────────────────

    /**
     * @brief Aggiunge un pasto al piano.
     *
     * Valida che l'ordine del pasto non sia già occupato da un altro Meal
     * (replica UNIQUE(id_piano, ordine) del DB).
     * Il Meal viene spostato nel vettore interno (move semantics).
     *
     * @param pasto  Meal da aggiungere (passato per move)
     * @throws std::invalid_argument se l'ordine è già occupato
     * @throws std::invalid_argument se idPiano del Meal != this->id_
     *         (quando id_ > 0, cioè piano già persistito)
     */
    void aggiungiPasto(Meal pasto);

    /**
     * @brief Rimuove un pasto tramite il suo id (PK della tabella pasti).
     * @return true se il pasto è stato trovato e rimosso
     */
    bool rimuoviPasto(int idPasto) noexcept;

    /**
     * @brief Accede a un pasto per modifica tramite il suo id.
     *        Utile al DAO per aggiungere MealFoodEntry durante la costruzione.
     *
     * @return Puntatore al Meal, nullptr se non trovato
     */
    [[nodiscard]] Meal* trovaPasto(int idPasto) noexcept;

    /** @brief Versione const di trovaPasto(). */
    [[nodiscard]] const Meal* trovaPasto(int idPasto) const noexcept;

    /** @brief Svuota tutti i pasti (usato dal DAO in ricostruzione). */
    void svuotaPasti() noexcept { pasti_.clear(); }

    // ── Calcoli nutrizionali ──────────────────────────────────────────────

    /**
     * @brief Calcola le kcal giornaliere effettive sommando tutti i pasti.
     *
     * Confronta con getKcalGiornaliereTarget() per verificare l'aderenza
     * al target prescritto. La View mostra un warning se lo scostamento
     * supera una soglia (logica nel Controller, non qui).
     */
    [[nodiscard]] double getKcalGiornaliereEffettive() const noexcept;

    /**
     * @brief Calcola i Macros totali giornalieri aggregando tutti i pasti.
     *
     * Utile per la card "riepilogo macros" nella dashboard del Cliente
     * e nella schermata di dettaglio piano del Nutrizionista.
     */
    [[nodiscard]] Macros getMacrosGiornalieriTotali() const noexcept;

    /**
     * @brief Restituisce i pasti ordinati per `ordine` (1 = primo della giornata).
     *        La View usa questo metodo: riceve sempre la lista ordinata
     *        senza dover gestire il sorting internamente.
     */
    [[nodiscard]] std::vector<const Meal*> getPastiOrdinati() const;

    /**
     * @brief Scostamento tra kcal target e kcal effettive (può essere negativo).
     *        Valore > 0 → piano sotto-calorico; valore < 0 → piano iper-calorico.
     */
    [[nodiscard]] double getDeltaKcal() const noexcept;

    /**
     * @brief Numero di pasti nel piano.
     */
    [[nodiscard]] int getNumPasti() const noexcept {
        return static_cast<int>(pasti_.size());
    }

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const NutritionPlan& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const NutritionPlan& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB (tabella piani_nutrizionali) ─────────────

    int                      id_;                    ///< PK tabella piani_nutrizionali
    std::string              titolo_;               ///< Titolo del piano
    std::string              descrizione_;           ///< Descrizione obiettivi
    double                   kcalGiornaliereTarget_; ///< Target calorico prescritto
    int                      idNutrizionista_;       ///< FK → utenti.id
    bool                     pubblico_;              ///< Visibilità pubblica
    TimePoint                dataCreazione_;         ///< Timestamp creazione
    std::optional<TimePoint> dataModifica_;          ///< Timestamp ultima modifica

    // ── Relazioni (pasti del piano) ───────────────────────────────────────

    std::vector<Meal>        pasti_;                 ///< Pasti (owned by value)
};

} // namespace pforce
