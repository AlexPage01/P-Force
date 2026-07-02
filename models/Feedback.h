/**
 * @file    Feedback.h
 * @brief   Entità che rappresenta una valutazione lasciata da un Cliente
 *          su un programma di allenamento o su un piano nutrizionale.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   Feedback è una pure entity class che modella un record della tabella
 *   `feedback`. Non conosce il database, la View né il Controller (SRP).
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 11) ────────────
 *   feedback → id, id_cliente, id_programma (nullable), id_piano (nullable),
 *              voto (1–5), commento (max 1000 char, nullable),
 *              data_feedback
 *
 *   Vincoli DB rilevanti:
 *     CHECK(voto BETWEEN 1 AND 5)
 *     CHECK(commento IS NULL OR LENGTH(commento) <= 1000)
 *     CHECK( (id_programma IS NOT NULL AND id_piano IS NULL) OR
 *            (id_programma IS NULL     AND id_piano IS NOT NULL) )
 *     UNIQUE(id_cliente, id_programma)
 *     UNIQUE(id_cliente, id_piano)
 *
 * ─── PATTERN: Exclusive Arc ──────────────────────────────────────────────────
 *   La tabella usa il pattern "exclusive arc": un Feedback appartiene
 *   ESATTAMENTE a uno dei due target (programma OPPURE piano), mai ad
 *   entrambi né a nessuno. Questo vincolo è garantito sia dal CHECK del DB
 *   sia dall'enum class TargetType + dalla logica del costruttore nel Model,
 *   che costituisce la prima linea di difesa (defense-in-depth).
 *
 *   Alternativa scartata: due tabelle separate (FeedbackProgramma /
 *   FeedbackPiano) avrebbero duplicato tutto il codice DAO e Model per
 *   strutture identiche — scelta esplicitata nel DB Design doc.
 *
 * ─── REGOLA BUSINESS: finestra di modifica (RF-11 / RF-11b) ─────────────────
 *   Un Feedback può essere modificato (voto e/o commento) entro 7 giorni
 *   dalla sua pubblicazione. Il metodo `isModificabile()` incapsula questa
 *   regola nel Model, evitando di replicarla nel Controller e nella View.
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • `TargetType` enum class per type-safety sull'exclusive arc.
 *   • `voto` rappresentato come `uint8_t` (range 1-5, mai negativo).
 *   • `commento` è `std::optional<std::string>`: nullable nel DB.
 *   • `dataFeedback` usa `std::chrono::system_clock::time_point`.
 *   • `isModificabile()` calcola la finestra dei 7 giorni tramite
 *     `std::chrono::duration`, senza dipendenze esterne.
 *   • Copy DELETED, Move ENABLED — coerente con tutte le altre entity.
 *   • `operator==` su id (entity equality).
 *   • `operator<` su dataFeedback: permette ordinamento cronologico
 *     in `std::sort` senza comparatori esterni.
 *
 * POSIZIONE NEL PROGETTO: models/Feedback.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include <string>
#include <optional>
#include <chrono>
#include <cstdint>

namespace pforce {

// ─── Enumerazione: target del feedback (exclusive arc) ───────────────────────

/**
 * @brief Indica se il feedback è rivolto a un programma di allenamento
 *        o a un piano nutrizionale.
 *
 * Replica il CHECK constraint del DB che garantisce che esattamente
 * una delle due FK (id_programma, id_piano) sia valorizzata.
 */
enum class FeedbackTarget : uint8_t {
    PROGRAMMA = 0,  ///< Il feedback valuta un programma di allenamento
    PIANO     = 1   ///< Il feedback valuta un piano nutrizionale
};

// ─── Costanti di dominio ──────────────────────────────────────────────────────

/** @brief Voto minimo accettato (CHECK constraint: voto >= 1). */
inline constexpr int VOTO_MIN = 1;

/** @brief Voto massimo accettato (CHECK constraint: voto <= 5). */
inline constexpr int VOTO_MAX = 5;

/** @brief Lunghezza massima del commento (CHECK: LENGTH(commento) <= 1000). */
inline constexpr std::size_t COMMENTO_MAX_LEN = 1000;

