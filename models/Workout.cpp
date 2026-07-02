/**
 * @file    Workout.cpp
 * @brief   Implementazione di Workout — programma di allenamento strutturato.
 *
 * POSIZIONE NEL PROGETTO: models/Workout.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Workout.h"
#include <stdexcept>
#include <algorithm>
#include <numeric>
#include <iterator>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

Workout::Workout(int               id,
                 std::string       titolo,
                 std::string       descrizione,
                 int               idObiettivo,
                 LivelloDifficolta livello,
                 int               durataSettimane,
                 int               sessioniSettimana,
                 int               idTrainer,
                 bool              pubblico)
    : id_               (id)
    , titolo_           (std::move(titolo))
    , descrizione_      (std::move(descrizione))
    , idObiettivo_      (idObiettivo)
    , livello_          (livello)
    , durataSettimane_  (durataSettimane)
    , sessioniSettimana_(sessioniSettimana)
    , idTrainer_        (idTrainer)
    , pubblico_         (pubblico)
    , slots_            ()
{
    if (titolo_.empty()) {
        throw std::invalid_argument("[Workout] Il titolo del programma non può essere vuoto.");
    }
    if (idTrainer_ <= 0) {
        throw std::invalid_argument("[Workout] idTrainer deve essere un ID utente valido (> 0).");
    }
    if (durataSettimane_ <= 0) {
        throw std::invalid_argument("[Workout] durataSettimane deve essere > 0.");
    }
    if (sessioniSettimana_ <= 0 || sessioniSettimana_ > 7) {
        throw std::invalid_argument("[Workout] sessioniSettimana deve essere compreso tra 1 e 7.");
    }
    if (idObiettivo_ <= 0) {
        throw std::invalid_argument("[Workout] idObiettivo deve essere un ID valido (> 0).");
    }
}

Workout::Workout(std::string       titolo,
                 std::string       descrizione,
                 int               idObiettivo,
                 LivelloDifficolta livello,
                 int               durataSettimane,
                 int               sessioniSettimana,
                 int               idTrainer,
                 bool              pubblico)
    : Workout(0,
              std::move(titolo),
              std::move(descrizione),
              idObiettivo,
              livello,
              durataSettimane,
              sessioniSettimana,
              idTrainer,
              pubblico)
{}

// ─── Setter con validazione ───────────────────────────────────────────────────

void Workout::setTitolo(std::string_view titolo) {
    if (titolo.empty()) {
        throw std::invalid_argument("[Workout::setTitolo] Il titolo non può essere vuoto.");
    }
    titolo_ = std::string(titolo);
}

void Workout::setDescrizione(std::string_view descrizione) {
    descrizione_ = std::string(descrizione);
}

// ─── Gestione slot ────────────────────────────────────────────────────────────

void Workout::aggiungiSlot(const WorkoutExerciseSlot& slot) {
    // Validazione invarianti di business sul singolo slot
    if (slot.idEsercizio <= 0) {
        throw std::invalid_argument("[Workout::aggiungiSlot] idEsercizio deve essere > 0.");
    }
    if (slot.serie <= 0) {
        throw std::invalid_argument("[Workout::aggiungiSlot] Il numero di serie deve essere > 0.");
    }
    if (slot.giorno < 1 || slot.giorno > 7) {
        throw std::invalid_argument("[Workout::aggiungiSlot] giorno deve essere compreso tra 1 e 7.");
    }
    if (slot.settimana < 1 || slot.settimana > durataSettimane_) {
        throw std::invalid_argument(
            "[Workout::aggiungiSlot] settimana deve essere compresa tra 1 e durataSettimane.");
    }
    if (slot.ordine <= 0) {
        throw std::invalid_argument("[Workout::aggiungiSlot] ordine deve essere > 0.");
    }

    // Controlla unicità del vincolo (id_programma, settimana, giorno, ordine)
    // — replica il UNIQUE constraint del DB come guardia in-memory.
    auto it = std::find_if(slots_.begin(), slots_.end(),
        [&slot](const WorkoutExerciseSlot& s) {
            return s.settimana == slot.settimana &&
                   s.giorno    == slot.giorno    &&
                   s.ordine    == slot.ordine;
        });

    if (it != slots_.end()) {
        throw std::invalid_argument(
            "[Workout::aggiungiSlot] Esiste già uno slot con settimana="
            + std::to_string(slot.settimana) + ", giorno="
            + std::to_string(slot.giorno)    + ", ordine="
            + std::to_string(slot.ordine)    + ".");
    }

    slots_.push_back(slot);
}

bool Workout::rimuoviSlot(int idSlot) noexcept {
    // Erase-Remove idiom: rimuove il primo slot con id corrispondente
    auto it = std::find_if(slots_.begin(), slots_.end(),
        [idSlot](const WorkoutExerciseSlot& s) { return s.id == idSlot; });

    if (it == slots_.end()) return false;

    slots_.erase(it);
    return true;
}

// ─── Query di convenienza ─────────────────────────────────────────────────────

std::vector<WorkoutExerciseSlot>
Workout::getSlotsByGiorno(int settimana, int giorno) const {
    std::vector<WorkoutExerciseSlot> result;

    std::copy_if(slots_.begin(), slots_.end(), std::back_inserter(result),
        [settimana, giorno](const WorkoutExerciseSlot& s) {
            return s.settimana == settimana && s.giorno == giorno;
        });

    // Ordina per `ordine` in modo che la View riceva già la sequenza corretta
    std::sort(result.begin(), result.end(),
        [](const WorkoutExerciseSlot& a, const WorkoutExerciseSlot& b) {
            return a.ordine < b.ordine;
        });

    return result;
}

std::vector<WorkoutExerciseSlot>
Workout::getSlotsBySettimana(int settimana) const {
    std::vector<WorkoutExerciseSlot> result;

    std::copy_if(slots_.begin(), slots_.end(), std::back_inserter(result),
        [settimana](const WorkoutExerciseSlot& s) {
            return s.settimana == settimana;
        });

    // Ordina prima per giorno, poi per ordine all'interno del giorno
    std::sort(result.begin(), result.end(),
        [](const WorkoutExerciseSlot& a, const WorkoutExerciseSlot& b) {
            if (a.giorno != b.giorno) return a.giorno < b.giorno;
            return a.ordine < b.ordine;
        });

    return result;
}

int Workout::getTotaleSeriePrescritte() const noexcept {
    return std::accumulate(slots_.begin(), slots_.end(), 0,
        [](int acc, const WorkoutExerciseSlot& s) { return acc + s.serie; });
}

std::string Workout::livelloToString() const {
    switch (livello_) {
        case LivelloDifficolta::PRINCIPIANTE: return "Principiante";
        case LivelloDifficolta::INTERMEDIO:   return "Intermedio";
        case LivelloDifficolta::AVANZATO:     return "Avanzato";
        default:                              return "Sconosciuto";
    }
}

} // namespace pforce
