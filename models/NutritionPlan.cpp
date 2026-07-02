/**
 * @file    NutritionPlan.cpp
 * @brief   Implementazione di NutritionPlan — aggregate root del dominio nutrizionale.
 *
 * NutritionPlan è l'unico punto di ingresso per modificare i pasti:
 * garantisce invarianti come l'unicità degli ordini e la coerenza
 * dell'idPiano nei Meal figli.
 *
 * POSIZIONE NEL PROGETTO: models/NutritionPlan.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "NutritionPlan.h"
#include <stdexcept>
#include <algorithm>
#include <numeric>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

NutritionPlan::NutritionPlan(int         id,
                              std::string titolo,
                              std::string descrizione,
                              double      kcalGiornaliereTarget,
                              int         idNutrizionista,
                              bool        pubblico)
    : id_                   (id)
    , titolo_               (std::move(titolo))
    , descrizione_          (std::move(descrizione))
    , kcalGiornaliereTarget_(kcalGiornaliereTarget)
    , idNutrizionista_      (idNutrizionista)
    , pubblico_             (pubblico)
    , dataCreazione_        (std::chrono::system_clock::now())
    , dataModifica_         (std::nullopt)
    , pasti_                ()
{
    if (titolo_.empty()) {
        throw std::invalid_argument(
            "[NutritionPlan] Il titolo del piano non può essere vuoto.");
    }
    if (idNutrizionista_ <= 0) {
        throw std::invalid_argument(
            "[NutritionPlan] idNutrizionista deve essere un ID valido (> 0).");
    }
    if (kcalGiornaliereTarget_ <= 0.0) {
        throw std::invalid_argument(
            "[NutritionPlan] kcalGiornaliereTarget deve essere > 0.");
    }
}

NutritionPlan::NutritionPlan(std::string titolo,
                              std::string descrizione,
                              double      kcalGiornaliereTarget,
                              int         idNutrizionista,
                              bool        pubblico)
    : NutritionPlan(0,
                    std::move(titolo),
                    std::move(descrizione),
                    kcalGiornaliereTarget,
                    idNutrizionista,
                    pubblico)
{}

// ─── Setter con validazione ───────────────────────────────────────────────────

void NutritionPlan::setTitolo(std::string_view titolo) {
    if (titolo.empty()) {
        throw std::invalid_argument("[NutritionPlan::setTitolo] Il titolo non può essere vuoto.");
    }
    titolo_ = std::string(titolo);
    aggiornaDataModifica();
}

void NutritionPlan::setDescrizione(std::string_view descrizione) {
    descrizione_ = std::string(descrizione);
    aggiornaDataModifica();
}

void NutritionPlan::setKcalGiornaliereTarget(double kcal) {
    if (kcal <= 0.0) {
        throw std::invalid_argument(
            "[NutritionPlan::setKcalGiornaliereTarget] kcal deve essere > 0.");
    }
    kcalGiornaliereTarget_ = kcal;
    aggiornaDataModifica();
}

void NutritionPlan::aggiornaDataModifica() noexcept {
    dataModifica_ = std::chrono::system_clock::now();
}

// ─── Gestione pasti ───────────────────────────────────────────────────────────

void NutritionPlan::aggiungiPasto(Meal pasto) {
    // Verifica coerenza FK (solo quando il piano è già persistito)
    if (id_ > 0 && pasto.getIdPiano() != id_) {
        throw std::invalid_argument(
            "[NutritionPlan::aggiungiPasto] Il Meal appartiene al piano id=" +
            std::to_string(pasto.getIdPiano()) +
            " ma questo NutritionPlan ha id=" + std::to_string(id_) + ".");
    }

    // Replica UNIQUE(id_piano, ordine): stesso ordine → errore
    const int ordine = pasto.getOrdine();
    auto it = std::find_if(pasti_.begin(), pasti_.end(),
        [ordine](const Meal& m) { return m.getOrdine() == ordine; });

    if (it != pasti_.end()) {
        throw std::invalid_argument(
            "[NutritionPlan::aggiungiPasto] Esiste già un pasto con ordine=" +
            std::to_string(ordine) + " nel piano '" + titolo_ + "'. "
            "Ogni pasto deve avere un ordine unico all'interno del piano.");
    }

    // Move: Meal non è copiabile, il caller trasferisce la ownership
    pasti_.push_back(std::move(pasto));
    aggiornaDataModifica();
}

bool NutritionPlan::rimuoviPasto(int idPasto) noexcept {
    auto it = std::find_if(pasti_.begin(), pasti_.end(),
        [idPasto](const Meal& m) { return m.getId() == idPasto; });

    if (it == pasti_.end()) return false;

    pasti_.erase(it);
    aggiornaDataModifica();
    return true;
}

Meal* NutritionPlan::trovaPasto(int idPasto) noexcept {
    auto it = std::find_if(pasti_.begin(), pasti_.end(),
        [idPasto](const Meal& m) { return m.getId() == idPasto; });

    return (it != pasti_.end()) ? &(*it) : nullptr;
}

const Meal* NutritionPlan::trovaPasto(int idPasto) const noexcept {
    auto it = std::find_if(pasti_.begin(), pasti_.end(),
        [idPasto](const Meal& m) { return m.getId() == idPasto; });

    return (it != pasti_.end()) ? &(*it) : nullptr;
}

// ─── Calcoli nutrizionali ─────────────────────────────────────────────────────

double NutritionPlan::getKcalGiornaliereEffettive() const noexcept {
    return std::accumulate(pasti_.begin(), pasti_.end(), 0.0,
        [](double acc, const Meal& m) {
            return acc + m.getKcalTotali();
        });
}

Macros NutritionPlan::getMacrosGiornalieriTotali() const noexcept {
    return std::accumulate(pasti_.begin(), pasti_.end(), Macros{},
        [](Macros acc, const Meal& m) {
            return acc + m.getMacrosTotali();
        });
}

std::vector<const Meal*> NutritionPlan::getPastiOrdinati() const {
    // Costruisce un vettore di puntatori const (nessuna copia dei Meal)
    std::vector<const Meal*> ordinati;
    ordinati.reserve(pasti_.size());

    for (const Meal& m : pasti_) {
        ordinati.push_back(&m);
    }

    // Ordina per il campo `ordine` (1 = primo pasto della giornata)
    std::sort(ordinati.begin(), ordinati.end(),
        [](const Meal* a, const Meal* b) {
            return a->getOrdine() < b->getOrdine();
        });

    return ordinati;
}

double NutritionPlan::getDeltaKcal() const noexcept {
    // Valore positivo: piano sotto-calorico rispetto al target
    // Valore negativo: piano iper-calorico rispetto al target
    return kcalGiornaliereTarget_ - getKcalGiornaliereEffettive();
}

} // namespace pforce