/** @brief Finestra temporale di modifica in giorni (RF-11 / RF-11b). */
inline constexpr int FINESTRA_MODIFICA_GIORNI = 7;

// ─── Classe Feedback ──────────────────────────────────────────────────────────

/**
 * @brief Valutazione (voto + commento) lasciata da un Cliente su un
 *        programma di allenamento o su un piano nutrizionale.
 *
 * Un Cliente può lasciare al massimo un Feedback per programma e un Feedback
 * per piano (vincolo UNIQUE nel DB replicato dal FeedbackDAO prima dell'INSERT).
 * La modifica è consentita entro 7 giorni dalla pubblicazione (RF-11).
 */
class Feedback {
public:
    // ── Tipo alias ────────────────────────────────────────────────────────
    using TimePoint = std::chrono::system_clock::time_point;

    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO per ricostruire dal DB.
     *
     * @param id           PK della tabella feedback (0 = non ancora persistito)
     * @param idCliente    FK → utenti.id (Cliente autore)
     * @param target       PROGRAMMA o PIANO (exclusive arc)
     * @param idTarget     FK → programmi_allenamento.id OPPURE piani_nutrizionali.id
     * @param voto         Valutazione da 1 a 5 (inclusivi)
     * @param commento     Testo libero opzionale (max 1000 caratteri)
     * @param dataFeedback Timestamp di pubblicazione
     *
     * @throws std::invalid_argument se voto non è in [1, 5]
     * @throws std::invalid_argument se commento supera 1000 caratteri
     * @throws std::invalid_argument se idCliente o idTarget non sono > 0
     */
    Feedback(int                      id,
             int                      idCliente,
             FeedbackTarget           target,
             int                      idTarget,
             int                      voto,
             std::optional<std::string> commento,
             TimePoint                dataFeedback);

    /**
     * @brief Costruttore "nuovo feedback" — dataFeedback = now(), id = 0.
     *        Usato dal Controller quando il Cliente invia una nuova valutazione.
     *
     * @param idCliente  FK → utenti.id
     * @param target     PROGRAMMA o PIANO
     * @param idTarget   Id del programma o piano valutato
     * @param voto       Valutazione da 1 a 5
     * @param commento   Testo opzionale (std::nullopt = nessun commento)
     */
    Feedback(int                      idCliente,
             FeedbackTarget           target,
             int                      idTarget,
             int                      voto,
             std::optional<std::string> commento = std::nullopt);

    ~Feedback() = default;

    Feedback(const Feedback&)            = delete;
    Feedback& operator=(const Feedback&) = delete;

    Feedback(Feedback&&) noexcept            = default;
    Feedback& operator=(Feedback&&) noexcept = default;

    // ── Getter ────────────────────────────────────────────────────────────

    [[nodiscard]] int            getId()          const noexcept { return id_;           }
    [[nodiscard]] int            getIdCliente()   const noexcept { return idCliente_;    }
    [[nodiscard]] FeedbackTarget getTarget()      const noexcept { return target_;       }
    [[nodiscard]] int            getIdTarget()    const noexcept { return idTarget_;     }
    [[nodiscard]] int            getVoto()        const noexcept { return voto_;         }
    [[nodiscard]] TimePoint      getDataFeedback()const noexcept { return dataFeedback_; }

    /**
     * @brief Testo del commento. std::nullopt se il Cliente non ha commentato.
     */
    [[nodiscard]] const std::optional<std::string>& getCommento() const noexcept {
        return commento_;
    }

    // ── Setter (solo DAO + operazioni di modifica consentita) ─────────────

    /** @brief Impostato dal DAO dopo INSERT (sqlite3_last_insert_rowid). */
    void setId(int id) noexcept { id_ = id; }

    /**
     * @brief Aggiorna il voto. Consentito solo entro la finestra di 7 giorni.
     *
     * @throws std::logic_error     se la finestra di modifica è scaduta
     * @throws std::invalid_argument se il nuovo voto non è in [1, 5]
     */
    void setVoto(int nuovoVoto);

