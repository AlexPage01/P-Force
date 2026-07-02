/**
 * @file    ProgressRecord.h
 * @brief   Snapshot biometrico e statistiche di allenamento di un Cliente.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — Model layer) ────────────────────────────────
 *   ProgressRecord modella una riga della tabella `progressi` arricchita
 *   con dati aggregati provenienti dalla tabella `sessioni`.
 *
 *   È una READ-ONLY entity: non esiste un "aggiornamento" di un ProgressRecord,
 *   si crea sempre un nuovo record (serie temporale). Questo rispetta
 *   il modello di dati del DB (ogni INSERT è una nuova misurazione) e
 *   garantisce l'immutabilità dello storico.
 *
 * ─── SCHEMA DB CORRISPONDENTE (pforce_schema_v2.sql — Sezione 4) ─────────────
 *   progressi → id, id_utente, data_misura, peso_kg, bmi,
 *               massa_grassa_pct, massa_magra_kg, note
 *
 *   Dati aggregati (non in progressi, calcolati dal DAO via JOIN):
 *   sessioni  → COUNT(*) WHERE stato='COMPLETATA' AND id_cliente=?
 *               SUM(durata_sec) WHERE stato='COMPLETATA' AND id_cliente=?
 *
 * ─── RAPPORTO CON IL TRIGGER DB (pforce_triggers.sql — TRG 2.1) ──────────────
 *   Il BMI non viene calcolato qui: è responsabilità del trigger SQLite
 *   `trg_progressi_after_insert_bmi` (formula: peso_kg / altezza_m²).
 *   Il DAO legge il valore già calcolato e lo passa al costruttore.
 *   Il Model espone tuttavia `calcolaBmiLocale(altezzaCm)` come metodo
 *   utile nella View per preview in tempo reale (prima del salvataggio)
 *   e nei test unitari in assenza di DB.
 *
 * ─── CLASSIFICAZIONE OMS DEL BMI ─────────────────────────────────────────────
 *   Il Model espone `getClassificazioneBmi()` che restituisce la categoria
 *   OMS (Sottopeso / Normopeso / Sovrappeso / Obeso) come enum + stringa.
 *   È logica di dominio: appartiene al Model, non alla View né al Controller.
 *
 * ─── DECISIONI DI DESIGN ─────────────────────────────────────────────────────
 *   • `ClasseBmi` enum class per type-safety della classificazione OMS.
 *   • Tutti i campi fisici sono `std::optional<double>` perché nel DB
 *     solo `peso_kg` è obbligatorio; `bmi`, `massa_grassa_pct`,
 *     `massa_magra_kg` sono nullable (un utente può registrare solo il peso).
 *   • `allenamenti_completati` e `durata_totale_sec` sono dati aggregati
 *     calcolati dal DAO tramite COUNT/SUM su `sessioni`: non esistono
 *     nella tabella `progressi` ma sono logicamente parte del "report
 *     progressi" mostrato nella dashboard Cliente.
 *   • Copy DELETED, Move ENABLED — coerente con tutte le altre entity.
 *   • Immutabilità: nessun setter modificante dopo la costruzione (la
 *     serie temporale dei progressi non si modifica, si aggiunge).
 *     L'unica eccezione è `setId()`, riservato al DAO dopo INSERT.
 *
 * POSIZIONE NEL PROGETTO: models/ProgressRecord.h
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

// ─── Enumerazione: classificazione BMI secondo OMS ───────────────────────────

/**
 * @brief Classificazione del BMI secondo i cut-off WHO/OMS (adulti ≥ 18 anni).
 *
 * Tabella di riferimento OMS:
 *   < 18.5              → SOTTOPESO
 *   18.5 ≤ bmi < 25.0  → NORMOPESO
 *   25.0 ≤ bmi < 30.0  → SOVRAPPESO
 *   ≥ 30.0              → OBESO
 *
 * NON_DISPONIBILE viene restituito quando il BMI è std::nullopt.
 */
