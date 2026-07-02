/**
 * @file    Exercise.cpp
 * @brief   Implementazione di Exercise — entità della libreria esercizi.
 *
 * Tutte le operazioni di validazione degli input sono concentrate qui
 * (setNome, aggiungiMuscolo, ecc.) in modo che il Model rigetti dati
 * incongruenti prima ancora che arrivino al DAO.
 *
 * POSIZIONE NEL PROGETTO: models/Exercise.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Exercise.h"
#include <stdexcept>
#include <algorithm>
#include <iterator>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

Exercise::Exercise(int               id,
                   std::string       nome,
                   std::string       descrizione,
                   LivelloDifficolta livello,
                   int               idCategoria,
                   int               durataStimataSec,
                   double            calorieStimatePer,
                   bool              pubblico,
                   int               creatoDa)
    : id_               (id)
    , nome_             (std::move(nome))
    , descrizione_      (std::move(descrizione))
    , istruzioni_       ()
    , videoUrl_         (std::nullopt)
    , livello_          (livello)
    , idCategoria_      (idCategoria)
    , durataStimataSec_ (durataStimataSec)
    , calorieStimatePer_(calorieStimatePer)
    , pubblico_         (pubblico)
    , creatoDa_         (creatoDa)
    , muscoli_          ()
{
    // Validazione degli invarianti di business al momento della costruzione
    if (nome_.empty()) {
        throw std::invalid_argument("[Exercise] Il nome dell'esercizio non può essere vuoto.");
    }
    if (idCategoria_ <= 0) {
        throw std::invalid_argument("[Exercise] idCategoria deve essere un ID valido (> 0).");
    }
    if (creatoDa_ <= 0) {
        throw std::invalid_argument("[Exercise] creatoDa deve essere un ID utente valido (> 0).");
    }
    if (durataStimataSec_ < 0) {
        throw std::invalid_argument("[Exercise] La durata stimata non può essere negativa.");
    }
    if (calorieStimatePer_ < 0.0) {
        throw std::invalid_argument("[Exercise] Le calorie stimate non possono essere negative.");
    }
}

// Costruttore "nuovo esercizio" — delega al costruttore principale con id = 0
Exercise::Exercise(std::string       nome,
                   std::string       descrizione,
                   LivelloDifficolta livello,
                   int               idCategoria,
                   int               durataStimataSec,
                   double            calorieStimatePer,
                   bool              pubblico,
                   int               creatoDa)
    : Exercise(0,
               std::move(nome),
               std::move(descrizione),
               livello,
               idCategoria,
               durataStimataSec,
               calorieStimatePer,
               pubblico,
               creatoDa)
{}

// ─── Setter con validazione ───────────────────────────────────────────────────

void Exercise::setNome(std::string_view nome) {
    if (nome.empty()) {
        throw std::invalid_argument("[Exercise::setNome] Il nome non può essere vuoto.");
    }
    nome_ = std::string(nome);
}

void Exercise::setDescrizione(std::string_view descrizione) {
    // La descrizione può essere vuota (campo opzionale nel DB)
    descrizione_ = std::string(descrizione);
}

void Exercise::setIstruzioni(std::string_view istruzioni) {
    istruzioni_ = std::string(istruzioni);
}

void Exercise::setVideoUrl(std::string_view url) {
    if (url.empty()) {
        videoUrl_ = std::nullopt; // Reimposta a NULL nel DB
    } else {
        videoUrl_ = std::string(url);
    }
}

// ─── Gestione muscoli ─────────────────────────────────────────────────────────

void Exercise::aggiungiMuscolo(int idMuscolo, std::string_view nomeMuscolo, TipoMuscolo tipo) {
    if (idMuscolo <= 0) {
        throw std::invalid_argument("[Exercise::aggiungiMuscolo] idMuscolo deve essere > 0.");
    }

    // Evita duplicati: un muscolo non può comparire due volte con lo stesso tipo
    auto it = std::find_if(muscoli_.begin(), muscoli_.end(),
        [idMuscolo, tipo](const MuscleEntry& entry) {
            return entry.idMuscolo == idMuscolo && entry.tipo == tipo;
        });

    if (it != muscoli_.end()) {
        // Aggiorna il nome se già presente (riallineamento dopo JOIN del DAO)
        it->nomeMuscolo = std::string(nomeMuscolo);
        return;
    }

    muscoli_.push_back({ idMuscolo, std::string(nomeMuscolo), tipo });
}

// ─── Query di convenienza ─────────────────────────────────────────────────────

std::vector<MuscleEntry> Exercise::getMuscoliPrimari() const {
    std::vector<MuscleEntry> result;
    // Erase-Remove idiom applicato a copia — non modifica il membro
    std::copy_if(muscoli_.begin(), muscoli_.end(), std::back_inserter(result),
        [](const MuscleEntry& e) { return e.tipo == TipoMuscolo::PRIMARIO; });
    return result;
}

std::vector<MuscleEntry> Exercise::getMuscoliSecondari() const {
    std::vector<MuscleEntry> result;
    std::copy_if(muscoli_.begin(), muscoli_.end(), std::back_inserter(result),
        [](const MuscleEntry& e) { return e.tipo == TipoMuscolo::SECONDARIO; });
    return result;
}

std::string Exercise::livelloToString() const {
    switch (livello_) {
        case LivelloDifficolta::PRINCIPIANTE: return "Principiante";
        case LivelloDifficolta::INTERMEDIO:   return "Intermedio";
        case LivelloDifficolta::AVANZATO:     return "Avanzato";
        default:                              return "Sconosciuto";
    }
}

} // namespace pforce
