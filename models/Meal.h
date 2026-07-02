/**
 * @file    Meal.h
 * @brief   Entità che rappresenta un pasto all'interno di un piano nutrizionale.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   Meal modella la tabella `pasti` e la tabella ponte `pasto_alimenti`.
 *   È un componente di NutritionPlan: un piano si articola in 1..N pasti
 *   (Colazione, Pranzo, Cena, Spuntino, ecc.), ciascuno con la propria
 *   composizione di alimenti e grammature.
 *
 *   Il Meal NON contiene oggetti FoodItem completi: contiene MealFoodEntry,
 *   struct che modella la riga di `pasto_alimenti` con i campi (idAlimento,
 *   nomeAlimento, quantitaG, note). I macronutrienti sono calcolati on-the-fly
 *   moltiplicando il profilo nutrizionale del FoodItem per la grammatura.
 *   Questa scelta rispetta SRP: il Meal non è responsabile della libreria
 *   alimenti, solo della composizione del pasto.
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 9) ─────────────
 *   pasti          → id, id_piano, nome, ordine, orario_suggerito
 *   pasto_alimenti → id, id_pasto, id_alimento, quantita_g, note
 *                    UNIQUE(id_pasto, id_alimento)
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • MealFoodEntry contiene `macrosPorzione : Macros` — i macronutrienti
 *     calcolati per la grammatura specifica. Il DAO li popola chiamando
 *     FoodItem::calcolaMacrosPer(quantitaG) durante la costruzione:
 *     evita di dover navigare il grafo FoodItem→Meal ad ogni render della View.
 *   • `getMacrosTotali()` aggrega tutti i MealFoodEntry via std::accumulate.
 *   • UNIQUE(id_pasto, id_alimento) replicato in-memory: aggiungiAlimento()
 *     lancia se lo stesso alimento è inserito due volte nello stesso pasto.
 *   • `orarioSuggerito` è opzionale (nullable nel DB): "HH:MM" o assente.
 *   • Copy DELETED, Move ENABLED.
 *
 * POSIZIONE NEL PROGETTO: models/Meal.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include "FoodItem.h"  // per Macros

#include <string>
#include <vector>
#include <optional>
#include <cstdint>

namespace pforce {

// ─── Struct: riga della tabella ponte pasto_alimenti ─────────────────────────

/**
 * @brief Rappresenta una riga di `pasto_alimenti`: un alimento nel pasto
 *        con la grammatura e i macronutrienti già calcolati per quella porzione.
 *
 * Il DAO popola `macrosPorzione` chiamando FoodItem::calcolaMacrosPer(quantitaG)
 * durante il caricamento, in modo che Meal::getMacrosTotali() sia O(n)
 * senza ulteriori accessi al DB o alla libreria FoodItem.
 */
struct MealFoodEntry {
    int         id;             ///< PK di pasto_alimenti (0 = non ancora persistito)
    int         idAlimento;     ///< FK → alimenti.id
    std::string nomeAlimento;   ///< Denormalizzato dal DAO (JOIN alimenti.nome)
    double      quantitaG;      ///< Grammatura in grammi per questa porzione
    std::string note;           ///< Note del Nutrizionista sull'utilizzo (opzionale)
    Macros      macrosPorzione; ///< Macros calcolati per quantitaG (value object)
};

// ─── Classe Meal ──────────────────────────────────────────────────────────────

/**
 * @brief Rappresenta un singolo pasto all'interno di un piano nutrizionale.
 *
 * Un Meal ha un nome (es. "Colazione"), un ordine all'interno del piano
 * (1 = primo pasto della giornata), un orario suggerito e una lista di
 * alimenti con le rispettive grammature.
 */
class Meal {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO.
     *
     * @param id             PK della tabella pasti (0 = nuovo)
     * @param idPiano        FK → piani_nutrizionali.id
     * @param nome           Nome del pasto (es. "Colazione", "Spuntino mattutino")
     * @param ordine         Posizione nella giornata (1-based, UNIQUE per piano)
     */
    Meal(int         id,
         int         idPiano,
         std::string nome,
         int         ordine);

    /**
     * @brief Costruttore "nuovo pasto" — id = 0, sarà impostato dal DAO dopo INSERT.
     */
    Meal(int         idPiano,
         std::string nome,
         int         ordine);

    ~Meal() = default;