enum class ClasseBmi : uint8_t {
    NON_DISPONIBILE = 0,  ///< BMI non calcolato (altezza mancante o peso assente)
    SOTTOPESO       = 1,  ///< BMI < 18.5
    NORMOPESO       = 2,  ///< 18.5 ≤ BMI < 25.0
    SOVRAPPESO      = 3,  ///< 25.0 ≤ BMI < 30.0
    OBESO           = 4   ///< BMI ≥ 30.0
};

// ─── Value Object: delta tra due ProgressRecord ──────────────────────────────

/**
 * @brief Rappresenta la variazione tra due misurazioni successive.
 *
 * Restituito da ProgressRecord::calcolaDelta(). È un value object:
 * non viene persistito, calcolato on-the-fly dal Service o dalla View
 * per mostrare le frecce di tendenza (↑ ↓) nella dashboard progressi.
 */
struct ProgressDelta {
    std::optional<double> deltaPesoKg;       ///< Variazione peso (+ = aumento)
    std::optional<double> deltaBmi;          ///< Variazione BMI
    std::optional<double> deltaMassaGrassaPct; ///< Variazione % massa grassa
    int                   deltaAllenamenti;  ///< Differenza allenamenti completati
    long long             deltaDurataSec;    ///< Differenza durata totale in secondi
};

// ─── Classe ProgressRecord ───────────────────────────────────────────────────

/**
 * @brief Snapshot biometrico + statistiche allenamento di un Cliente.
 *
 * Ogni istanza rappresenta una singola riga della tabella `progressi`
 * (misurazione biometrica) arricchita con i contatori aggregati delle
 * sessioni di allenamento alla data della misurazione.
 *
 * La serie temporale di ProgressRecord viene usata:
 *   - Per il grafico peso/BMI nella sezione Progressi del Cliente.
 *   - Per la scheda cliente del Trainer (monitoraggio aderenza).
 *   - Per calcolare tendenze (delta tra record consecutivi).
 *
 * Il record è immutabile dopo la costruzione: rispecchia il fatto
 * che i dati storici non vengono mai modificati nel DB.
 */
class ProgressRecord {
public:
    // ── Tipo alias ────────────────────────────────────────────────────────
    using DatePoint = std::chrono::system_clock::time_point;

    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale — usato dal DAO per ricostruire dal DB.
     *
     * @param id              PK della tabella progressi (0 = non ancora persistito)
     * @param idUtente        FK → utenti.id (Cliente proprietario del record)
     * @param dataMisura      Data della misurazione (YYYY-MM-DD nel DB, TimePoint qui)
     * @param pesoKg          Peso in kg (obbligatorio: CHECK nel DB)
     * @param bmi             BMI calcolato dal trigger DB (nullable)
     * @param massaGrassaPct  % massa grassa (nullable, inserita dal Cliente)
     * @param massaMagraKg    Massa magra in kg (nullable, inserita dal Cliente)
     * @param allenamentiCompletati Totale sessioni COMPLETATA fino a questa data
     *                              (aggregato da DAO via COUNT su sessioni)
     * @param durataTotaleSec       Totale secondi di allenamento fino a questa data
     *                              (aggregato da DAO via SUM su sessioni)
     */
    ProgressRecord(int                      id,
                   int                      idUtente,
                   DatePoint                dataMisura,
                   double                   pesoKg,
                   std::optional<double>    bmi,
                   std::optional<double>    massaGrassaPct,
                   std::optional<double>    massaMagraKg,
                   int                      allenamentiCompletati,
                   long long                durataTotaleSec);

