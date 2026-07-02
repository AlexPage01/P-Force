/**
 * @file    FoodItem.h
 * @brief   Entità che rappresenta un alimento nella libreria condivisa di P-Force.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   FoodItem è una pure entity class: modella un record della tabella `alimenti`.
 *   È la "libreria" normalizzata degli alimenti: i valori nutrizionali sono
 *   proprietà intrinseche dell'alimento (per 100g), non del piano o del pasto.
 *   Questo rispetta la 3NF ed elimina ridondanza (stessa nota del DB Design doc).
 *
 *   FoodItem è condiviso tra tutti i Nutrizionisti: un alimento inserito una
 *   volta è riusabile in qualsiasi Pasto / Piano. La grammatura specifica di
 *   utilizzo è modellata in MealFoodEntry (tabella ponte pasto_alimenti), non
 *   qui.
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 9) ─────────────
 *   alimenti → id, nome, kcal_per_100g, proteine_g, carboidrati_g, grassi_g,
 *              fibre_g, fonte
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • Tutti i valori nutrizionali sono espressi per 100g (standard USDA/INRAN).
 *     Il calcolo per grammatura specifica è delegato a Macros (struct calcolata)
 *     e al metodo calcolaMacrosPer(quantitaG).
 *   • `Macros` è una struct di valore (value object) immutabile restituita
 *     dai metodi di calcolo: non ha identità propria, non viene persistita.
 *   • `fonte` è opzionale (nullable nel DB): indica l'origine del dato
 *     nutrizionale (USDA, INRAN, inserzione manuale, …).
 *   • Copy DELETED, Move ENABLED — coerente con tutte le altre entity.
 *   • `operator==` su id (entity equality).
 *
 * POSIZIONE NEL PROGETTO: models/FoodItem.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include <string>
#include <optional>
#include <cstdint>

namespace pforce {

// ─── Value Object: macronutrienti calcolati ───────────────────────────────────

/**
 * @brief Aggregato immutabile dei macronutrienti calcolati per una grammatura.
 *
 * Non viene persistito nel DB: è un value object calcolato on-the-fly
 * da FoodItem::calcolaMacrosPer(quantitaG) o da Meal::getMacrosTotali().
 * La View lo usa per mostrare i totali nutrizionali di un pasto o del piano.
 */
struct Macros {
    double kcal        = 0.0;  ///< Kilocalorie
    double proteineG   = 0.0;  ///< Proteine in grammi
    double carboidratiG= 0.0;  ///< Carboidrati in grammi
    double grassiG     = 0.0;  ///< Grassi in grammi
    double fibreG      = 0.0;  ///< Fibre in grammi

    /** @brief Somma due Macros (utile per aggregare i totali del pasto/piano). */
    Macros operator+(const Macros& other) const noexcept;
    Macros& operator+=(const Macros& other) noexcept;
};

// ─── Classe FoodItem ─────────────────────────────────────────────────────────

/**
 * @brief Rappresenta un alimento nella libreria nutrizionale condivisa.
 *
 * Tutti i valori nutrizionali sono riferiti a 100g di prodotto (standard
 * internazionale USDA/INRAN). Per calcolare i macro di una porzione specifica
 * utilizzare calcolaMacrosPer(quantitaG).
 */
class FoodItem {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO per ricostruire dal DB.
     *
     * @param id            PK della tabella alimenti (0 = nuovo, non persistito)
     * @param nome          Nome dell'alimento (es. "Petto di pollo, crudo")
     * @param kcalPer100g   Kilocalorie per 100g
     * @param proteineG     Proteine in grammi per 100g
     * @param carboidratiG  Carboidrati in grammi per 100g
     * @param grassiG       Grassi in grammi per 100g
     * @param fibreG        Fibre in grammi per 100g (default 0)
     */
    FoodItem(int         id,
             std::string nome,
             double      kcalPer100g,
             double      proteineG,
             double      carboidratiG,
             double      grassiG,
             double      fibreG = 0.0);

    /**
     * @brief Costruttore "nuovo alimento" — id = 0, sarà impostato dal DAO.
     */
    FoodItem(std::string nome,
             double      kcalPer100g,
             double      proteineG,
             double      carboidratiG,
             double      grassiG,
             double      fibreG = 0.0);

    ~FoodItem() = default;

    FoodItem(const FoodItem&)            = delete;
    FoodItem& operator=(const FoodItem&) = delete;

    FoodItem(FoodItem&&) noexcept            = default;
    FoodItem& operator=(FoodItem&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int                getId()          const noexcept { return id_;           }
    [[nodiscard]] const std::string& getNome()        const noexcept { return nome_;         }
    [[nodiscard]] double             getKcalPer100g() const noexcept { return kcalPer100g_;  }
    [[nodiscard]] double             getProteineG()   const noexcept { return proteineG_;    }
    [[nodiscard]] double             getCarboidratiG()const noexcept { return carboidratiG_; }
    [[nodiscard]] double             getGrassiG()     const noexcept { return grassiG_;      }
    [[nodiscard]] double             getFibreG()      const noexcept { return fibreG_;       }

    /** @brief Fonte del dato nutrizionale (nullable nel DB). */
    [[nodiscard]] const std::optional<std::string>& getFonte() const noexcept { return fonte_; }

    // ── Setter ────────────────────────────────────────────────────────────

    void setId(int id)                          noexcept { id_   = id;   }
    void setFonte(std::string_view fonte);
    void setNome(std::string_view nome);

    /** @brief Aggiorna l'intero profilo nutrizionale (es. revisione USDA). */
    void aggiornaProfilo(double kcalPer100g,
                         double proteineG,
                         double carboidratiG,
                         double grassiG,
                         double fibreG = 0.0);

    // ── Calcolo nutrizionale ──────────────────────────────────────────────

    /**
     * @brief Calcola i macronutrienti per una grammatura specifica.
     *
     * Questo è il metodo principale usato da Meal per costruire il riepilogo
     * nutrizionale di un pasto. Non modifica lo stato dell'oggetto.
     *
     * @param quantitaG  Grammatura della porzione in grammi
     * @return Macros    Value object con i valori calcolati
     * @throws std::invalid_argument se quantitaG <= 0
     */
    [[nodiscard]] Macros calcolaMacrosPer(double quantitaG) const;

    /**
     * @brief Restituisce i Macros di riferimento per 100g (shortcut).
     */
    [[nodiscard]] Macros getMacrosPer100g() const noexcept;

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const FoodItem& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const FoodItem& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB (tabella alimenti) ────────────────────────

    int                       id_;           ///< PK tabella alimenti
    std::string               nome_;         ///< Nome alimento (UNIQUE nel DB)
    double                    kcalPer100g_;  ///< kcal per 100g
    double                    proteineG_;    ///< Proteine g/100g
    double                    carboidratiG_; ///< Carboidrati g/100g
    double                    grassiG_;      ///< Grassi g/100g
    double                    fibreG_;       ///< Fibre g/100g
    std::optional<std::string> fonte_;       ///< Sorgente del dato (nullable)

    // ── Helper privato ────────────────────────────────────────────────────

    /** @brief Valida che tutti i valori nutrizionali siano non-negativi. */
    void validaProfilo(double kcal, double prot, double carb,
                       double grassi, double fibre) const;
};

} // namespace pforce