    /**
     * @brief Aggiorna o rimuove il commento. Consentito solo entro 7 giorni.
     *
     * @param nuovoCommento Nuovo testo, oppure std::nullopt per rimuoverlo
     * @throws std::logic_error     se la finestra di modifica è scaduta
     * @throws std::invalid_argument se il testo supera 1000 caratteri
     */
    void setCommento(std::optional<std::string> nuovoCommento);

    // ── Query di convenienza (exclusive arc) ──────────────────────────────

    /**
     * @brief true se questo feedback valuta un programma di allenamento.
     *        Shortcut di (getTarget() == FeedbackTarget::PROGRAMMA).
     */
    [[nodiscard]] bool isProgramma() const noexcept {
        return target_ == FeedbackTarget::PROGRAMMA;
    }

    /**
     * @brief true se questo feedback valuta un piano nutrizionale.
     *        Shortcut di (getTarget() == FeedbackTarget::PIANO).
     */
    [[nodiscard]] bool isPiano() const noexcept {
        return target_ == FeedbackTarget::PIANO;
    }

    // ── Regola di business: finestra di modifica ──────────────────────────

    /**
     * @brief Verifica se il feedback è ancora modificabile (RF-11 / RF-11b).
     *
     * Un feedback può essere modificato entro FINESTRA_MODIFICA_GIORNI (7)
     * giorni dalla sua pubblicazione.
     *
     * @param adesso  Timestamp corrente (default = now(); override nei test)
     * @return true   se (adesso - dataFeedback) <= 7 giorni
     */
    [[nodiscard]] bool isModificabile(
        TimePoint adesso = std::chrono::system_clock::now()) const noexcept;

    /**
     * @brief Calcola i giorni rimanenti nella finestra di modifica.
     *
     * @param adesso  Timestamp corrente
     * @return Giorni interi rimanenti (0 se la finestra è scaduta o uguale)
     */
    [[nodiscard]] int giorniRimastiModifica(
        TimePoint adesso = std::chrono::system_clock::now()) const noexcept;

    // ── Presentazione ─────────────────────────────────────────────────────

    /**
     * @brief Converte il target in stringa leggibile per la View.
     * @return "Programma" | "Piano Nutrizionale"
     */
    [[nodiscard]] std::string targetToString() const;

    /**
     * @brief Restituisce il voto come stringa di stelle (es. voto=4 → "★★★★☆").
     *        Utile per rendering testuale nella View prima che la GUI sia pronta.
     */
    [[nodiscard]] std::string votoToStelle() const;

    // ── Ordinamento ───────────────────────────────────────────────────────

    /**
     * @brief Ordina cronologicamente: feedback più vecchio < feedback più recente.
     *        Permette std::sort su vettori di Feedback senza comparatori esterni.
     */
    bool operator<(const Feedback& other) const noexcept {
        return dataFeedback_ < other.dataFeedback_;
    }

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const Feedback& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const Feedback& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB (tabella feedback) ────────────────────────

    int                        id_;           ///< PK tabella feedback
    int                        idCliente_;    ///< FK → utenti.id (Cliente autore)
    FeedbackTarget             target_;       ///< Tipo target: PROGRAMMA o PIANO
    int                        idTarget_;     ///< FK → id del programma o del piano
    int                        voto_;         ///< Valutazione 1–5
    std::optional<std::string> commento_;     ///< Testo libero (nullable, max 1000 char)
    TimePoint                  dataFeedback_; ///< Timestamp di pubblicazione

    // ── Helper privati ────────────────────────────────────────────────────

    /**
     * @brief Valida il voto nel range [VOTO_MIN, VOTO_MAX].
     * @throws std::invalid_argument se fuori range
     */
    void validaVoto(int voto) const;

    /**
     * @brief Valida la lunghezza del commento (max COMMENTO_MAX_LEN caratteri).
     * @throws std::invalid_argument se supera il limite
     */
    void validaCommento(const std::string& commento) const;

    /**
     * @brief Controlla che la finestra di modifica non sia scaduta.
     * @throws std::logic_error se scaduta
     */
    void verificaFinestraModifica(TimePoint adesso) const;
};

} // namespace pforce