    /**
     * @brief Costruttore "nuova misurazione" — da usare quando il Cliente
     *        registra il peso dalla UI. Il BMI è ancora nullopt:
     *        verrà calcolato dal trigger SQLite dopo l'INSERT del DAO.
     *
     * @param idUtente   FK → utenti.id
     * @param pesoKg     Peso rilevato in kg
     * @param allenamentiCompletati  Snapshot corrente del contatore sessioni
     * @param durataTotaleSec        Snapshot corrente del totale secondi
     */
    ProgressRecord(int       idUtente,
                   double    pesoKg,
                   int       allenamentiCompletati,
                   long long durataTotaleSec);

    ~ProgressRecord() = default;

    ProgressRecord(const ProgressRecord&)            = delete;
    ProgressRecord& operator=(const ProgressRecord&) = delete;

    ProgressRecord(ProgressRecord&&) noexcept            = default;
    ProgressRecord& operator=(ProgressRecord&&) noexcept = default;

    // ── Getter — dati persistiti (tabella progressi) ──────────────────────

    [[nodiscard]] int       getId()       const noexcept { return id_;       }
    [[nodiscard]] int       getIdUtente() const noexcept { return idUtente_; }
    [[nodiscard]] DatePoint getDataMisura()const noexcept { return dataMisura_; }
    [[nodiscard]] double    getPesoKg()   const noexcept { return pesoKg_;   }

    /** @brief BMI calcolato dal trigger DB. Nullopt prima del primo INSERT. */
    [[nodiscard]] const std::optional<double>& getBmi()           const noexcept { return bmi_;           }
    [[nodiscard]] const std::optional<double>& getMassaGrassaPct()const noexcept { return massaGrassaPct_;}
    [[nodiscard]] const std::optional<double>& getMassaMagraKg()  const noexcept { return massaMagraKg_;  }
    [[nodiscard]] const std::string&           getNote()           const noexcept { return note_;          }

    // ── Getter — dati aggregati (da sessioni, calcolati dal DAO) ──────────

    /**
     * @brief Numero totale di sessioni COMPLETATE fino alla data del record.
     *        Alimentato dal DAO tramite COUNT(id) su sessioni WHERE stato='COMPLETATA'.
     */
    [[nodiscard]] int       getAllenamentiCompletati() const noexcept { return allenamentiCompletati_; }

    /**
     * @brief Durata totale degli allenamenti in secondi fino alla data del record.
     *        Alimentato dal DAO tramite SUM(durata_sec) su sessioni WHERE stato='COMPLETATA'.
     */
    [[nodiscard]] long long getDurataTotaleSec() const noexcept { return durataTotaleSec_; }

    // ── Setter limitati (solo DAO e campi non-immutabili) ─────────────────

    /** @brief Impostato dal DAO dopo INSERT per aggiornare l'id restituito da SQLite. */
    void setId(int id) noexcept { id_ = id; }

    /**
     * @brief Aggiorna il BMI dopo che il trigger DB lo ha calcolato.
     *        Il DAO chiama questo metodo dopo il re-fetch del record inserito.
     */
    void setBmi(double bmi);

    /**
     * @brief Aggiunge le note libere del Cliente (campo opzionale nel form UI).
     */
    void setNote(std::string_view note);

    /**
     * @brief Imposta la massa grassa % (inserita facoltativamente dal Cliente).
     * @throws std::invalid_argument se massaGrassaPct < 0 o > 100
     */
    void setMassaGrassaPct(double massaGrassaPct);

    /**
     * @brief Imposta la massa magra in kg.
     * @throws std::invalid_argument se massaMagraKg <= 0 o > pesoKg_
     */
    void setMassaMagraKg(double massaMagraKg);

    // ── Logica di dominio: BMI ────────────────────────────────────────────

    /**
     * @brief Classifica il BMI secondo i cut-off OMS.
     *
     * Restituisce ClasseBmi::NON_DISPONIBILE se bmi_ == std::nullopt.
     * Usato dalla View per colorare il badge BMI (verde/giallo/rosso)
     * e dal Controller per eventuali avvisi sanitari.
     */
    [[nodiscard]] ClasseBmi getClassificazioneBmi() const noexcept;

