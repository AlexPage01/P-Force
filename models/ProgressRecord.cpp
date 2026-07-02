/**
 * @file    ProgressRecord.cpp
 * @brief   Implementazione di ProgressRecord — snapshot biometrico e statistiche
 *          di allenamento di un Cliente nella serie temporale dei progressi.
 *
 * ─── NOTE IMPLEMENTATIVE ─────────────────────────────────────────────────────
 *   • Il BMI non viene calcolato qui al momento della costruzione: il trigger
 *     SQLite `trg_progressi_after_insert_bmi` lo calcola lato DB dopo INSERT.
 *     Il DAO re-fetcha il record e chiama setBmi() per allinearlo in memoria.
 *   • calcolaBmiLocale() è un metodo statico puro: utile per preview UI e test.
 *   • calcolaDelta() lavora su std::optional in modo null-safe: se uno dei due
 *     record non ha un campo valorizzato, il delta corrispondente è nullopt.
 *   • getDurataTotaleFormattata() usa la divisione intera per estrarre ore e
 *     minuti: nessuna dipendenza da <chrono> per questa operazione semplice.
 *
 * POSIZIONE NEL PROGETTO: models/ProgressRecord.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "ProgressRecord.h"
#include <stdexcept>
#include <cmath>    // std::round, std::pow
#include <string>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

ProgressRecord::ProgressRecord(int                   id,
                               int                   idUtente,
                               DatePoint             dataMisura,
                               double                pesoKg,
                               std::optional<double> bmi,
                               std::optional<double> massaGrassaPct,
                               std::optional<double> massaMagraKg,
                               int                   allenamentiCompletati,
                               long long             durataTotaleSec)
    : id_                   (id)
    , idUtente_             (idUtente)
    , dataMisura_           (dataMisura)
    , pesoKg_               (pesoKg)
    , bmi_                  (bmi)
    , massaGrassaPct_       (massaGrassaPct)
    , massaMagraKg_         (massaMagraKg)
    , note_                 ()
    , allenamentiCompletati_(allenamentiCompletati)
    , durataTotaleSec_      (durataTotaleSec)
{
    valida(pesoKg_, allenamentiCompletati_, durataTotaleSec_);

    // Validazione opzionali se presenti
    if (bmi_.has_value() && bmi_.value() <= 0.0) {
        throw std::invalid_argument("[ProgressRecord] Il BMI deve essere > 0.");
    }
    if (massaGrassaPct_.has_value()) {
        const double pct = massaGrassaPct_.value();
        if (pct < 0.0 || pct > 100.0) {
            throw std::invalid_argument(
                "[ProgressRecord] massaGrassaPct deve essere compresa tra 0 e 100. "
                "Ricevuto: " + std::to_string(pct));
        }
    }
    if (massaMagraKg_.has_value() && massaMagraKg_.value() <= 0.0) {
        throw std::invalid_argument("[ProgressRecord] massaMagraKg deve essere > 0.");
    }
}

// Costruttore "nuova misurazione" — BMI nullopt: sarà calcolato dal trigger DB
ProgressRecord::ProgressRecord(int       idUtente,
                               double    pesoKg,
                               int       allenamentiCompletati,
                               long long durataTotaleSec)
    : ProgressRecord(0,
                     idUtente,
                     std::chrono::system_clock::now(),
                     pesoKg,
                     std::nullopt,   // bmi: trigger DB lo calcolerà
                     std::nullopt,   // massaGrassaPct: opzionale, setter dedicato
                     std::nullopt,   // massaMagraKg: opzionale, setter dedicato
                     allenamentiCompletati,
                     durataTotaleSec)
{}

// ─── Setter limitati ──────────────────────────────────────────────────────────

void ProgressRecord::setBmi(double bmi) {
    if (bmi <= 0.0) {
        throw std::invalid_argument(
            "[ProgressRecord::setBmi] Il BMI deve essere > 0. "
            "Ricevuto: " + std::to_string(bmi));
    }
    bmi_ = bmi;
}

void ProgressRecord::setNote(std::string_view note) {
    // Le note sono testo libero, non hanno vincoli di contenuto
    note_ = std::string(note);
}

void ProgressRecord::setMassaGrassaPct(double massaGrassaPct) {
    if (massaGrassaPct < 0.0 || massaGrassaPct > 100.0) {
        throw std::invalid_argument(
            "[ProgressRecord::setMassaGrassaPct] "
            "La percentuale di massa grassa deve essere compresa tra 0 e 100. "
            "Ricevuto: " + std::to_string(massaGrassaPct));
    }
    massaGrassaPct_ = massaGrassaPct;
}

void ProgressRecord::setMassaMagraKg(double massaMagraKg) {
    if (massaMagraKg <= 0.0) {
        throw std::invalid_argument(
            "[ProgressRecord::setMassaMagraKg] "
            "La massa magra deve essere > 0. "
            "Ricevuto: " + std::to_string(massaMagraKg));
    }
    // Controllo di coerenza fisiologica: la massa magra non può superare il peso
    if (massaMagraKg > pesoKg_) {
        throw std::invalid_argument(
            "[ProgressRecord::setMassaMagraKg] "
            "La massa magra (" + std::to_string(massaMagraKg) +
            " kg) non può essere superiore al peso corporeo (" +
            std::to_string(pesoKg_) + " kg).");
    }
    massaMagraKg_ = massaMagraKg;
}

// ─── Logica di dominio: BMI ───────────────────────────────────────────────────

ClasseBmi ProgressRecord::getClassificazioneBmi() const noexcept {
    if (!bmi_.has_value()) {
        return ClasseBmi::NON_DISPONIBILE;
    }

    const double bmi = bmi_.value();

    // Cut-off OMS per adulti (≥ 18 anni)
    if (bmi < 18.5)  return ClasseBmi::SOTTOPESO;
    if (bmi < 25.0)  return ClasseBmi::NORMOPESO;
    if (bmi < 30.0)  return ClasseBmi::SOVRAPPESO;
    return ClasseBmi::OBESO;
}

std::string ProgressRecord::classificazioneBmiToString() const {
    switch (getClassificazioneBmi()) {
        case ClasseBmi::SOTTOPESO:       return "Sottopeso";
        case ClasseBmi::NORMOPESO:       return "Normopeso";
        case ClasseBmi::SOVRAPPESO:      return "Sovrappeso";
        case ClasseBmi::OBESO:           return "Obeso";
        case ClasseBmi::NON_DISPONIBILE: return "N/D";
        default:                         return "N/D";
    }
}

double ProgressRecord::calcolaBmiLocale(double pesoKg, double altezzaCm) {
    if (altezzaCm <= 0.0) {
        throw std::invalid_argument(
            "[ProgressRecord::calcolaBmiLocale] "
            "L'altezza deve essere > 0 cm. Ricevuto: " + std::to_string(altezzaCm));
    }
    if (pesoKg <= 0.0) {
        throw std::invalid_argument(
            "[ProgressRecord::calcolaBmiLocale] "
            "Il peso deve essere > 0 kg. Ricevuto: " + std::to_string(pesoKg));
    }

    // Formula WHO: BMI = peso_kg / (altezza_m)²
    // Corrisponde esattamente alla formula del trigger trg_progressi_after_insert_bmi
    const double altezzaM = altezzaCm / 100.0;
    const double bmi      = pesoKg / (altezzaM * altezzaM);

    // Arrotondamento a 2 decimali — coerente con ROUND(..., 2) nel trigger SQLite
    return std::round(bmi * 100.0) / 100.0;
}

// ─── Logica di dominio: statistiche allenamento ───────────────────────────────

void ProgressRecord::getDurataTotaleFormattata(int& ore, int& minuti) const noexcept {
    // Divisione intera: nessuna dipendenza da chrono per questa operazione
    const long long totaleMinuti = durataTotaleSec_ / 60LL;
    ore    = static_cast<int>(totaleMinuti / 60LL);
    minuti = static_cast<int>(totaleMinuti % 60LL);
}

long long ProgressRecord::getDurataMediaSessioneSec() const noexcept {
    if (allenamentiCompletati_ == 0) {
        return 0LL;  // Guard: evita divisione per zero
    }
    return durataTotaleSec_ / static_cast<long long>(allenamentiCompletati_);
}

// ─── Confronto tra record ─────────────────────────────────────────────────────

ProgressDelta ProgressRecord::calcolaDelta(const ProgressRecord& precedente) const noexcept {
    ProgressDelta delta{};

    // Delta peso: sempre disponibile (peso è NOT NULL nel DB)
    delta.deltaPesoKg = pesoKg_ - precedente.pesoKg_;

    // Delta BMI: disponibile solo se entrambi i record hanno il BMI valorizzato
    if (bmi_.has_value() && precedente.bmi_.has_value()) {
        delta.deltaBmi = bmi_.value() - precedente.bmi_.value();
    } else {
        delta.deltaBmi = std::nullopt;
    }

    // Delta massa grassa: disponibile solo se entrambi i record la hanno
    if (massaGrassaPct_.has_value() && precedente.massaGrassaPct_.has_value()) {
        delta.deltaMassaGrassaPct =
            massaGrassaPct_.value() - precedente.massaGrassaPct_.value();
    } else {
        delta.deltaMassaGrassaPct = std::nullopt;
    }

    // Delta allenamenti e durata: sempre calcolabili (sono contatori interi)
    delta.deltaAllenamenti = allenamentiCompletati_ - precedente.allenamentiCompletati_;
    delta.deltaDurataSec   = durataTotaleSec_       - precedente.durataTotaleSec_;

    return delta;
}

// ─── Helper privato ───────────────────────────────────────────────────────────

void ProgressRecord::valida(double pesoKg,
                             int    allenamentiCompletati,
                             long long durataSec) const {
    if (idUtente_ <= 0) {
        throw std::invalid_argument(
            "[ProgressRecord] idUtente deve essere un ID valido (> 0).");
    }
    // Limiti fisiologici ragionevoli — coerenti con i CHECK del DB
    // (profili_cliente: peso_kg_iniziale BETWEEN 10 AND 500)
    if (pesoKg <= 0.0 || pesoKg > 500.0) {
        throw std::invalid_argument(
            "[ProgressRecord] pesoKg deve essere compreso tra 0 e 500 kg. "
            "Ricevuto: " + std::to_string(pesoKg));
    }
    if (allenamentiCompletati < 0) {
        throw std::invalid_argument(
            "[ProgressRecord] allenamentiCompletati non può essere negativo.");
    }
    if (durataSec < 0) {
        throw std::invalid_argument(
            "[ProgressRecord] durataTotaleSec non può essere negativa.");
    }
}

} // namespace pforce