    Meal(const Meal&)            = delete;
    Meal& operator=(const Meal&) = delete;

    Meal(Meal&&) noexcept            = default;
    Meal& operator=(Meal&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int                getId()      const noexcept { return id_;      }
    [[nodiscard]] int                getIdPiano() const noexcept { return idPiano_; }
    [[nodiscard]] const std::string& getNome()    const noexcept { return nome_;    }
    [[nodiscard]] int                getOrdine()  const noexcept { return ordine_;  }

    /** @brief Orario suggerito nel formato "HH:MM" (nullable nel DB). */
    [[nodiscard]] const std::optional<std::string>& getOrarioSuggerito()
        const noexcept { return orarioSuggerito_; }

    /** @brief Tutti gli alimenti di questo pasto con le rispettive grammature. */
    [[nodiscard]] const std::vector<MealFoodEntry>& getEntries() const noexcept { return entries_; }

    // ── Setter ────────────────────────────────────────────────────────────

    void setId(int id)                  noexcept { id_      = id;     }
    void setOrdine(int ordine)          noexcept { ordine_  = ordine; }
    void setNome(std::string_view nome);
    void setOrarioSuggerito(std::string_view orario);
    void rimuoviOrarioSuggerito()       noexcept { orarioSuggerito_ = std::nullopt; }

    // ── Gestione alimenti (tabella ponte pasto_alimenti) ──────────────────

    /**
     * @brief Aggiunge un alimento al pasto.
     *
     * Replica il UNIQUE(id_pasto, id_alimento) del DB: lancia
     * std::invalid_argument se lo stesso idAlimento è già presente.
     * Lancia std::invalid_argument se quantitaG <= 0.
     *
     * @param entry  MealFoodEntry con i dati dell'alimento e i Macros già calcolati
     */
    void aggiungiAlimento(const MealFoodEntry& entry);

    /**
     * @brief Rimuove un alimento dal pasto tramite id della riga (PK pasto_alimenti).
     * @return true se l'entry era presente ed è stata rimossa
     */
    bool rimuoviAlimento(int idEntry) noexcept;

    /**
     * @brief Aggiorna la grammatura di un alimento già presente.
     *        Aggiorna anche `macrosPorzione` fornendo il FoodItem originale
     *        per il ricalcolo (evita di tenere il FoodItem in memoria nel Meal).
     *
     * @param idEntry      PK della riga in pasto_alimenti
     * @param nuovaQuantitaG Nuova grammatura in grammi
     * @param foodItem     FoodItem originale per ricalcolare i Macros
     * @return true se l'entry è stata trovata e aggiornata
     */
    bool aggiornaQuantita(int idEntry, double nuovaQuantitaG, const FoodItem& foodItem);

    /** @brief Svuota tutti gli alimenti (usato dal DAO in ricostruzione). */
    void svuotaEntries() noexcept { entries_.clear(); }

    // ── Calcoli nutrizionali ──────────────────────────────────────────────

    /**
     * @brief Calcola i macronutrienti totali del pasto.
     *
     * Somma i `macrosPorzione` di tutte le MealFoodEntry tramite
     * std::accumulate con Macros::operator+=. Complessità O(n).
     *
     * @return Macros aggregati del pasto
     */
    [[nodiscard]] Macros getMacrosTotali() const noexcept;

    /**
     * @brief Restituisce il totale delle kilocalorie del pasto.
     *        Shortcut di getMacrosTotali().kcal per la View.
     */
    [[nodiscard]] double getKcalTotali() const noexcept;

    /**
     * @brief Numero di alimenti nel pasto.
     */
    [[nodiscard]] int getNumAlimenti() const noexcept {
        return static_cast<int>(entries_.size());
    }

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const Meal& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const Meal& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB (tabella pasti) ───────────────────────────

    int                       id_;               ///< PK tabella pasti
    int                       idPiano_;          ///< FK → piani_nutrizionali.id
    std::string               nome_;             ///< Nome del pasto
    int                       ordine_;           ///< Ordine nella giornata (1-based)
    std::optional<std::string> orarioSuggerito_; ///< "HH:MM" (nullable)

    // ── Relazioni (tabella ponte pasto_alimenti) ──────────────────────────

    std::vector<MealFoodEntry> entries_;          ///< Alimenti del pasto con grammature
};

} // namespace pforce
