/**
 * @file    FoodItem.cpp
 * @brief   Implementazione di FoodItem — alimento della libreria nutrizionale.
 *
 * POSIZIONE NEL PROGETTO: models/FoodItem.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "FoodItem.h"
#include <stdexcept>

namespace pforce {

// ─── Macros: operatori ────────────────────────────────────────────────────────

Macros Macros::operator+(const Macros& other) const noexcept {
    return Macros{
        kcal         + other.kcal,
        proteineG    + other.proteineG,
        carboidratiG + other.carboidratiG,
        grassiG      + other.grassiG,
        fibreG       + other.fibreG
    };
}

Macros& Macros::operator+=(const Macros& other) noexcept {
    kcal          += other.kcal;
    proteineG     += other.proteineG;
    carboidratiG  += other.carboidratiG;
    grassiG       += other.grassiG;
    fibreG        += other.fibreG;
    return *this;
}

// ─── Costruttori FoodItem ─────────────────────────────────────────────────────

FoodItem::FoodItem(int         id,
                   std::string nome,
                   double      kcalPer100g,
                   double      proteineG,
                   double      carboidratiG,
                   double      grassiG,
                   double      fibreG)
    : id_          (id)
    , nome_        (std::move(nome))
    , kcalPer100g_ (kcalPer100g)
    , proteineG_   (proteineG)
    , carboidratiG_(carboidratiG)
    , grassiG_     (grassiG)
    , fibreG_      (fibreG)
    , fonte_       (std::nullopt)
{
    if (nome_.empty()) {
        throw std::invalid_argument("[FoodItem] Il nome dell'alimento non può essere vuoto.");
    }
    // Delega la validazione numerica all'helper per non duplicare la logica
    validaProfilo(kcalPer100g_, proteineG_, carboidratiG_, grassiG_, fibreG_);
}

FoodItem::FoodItem(std::string nome,
                   double      kcalPer100g,
                   double      proteineG,
                   double      carboidratiG,
                   double      grassiG,
                   double      fibreG)
    : FoodItem(0,
               std::move(nome),
               kcalPer100g,
               proteineG,
               carboidratiG,
               grassiG,
               fibreG)
{}

// ─── Setter ───────────────────────────────────────────────────────────────────

void FoodItem::setNome(std::string_view nome) {
    if (nome.empty()) {
        throw std::invalid_argument("[FoodItem::setNome] Il nome non può essere vuoto.");
    }
    nome_ = std::string(nome);
}

void FoodItem::setFonte(std::string_view fonte) {
    if (fonte.empty()) {
        fonte_ = std::nullopt;
    } else {
        fonte_ = std::string(fonte);
    }
}

void FoodItem::aggiornaProfilo(double kcalPer100g,
                                double proteineG,
                                double carboidratiG,
                                double grassiG,
                                double fibreG) {
    validaProfilo(kcalPer100g, proteineG, carboidratiG, grassiG, fibreG);

    kcalPer100g_  = kcalPer100g;
    proteineG_    = proteineG;
    carboidratiG_ = carboidratiG;
    grassiG_      = grassiG;
    fibreG_       = fibreG;
}

// ─── Calcolo nutrizionale ─────────────────────────────────────────────────────

Macros FoodItem::calcolaMacrosPer(double quantitaG) const {
    if (quantitaG <= 0.0) {
        throw std::invalid_argument(
            "[FoodItem::calcolaMacrosPer] La quantità in grammi deve essere > 0. "
            "Ricevuto: " + std::to_string(quantitaG));
    }

    // Regola del tre: tutti i valori sono per 100g nel DB
    const double fattore = quantitaG / 100.0;

    return Macros{
        kcalPer100g_  * fattore,
        proteineG_    * fattore,
        carboidratiG_ * fattore,
        grassiG_      * fattore,
        fibreG_       * fattore
    };
}

Macros FoodItem::getMacrosPer100g() const noexcept {
    return Macros{
        kcalPer100g_,
        proteineG_,
        carboidratiG_,
        grassiG_,
        fibreG_
    };
}

// ─── Helper privato ───────────────────────────────────────────────────────────

void FoodItem::validaProfilo(double kcal, double prot,
                              double carb, double grassi, double fibre) const {
    if (kcal < 0.0) {
        throw std::invalid_argument("[FoodItem] kcalPer100g non può essere negativo.");
    }
    if (prot < 0.0) {
        throw std::invalid_argument("[FoodItem] proteineG non può essere negativo.");
    }
    if (carb < 0.0) {
        throw std::invalid_argument("[FoodItem] carboidratiG non può essere negativo.");
    }
    if (grassi < 0.0) {
        throw std::invalid_argument("[FoodItem] grassiG non può essere negativo.");
    }
    if (fibre < 0.0) {
        throw std::invalid_argument("[FoodItem] fibreG non può essere negativo.");
    }
}

} // namespace pforce
