/**
 * @file    WorkoutSession.cpp
 * @brief   Implementazione di WorkoutSession — diario di un allenamento eseguito.
 *
 * La logica di State machine (avviaSessione / completaSessione / interrompiSessione)
 * è implementata qui con guard espliciti sullo stato corrente: una transizione
 * non valida lancia std::logic_error, impedendo corruzione dei dati sia in
 * memoria che successivamente nel DB.
 *
 * POSIZIONE NEL PROGETTO: models/WorkoutSession.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "WorkoutSession.h"
#include <stdexcept>
#include <algorithm>
#include <numeric>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

WorkoutSession::WorkoutSession(int           id,
                               int           idCliente,
                               int           idAssegnazione,
                               StatoSessione stato,
                               TimePoint     dataInizio)
    : id_              (id)
    , idCliente_       (idCliente)
    , idAssegnazione_  (idAssegnazione)
    , stato_           (stato)
    , dataInizio_      (dataInizio)
    , dataFine_        (std::nullopt)
    , calorieBruciate_ (0.0)
    , noteCliente_     ()
    , exerciseLogs_    ()
{
    if (idCliente_ <= 0) {
        throw std::invalid_argument(
            "[WorkoutSession] idCliente deve essere un ID utente valido (> 0).");
    }
    if (idAssegnazione_ <= 0) {
        throw std::invalid_argument(
            "[WorkoutSession] idAssegnazione deve essere un ID valido (> 0).");
    }
}

// Costruttore "nuova sessione" — avvia immediatamente in stato ATTIVA
WorkoutSession::WorkoutSession(int idCliente, int idAssegnazione)
    : WorkoutSession(0,
                     idCliente,
                     idAssegnazione,
                     StatoSessione::ATTIVA,
                     std::chrono::system_clock::now())
{}

// ─── Setter con validazione ───────────────────────────────────────────────────

void WorkoutSession::setNoteCliente(std::string_view note) {
    noteCliente_ = std::string(note);
}

// ─── State machine: ciclo di vita della sessione ──────────────────────────────

void WorkoutSession::avviaSessione() {
    if (stato_ != StatoSessione::PIANIFICATA) {
        throw std::logic_error(
            "[WorkoutSession::avviaSessione] Transizione non valida: "
            "la sessione deve essere in stato PIANIFICATA per poter essere avviata. "
            "Stato corrente: " + statoToString());
    }

    stato_      = StatoSessione::ATTIVA;
    dataInizio_ = std::chrono::system_clock::now();
}

void WorkoutSession::completaSessione(double calorieBruciate) {
    if (stato_ != StatoSessione::ATTIVA) {
        throw std::logic_error(
            "[WorkoutSession::completaSessione] Transizione non valida: "
            "la sessione deve essere ATTIVA per poter essere completata. "
            "Stato corrente: " + statoToString());
    }

    stato_             = StatoSessione::COMPLETATA;
    dataFine_          = std::chrono::system_clock::now();
    calorieBruciate_   = calorieBruciate;
}

void WorkoutSession::interrompiSessione() {
    if (stato_ != StatoSessione::ATTIVA) {
        throw std::logic_error(
            "[WorkoutSession::interrompiSessione] Transizione non valida: "
            "la sessione deve essere ATTIVA per poter essere interrotta. "
            "Stato corrente: " + statoToString());
    }

    stato_    = StatoSessione::INTERROTTA;
    dataFine_ = std::chrono::system_clock::now();
}

// ─── Gestione log esercizi ────────────────────────────────────────────────────

void WorkoutSession::aggiungiLog(const ExerciseLog& log) {
    // Guard di stato: non si possono aggiungere log a una sessione non attiva
    if (stato_ != StatoSessione::ATTIVA) {
        throw std::logic_error(
            "[WorkoutSession::aggiungiLog] Non è possibile aggiungere log a una sessione "
            "non in stato ATTIVA. Stato corrente: " + statoToString());
    }

    // Validazione dati del log
    if (log.idEsercizio <= 0) {
        throw std::invalid_argument(
            "[WorkoutSession::aggiungiLog] idEsercizio deve essere > 0.");
    }
    if (log.serieEseguite < 0) {
        throw std::invalid_argument(
            "[WorkoutSession::aggiungiLog] serieEseguite non può essere negativo.");
    }

    exerciseLogs_.push_back(log);
}

bool WorkoutSession::aggiornaLog(int idLog, const ExerciseLog& datiAggiornati) {
    auto it = std::find_if(exerciseLogs_.begin(), exerciseLogs_.end(),
        [idLog](const ExerciseLog& l) { return l.id == idLog; });

    if (it == exerciseLogs_.end()) return false;

    *it = datiAggiornati;
    return true;
}

// ─── Query di convenienza ─────────────────────────────────────────────────────

long long WorkoutSession::getDurataSec() const noexcept {
    if (stato_ == StatoSessione::PIANIFICATA) {
        return 0LL;
    }

    // Se la sessione è terminata usa dataFine, altrimenti calcola fino a now()
    TimePoint fine = dataFine_.value_or(std::chrono::system_clock::now());

    auto durata = std::chrono::duration_cast<std::chrono::seconds>(fine - dataInizio_);
    return durata.count();
}

double WorkoutSession::getVolumeTotaleKg() const noexcept {
    // Volume = Σ (peso × ripetizioni per serie) per ogni log
    return std::accumulate(exerciseLogs_.begin(), exerciseLogs_.end(), 0.0,
        [](double acc, const ExerciseLog& log) {
            // Somma le ripetizioni di tutte le serie completate
            int totalRips = std::accumulate(
                log.ripetizioniEff.begin(), log.ripetizioniEff.end(), 0);
            return acc + (log.pesoEffKg * totalRips);
        });
}

int WorkoutSession::getNumEserciziCompletati() const noexcept {
    return static_cast<int>(
        std::count_if(exerciseLogs_.begin(), exerciseLogs_.end(),
            [](const ExerciseLog& l) { return l.completato; }));
}

std::string WorkoutSession::statoToString() const {
    switch (stato_) {
        case StatoSessione::PIANIFICATA: return "Pianificata";
        case StatoSessione::ATTIVA:      return "Attiva";
        case StatoSessione::COMPLETATA:  return "Completata";
        case StatoSessione::INTERROTTA:  return "Interrotta";
        default:                         return "Sconosciuto";
    }
}

bool WorkoutSession::isTerminata() const noexcept {
    return stato_ == StatoSessione::COMPLETATA ||
           stato_ == StatoSessione::INTERROTTA;
}

} // namespace pforce
