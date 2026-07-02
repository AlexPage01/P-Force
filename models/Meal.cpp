/**
 * @file    Meal.cpp
 * @brief   Implementazione di Meal — pasto di un piano nutrizionale.
 *
 * POSIZIONE NEL PROGETTO: models/Meal.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Meal.h"
#include <stdexcept>
#include <algorithm>
#include <numeric>
#include <regex>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

Meal::Meal(int         id,
           int         idPiano,
           std::string nome,
           int         ordine)
    : id_              (id)
    , idPiano_         (idPiano)
    , nome_            (std::move(nome))
    , ordine_          (ordine)
    , orarioSuggerito_ (std::nullopt)
    , entries_         ()
{
    if (nome_.empty()) {
        throw std::invalid_argument("[Meal] Il nome del pasto non può essere vuoto.");
    }
    if (idPiano_ <= 0) {
        throw std::invalid_argument("[Meal] idPiano deve essere un ID valido (> 0).");
    }
    if (ordine_ <= 0) {
        throw std::invalid_argument("[Meal] ordine deve essere > 0 (1-based).");
    }
}

Meal::Meal(int         idPiano,
           std::string nome,
           int         ordine)
    : Meal(0, idPiano, std::move(nome), ordine)
{}

// ─── Setter con validazione ───────────────────────────────────────────────────

void Meal::setNome(std::string_view nome) {
    if (nome.empty()) {
        throw std::invalid_argument("[Meal::setNome] Il nome non può essere vuoto.");
    }
    nome_ = std::string(nome);
}

void Meal::setOrarioSuggerito(std::string_view orario) {
    if (orario.empty()) {
        orarioSuggerito_ = std::nullopt;
        return;
    }

    // Valida formato HH:MM (come atteso dal DB e dalla View)
    static const std::regex formatoOrario(R"(^([01]\d|2[0-3]):[0-5]\d$)");
    if (!std::regex_match(std::string(orario), formatoOrario)) {
        throw std::invalid_argument(
            "[Meal::setOrarioSuggerito] Formato orario non valido: '" +
            std::string(orario) + "'. Atteso HH:MM (es. '07:30').");
    }

    orarioSuggerito_ = std::string(orario);
}

// ─── Gestione alimenti ────────────────────────────────────────────────────────

void Meal::aggiungiAlimento(const MealFoodEntry& entry) {
    if (entry.idAlimento <= 0) {
        throw std::invalid_argument(
            "[Meal::aggiungiAlimento] idAlimento deve essere > 0.");
    }
    if (entry.quantitaG <= 0.0) {
        throw std::invalid_argument(
            "[Meal::aggiungiAlimento] quantitaG deve essere > 0. "
            "Alimento id=" + std::to_string(entry.idAlimento));
    }

    // Replica UNIQUE(id_pasto, id_alimento): stessa FK → errore
    auto it = std::find_if(entries_.begin(), entries_.end(),
        [&entry](const MealFoodEntry& e) {
            return e.idAlimento == entry.idAlimento;
        });

    if (it != entries_.end()) {
        throw std::invalid_argument(
            "[Meal::aggiungiAlimento] L'alimento '" + entry.nomeAlimento +
            "' (id=" + std::to_string(entry.idAlimento) +
            ") è già presente nel pasto '" + nome_ +
            "'. Usare aggiornaQuantita() per modificare la grammatura.");
    }

    entries_.push_back(entry);
}

bool Meal::rimuoviAlimento(int idEntry) noexcept {
    // Erase-Remove idiom: rimuove per PK di pasto_alimenti
    auto it = std::find_if(entries_.begin(), entries_.end(),
        [idEntry](const MealFoodEntry& e) { return e.id == idEntry; });

    if (it == entries_.end()) return false;

    entries_.erase(it);
    return true;
}

bool Meal::aggiornaQuantita(int idEntry, double nuovaQuantitaG,
                             const FoodItem& foodItem) {
    if (nuovaQuantitaG <= 0.0) {
        throw std::invalid_argument(
            "[Meal::aggiornaQuantita] nuovaQuantitaG deve essere > 0.");
    }

    auto it = std::find_if(entries_.begin(), entries_.end(),
        [idEntry](const MealFoodEntry& e) { return e.id == idEntry; });

    if (it == entries_.end()) return false;

    it->quantitaG      = nuovaQuantitaG;
    it->macrosPorzione = foodItem.calcolaMacrosPer(nuovaQuantitaG);

    return true;
}

// ─── Calcoli nutrizionali ─────────────────────────────────────────────────────

Macros Meal::getMacrosTotali() const noexcept {
    // std::accumulate su tutti i MealFoodEntry: somma i Macros precalcolati
    return std::accumulate(entries_.begin(), entries_.end(), Macros{},
        [](Macros acc, const MealFoodEntry& entry) {
            return acc + entry.macrosPorzione;
        });
}

double Meal::getKcalTotali() const noexcept {
    return getMacrosTotali().kcal;
}

} // namespace pforce