    /**
     * @brief Converte la classificazione BMI in stringa leggibile.
     * @return "Sottopeso" | "Normopeso" | "Sovrappeso" | "Obeso" | "N/D"
     */
    [[nodiscard]] std::string classificazioneBmiToString() const;

    /**
     * @brief Calcola il BMI localmente senza dipendere dal trigger DB.
     *
     * Utile per:
     *   - Preview in tempo reale nel form UI (prima del salvataggio).
     *   - Test unitari in assenza di un DB reale.
     *   - Verifica di coerenza tra valore DB e valore calcolato.
     *
     * Formula WHO: BMI = peso_kg / (altezza_m)²
     *
     * @param altezzaCm Altezza in centimetri (dal profilo_cliente)
     * @return BMI calcolato, arrotondato a 2 decimali
     * @throws std::invalid_argument se altezzaCm <= 0
     */
    [[nodiscard]] static double calcolaBmiLocale(double pesoKg, double altezzaCm);

    // ── Logica di dominio: statistiche allenamento ────────────────────────

    /**
     * @brief Converte la durata totale in ore e minuti.
     *
     * Utile per la View: "Hai allenato per 12h 35min totali".
     *
     * @param[out] ore     Numero di ore intere
     * @param[out] minuti  Minuti residui (0-59)
     */
    void getDurataTotaleFormattata(int& ore, int& minuti) const noexcept;

    /**
     * @brief Calcola la durata media per sessione in secondi.
     * @return 0 se allenamentiCompletati_ == 0 (evita divisione per zero)
     */
    [[nodiscard]] long long getDurataMediaSessioneSec() const noexcept;

    // ── Confronto tra record ──────────────────────────────────────────────

    /**
     * @brief Calcola il delta biometrico rispetto a un record precedente.
     *
     * Usato dal Service per costruire le frecce di tendenza nella
     * dashboard progressi (↑↓ peso, ↑↓ BMI, ecc.).
     *
     * @param precedente  Il ProgressRecord più vecchio da confrontare
     * @return ProgressDelta  Value object con le variazioni calcolate
     */
    [[nodiscard]] ProgressDelta calcolaDelta(const ProgressRecord& precedente) const noexcept;

    /**
     * @brief Ordina cronologicamente: record più vecchio < record più recente.
     *        Utile per std::sort su vettori di ProgressRecord nel Service.
     */
    bool operator<(const ProgressRecord& other) const noexcept {
        return dataMisura_ < other.dataMisura_;
    }

    // ── Entity equality ───────────────────────────────────────────────────

    bool operator==(const ProgressRecord& other) const noexcept { return id_ == other.id_; }
    bool operator!=(const ProgressRecord& other) const noexcept { return !(*this == other); }

private:
    // ── Campi persistiti nel DB (tabella progressi) ───────────────────────

    int                   id_;               ///< PK tabella progressi
    int                   idUtente_;         ///< FK → utenti.id (Cliente)
    DatePoint             dataMisura_;       ///< Data della misurazione
    double                pesoKg_;           ///< Peso in kg (NOT NULL nel DB)
    std::optional<double> bmi_;              ///< BMI (calcolato da trigger SQLite)
    std::optional<double> massaGrassaPct_;   ///< % massa grassa (nullable)
    std::optional<double> massaMagraKg_;     ///< Massa magra kg (nullable)
    std::string           note_;             ///< Note libere del Cliente

    // ── Dati aggregati da sessioni (calcolati dal DAO, non in progressi) ──

    int                   allenamentiCompletati_; ///< COUNT(sessioni) stato=COMPLETATA
    long long             durataTotaleSec_;       ///< SUM(durata_sec) sessioni completate

    // ── Helper privato di validazione ────────────────────────────────────

    /** @brief Validazioni comuni a tutti i costruttori. */
    void valida(double pesoKg, int allenamentiCompletati, long long durataSec) const;
};

} // namespace pforce
