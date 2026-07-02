/**
 * @file    Feedback.cpp
 * @brief   Implementazione di Feedback — valutazione cliente su programma o piano.
 *
 * ─── NOTE IMPLEMENTATIVE ─────────────────────────────────────────────────────
 *   • La validazione dell'exclusive arc (PROGRAMMA vs PIANO) è gestita
 *     dall'enum FeedbackTarget: è impossibile costruire un Feedback ambiguo
 *     perché il tipo del target è dichiarato esplicitamente nel costruttore.
 *     Il CHECK DB rimane la seconda linea di difesa.
 *
 *   • La finestra di modifica (7 giorni) è calcolata con std::chrono in modo
 *     preciso al secondo. Il parametro `adesso` nei metodi isModificabile() e
 *     giorniRimastiModifica() è iniettabile per i test unitari: i test possono
 *     passare un TimePoint fittizio senza dover manipolare l'orologio di sistema.
 *
 *   • votoToStelle() usa i caratteri Unicode ★ (U+2605) e ☆ (U+2606):
 *     coerente con il design "minimal professionale" della GUI (dark mode).
 *     Se il terminale non supporta UTF-8, la View può usare getVoto()
 *     direttamente e costruire la propria rappresentazione.
 *
 * POSIZIONE NEL PROGETTO: models/Feedback.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Feedback.h"
#include <stdexcept>
#include <string>

namespace pforce {

// ─── Costruttori ──────────────────────────────────────────────────────────────

Feedback::Feedback(int                        id,
                   int                        idCliente,
                   FeedbackTarget             target,
                   int                        idTarget,
                   int                        voto,
                   std::optional<std::string> commento,
                   TimePoint                  dataFeedback)
    : id_          (id)
    , idCliente_   (idCliente)
    , target_      (target)
    , idTarget_    (idTarget)
    , voto_        (voto)
    , commento_    (std::move(commento))
    , dataFeedback_(dataFeedback)
{
    // Validazione invarianti strutturali
    if (idCliente_ <= 0) {
        throw std::invalid_argument(
            "[Feedback] idCliente deve essere un ID utente valido (> 0).");
    }
    if (idTarget_ <= 0) {
        throw std::invalid_argument(
            "[Feedback] idTarget deve essere un ID valido (> 0). "
            "Target: " + targetToString());
    }

    // Valida voto — replica CHECK(voto BETWEEN 1 AND 5) del DB
    validaVoto(voto_);

    // Valida commento se presente — replica CHECK(LENGTH(commento) <= 1000)
    if (commento_.has_value()) {
        validaCommento(commento_.value());
    }
}

// Costruttore "nuovo feedback" — dataFeedback = now(), id = 0
Feedback::Feedback(int                        idCliente,
                   FeedbackTarget             target,
                   int                        idTarget,
                   int                        voto,
                   std::optional<std::string> commento)
    : Feedback(0,
               idCliente,
               target,
               idTarget,
               voto,
               std::move(commento),
               std::chrono::system_clock::now())
{}

// ─── Setter con validazione e guardia temporale ───────────────────────────────

void Feedback::setVoto(int nuovoVoto) {
    // Prima controlla la finestra: non ha senso validare il voto
    // se la modifica è comunque vietata
    verificaFinestraModifica(std::chrono::system_clock::now());
    validaVoto(nuovoVoto);
    voto_ = nuovoVoto;
}

void Feedback::setCommento(std::optional<std::string> nuovoCommento) {
    verificaFinestraModifica(std::chrono::system_clock::now());

    if (nuovoCommento.has_value()) {
        validaCommento(nuovoCommento.value());
    }

    commento_ = std::move(nuovoCommento);
}

// ─── Regola di business: finestra di modifica ─────────────────────────────────

bool Feedback::isModificabile(TimePoint adesso) const noexcept {
    using namespace std::chrono;

    // Calcola l'età del feedback in secondi
    const auto eta = duration_cast<seconds>(adesso - dataFeedback_);

    // Converte la finestra da giorni a secondi per il confronto
    constexpr auto finestraSecondi =
        seconds(static_cast<long long>(FINESTRA_MODIFICA_GIORNI) * 24 * 60 * 60);

    return eta <= finestraSecondi;
}

int Feedback::giorniRimastiModifica(TimePoint adesso) const noexcept {
    using namespace std::chrono;

    const auto eta = duration_cast<hours>(adesso - dataFeedback_);

    // Giorni trascorsi (divisione intera — arrotondamento per difetto)
    const int giorniTrascorsi = static_cast<int>(eta.count() / 24);
    const int rimanenti       = FINESTRA_MODIFICA_GIORNI - giorniTrascorsi;

    // Non restituisce mai valori negativi: 0 significa "finestra scaduta"
    return (rimanenti > 0) ? rimanenti : 0;
}

// ─── Presentazione ────────────────────────────────────────────────────────────

std::string Feedback::targetToString() const {
    switch (target_) {
        case FeedbackTarget::PROGRAMMA: return "Programma";
        case FeedbackTarget::PIANO:     return "Piano Nutrizionale";
        default:                        return "Sconosciuto";
    }
}

std::string Feedback::votoToStelle() const {
    // Caratteri Unicode: ★ (U+2605) stelle piene, ☆ (U+2606) stelle vuote
    // Esempio: voto=3 → "★★★☆☆"
    std::string stelle;
    stelle.reserve(VOTO_MAX * 3); // ogni carattere Unicode occupa 3 byte in UTF-8

    for (int i = 1; i <= VOTO_MAX; ++i) {
        stelle += (i <= voto_) ? "★" : "☆";
    }
    return stelle;
}

// ─── Helper privati ───────────────────────────────────────────────────────────

void Feedback::validaVoto(int voto) const {
    if (voto < VOTO_MIN || voto > VOTO_MAX) {
        throw std::invalid_argument(
            "[Feedback] Il voto deve essere compreso tra " +
            std::to_string(VOTO_MIN) + " e " + std::to_string(VOTO_MAX) +
            ". Ricevuto: " + std::to_string(voto));
    }
}

void Feedback::validaCommento(const std::string& commento) const {
    if (commento.size() > COMMENTO_MAX_LEN) {
        throw std::invalid_argument(
            "[Feedback] Il commento supera la lunghezza massima di " +
            std::to_string(COMMENTO_MAX_LEN) + " caratteri. "
            "Lunghezza attuale: " + std::to_string(commento.size()));
    }
}

void Feedback::verificaFinestraModifica(TimePoint adesso) const {
    if (!isModificabile(adesso)) {
        throw std::logic_error(
            "[Feedback] La finestra di modifica di " +
            std::to_string(FINESTRA_MODIFICA_GIORNI) +
            " giorni è scaduta. "
            "Il feedback non può più essere modificato.");
    }
}

} // namespace pforce
