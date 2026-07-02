// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : database/DatabaseManager.h
//  Ruolo    : Dichiarazione del layer DAO (Data Access Object) per SQLite.
//             Gestisce ciclo di vita della connessione, esecuzione query
//             parametrizzate, transazioni e mappatura degli errori in
//             eccezioni C++ tipizzate.
//
//  Architettura: MVC — Database Layer
//  Standard    : C++17
//  Dipendenza  : sqlite3.h (SQLite 3.x amalgamation)
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include <sqlite3.h>

#include "../utils/AppException.h"

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

// =============================================================================
// SEZIONE 1 — ECCEZIONI
//
// CORREZIONE: questo file definiva in origine una propria gerarchia di
// eccezioni (DatabaseException, DatabaseConnectionException,
// DatabaseQueryException, DatabaseConstraintException) con base
// std::runtime_error, completamente separata da quella centralizzata in
// utils/AppException.h (stesso nome di classe "DatabaseException", ma
// derivata da AppException). Questo causava un conflitto di ridefinizione
// non appena un Controller includeva entrambi gli header.
//
// AppException.h è la gerarchia autoritativa (documentata come "Single Point
// of Truth", ed è quella effettivamente usata — con questi stessi nomi di
// classe — da tutti i Controller e dal Piano di Test), quindi DatabaseManager
// ora riusa le sue classi invece di duplicarle. I nomi restano identici;
// cambia solo la radice comune (AppException invece di std::runtime_error),
// il che aggiunge gratuitamente detail()/userMessage()/context() già
// necessari ad alcuni Controller (es. FeedbackController::modificaFeedback
// chiama ex.detail() su una DatabaseConstraintException catturata).
//
// Nessuna funzionalità cambiata: stessa distinzione semantica tra errori di
// connessione, query e vincoli, solo unificata sotto un'unica radice.
// =============================================================================

namespace pforce {

// =============================================================================
// SEZIONE 2 — ALIAS DI TIPO
//
// Astrazioni leggibili per strutture dati usate nelle query.
// =============================================================================

/**
 * @brief Riga risultato query: mappa nome_colonna → valore stringa.
 *
 * SQLite restituisce tutto come testo; la conversione al tipo C++ corretto
 * è responsabilità del DAO o del Model che riceve la riga.
 * I valori NULL sono rappresentati come stringa vuota "".
 */
using Row = std::unordered_map<std::string, std::string>;

/**
 * @brief Risultato multi-riga di una SELECT.
 */
using ResultSet = std::vector<Row>;

/**
 * @brief Callback invocata per ogni riga durante una query iterativa.
 *
 * Utile per elaborare dataset grandi senza materializzare l'intero ResultSet
 * in memoria. La callback riceve la riga corrente e può restituire false
 * per interrompere anticipatamente l'iterazione.
 *
 * @param row  Riga corrente.
 * @return true per continuare, false per fermarsi.
 */
using RowCallback = std::function<bool(const Row&)>;

// =============================================================================
// SEZIONE 3 — CLASSE DatabaseManager
//
// Singleton che wrappa una singola connessione sqlite3*.
// Implementa il pattern RAII: la connessione è aperta nel costruttore
// e chiusa nel distruttore, garantendo nessuna risorsa orfana.
//
// Thread safety: NON thread-safe per design (progetto desktop mono-utente).
// Per v2.0 client-server usare un pool di connessioni.
// =============================================================================

class DatabaseManager {
public:
    // =========================================================================
    // Costruttore / Distruttore
    // =========================================================================

    /**
     * @brief Apre la connessione SQLite e applica i PRAGMA obbligatori.
     *
     * Applica nell'ordine:
     *   PRAGMA foreign_keys = ON
     *   PRAGMA journal_mode = WAL
     *   PRAGMA synchronous  = NORMAL
     *   PRAGMA cache_size   = -8000  (8 MB)
     *   PRAGMA temp_store   = MEMORY
     *
     * Esegue lo script di schema (pforce_schema_v2.sql) se le tabelle
     * non esistono ancora (prima esecuzione).
     *
     * @param dbPath   Percorso al file .sqlite (es. "data/pforce.sqlite").
     * @param schemaPath  Percorso allo script SQL di schema da eseguire.
     *
     * @throws DatabaseConnectionException  Se l'apertura fallisce.
     * @throws DatabaseQueryException       Se i PRAGMA o lo schema falliscono.
     */
    explicit DatabaseManager(const std::string& dbPath,
                             const std::string& schemaPath = "database/pforce_schema_v2.sql");

    /**
     * @brief Chiude la connessione SQLite.
     *
     * Finalizza tutti gli statement pendenti e chiude sqlite3*.
     * Eventuali errori di chiusura sono loggati ma non rilanciano eccezioni
     * (convenzione C++ per i distruttori).
     */
    ~DatabaseManager();

    // =========================================================================
    // Non copiabile — singola connessione per istanza
    // =========================================================================
    DatabaseManager(const DatabaseManager&)            = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    // =========================================================================
    // Spostabile
    // =========================================================================
    DatabaseManager(DatabaseManager&&) noexcept;
    DatabaseManager& operator=(DatabaseManager&&) noexcept;

    // =========================================================================
    // SEZIONE 3.1 — Stato connessione
    // =========================================================================

    /**
     * @brief Verifica che la connessione sia aperta e funzionante.
     * @return true se sqlite3* è valido e risponde a una query di test.
     */
    [[nodiscard]] bool isOpen() const noexcept;

    /**
     * @brief Restituisce il percorso del file database corrente.
     */
    [[nodiscard]] const std::string& databasePath() const noexcept;

    // =========================================================================
    // SEZIONE 3.2 — Esecuzione query SELECT
    // =========================================================================

    /**
     * @brief Esegue una SELECT parametrizzata e restituisce tutte le righe.
     *
     * Uso tipico nel DAO:
     * @code
     *   auto rows = db.query(
     *       "SELECT id, nome FROM utenti WHERE ruolo = ? AND attivo = 1",
     *       {"cliente"}
     *   );
     * @endcode
     *
     * @param sql     Query SQL con placeholder '?'.
     * @param params  Valori da bindare in ordine (supporta NULL come "").
     * @return ResultSet  Vettore di righe; vuoto se zero risultati.
     *
     * @throws DatabaseQueryException     Se prepare o step falliscono.
     * @throws DatabaseConstraintException  Se un trigger RAISE si attiva.
     */
    [[nodiscard]] ResultSet query(const std::string&              sql,
                                  const std::vector<std::string>& params = {}) const;

    /**
     * @brief Esegue una SELECT e itera riga per riga tramite callback.
     *
     * Preferibile a query() per dataset potenzialmente grandi (es. storico
     * sessioni completo) dove materializzare tutto in memoria è costoso.
     *
     * @param sql       Query SQL con placeholder '?'.
     * @param params    Valori da bindare.
     * @param callback  Funzione invocata per ogni riga. Ritorna false per stop.
     *
     * @throws DatabaseQueryException  Se prepare o step falliscono.
     */
    void queryWithCallback(const std::string&              sql,
                           const std::vector<std::string>& params,
                           const RowCallback&              callback) const;

    /**
     * @brief Esegue una SELECT e restituisce la prima riga (o riga vuota).
     *
     * Convenienza per query che restituiscono al massimo 1 riga:
     * lookup per email, getById, ecc.
     *
     * @return Prima riga se esiste, Row vuota altrimenti.
     *         Controllare con row.empty() prima di accedere ai valori.
     */
    [[nodiscard]] Row queryOne(const std::string&              sql,
                               const std::vector<std::string>& params = {}) const;

    // =========================================================================
    // SEZIONE 3.3 — Esecuzione query DML (INSERT / UPDATE / DELETE)
    // =========================================================================

    /**
     * @brief Esegue un'istruzione DML parametrizzata.
     *
     * @param sql     Istruzione SQL con placeholder '?'.
     * @param params  Valori da bindare in ordine.
     * @return Numero di righe effettivamente modificate (sqlite3_changes).
     *
     * @throws DatabaseQueryException       Se prepare o step falliscono.
     * @throws DatabaseConstraintException  Se un vincolo o trigger RAISE si attiva.
     */
    int execute(const std::string&              sql,
                const std::vector<std::string>& params = {});

    /**
     * @brief Esegue un INSERT e restituisce il rowid dell'ultima riga inserita.
     *
     * Combina execute() con sqlite3_last_insert_rowid().
     *
     * @return ID della riga inserita (> 0 se successo).
     *
     * @throws DatabaseQueryException       Se l'INSERT fallisce.
     * @throws DatabaseConstraintException  Se viola un vincolo UNIQUE/FK/CHECK.
     */
    [[nodiscard]] int64_t insert(const std::string&              sql,
                                  const std::vector<std::string>& params = {});

    // =========================================================================
    // SEZIONE 3.4 — Transazioni
    // =========================================================================

    /**
     * @brief Apre una transazione (BEGIN).
     *
     * Le operazioni successive fanno parte della transazione fino a
     * commitTransaction() o rollbackTransaction().
     *
     * @throws DatabaseQueryException  Se BEGIN fallisce.
     */
    void beginTransaction();

    /**
     * @brief Conferma la transazione corrente (COMMIT).
     *
     * @throws DatabaseQueryException  Se COMMIT fallisce.
     */
    void commitTransaction();

    /**
     * @brief Annulla la transazione corrente (ROLLBACK).
     *
     * Non rilancia eccezioni: chiamato tipicamente in un catch block.
     */
    void rollbackTransaction() noexcept;

    /**
     * @brief Esegue un callable in una transazione con rollback automatico.
     *
     * Pattern RAII per le transazioni: garantisce che in caso di eccezione
     * venga eseguito ROLLBACK senza codice boilerplate nel chiamante.
     *
     * @code
     *   db.withTransaction([&]() {
     *       db.execute("INSERT INTO utenti ...", {...});
     *       db.execute("INSERT INTO profili_cliente ...", {...});
     *   });
     * @endcode
     *
     * @param operation  Funzione da eseguire atomicamente.
     *
     * @throws  Qualunque eccezione lanciata da operation (dopo il rollback).
     */
    void withTransaction(const std::function<void()>& operation);

    // =========================================================================
    // SEZIONE 3.5 — Utilità
    // =========================================================================

    /**
     * @brief Restituisce il numero di righe che corrispondono a una query COUNT.
     *
     * Shortcut per: SELECT COUNT(*) FROM ... WHERE ...
     *
     * @param sql     Query COUNT con placeholder '?'.
     * @param params  Parametri bind.
     * @return Conteggio (0 se nessuna riga).
     */
    [[nodiscard]] int64_t count(const std::string&              sql,
                                 const std::vector<std::string>& params = {}) const;

    /**
     * @brief Verifica se esiste almeno una riga che soddisfa la condizione.
     *
     * Più efficiente di count() > 0 perché SQLite ottimizza EXISTS.
     *
     * @param sql     Query SELECT con placeholder '?' (il contenuto non conta).
     * @param params  Parametri bind.
     * @return true se la query restituisce almeno 1 riga.
     */
    [[nodiscard]] bool exists(const std::string&              sql,
                               const std::vector<std::string>& params = {}) const;

    /**
     * @brief Esegue un blocco SQL grezzo (multi-statement, no binding).
     *
     * Usato internamente per caricare lo script schema/seed.
     * NON usare per query con input utente (SQL Injection).
     *
     * @param sql  Testo SQL con uno o più statement separati da ';'.
     *
     * @throws DatabaseQueryException  Se un qualsiasi statement fallisce.
     */
    void executeScript(const std::string& sql);

    /**
     * @brief Restituisce il puntatore raw sqlite3* per usi avanzati.
     *
     * Usato in unit test o per chiamate SQLite non wrappate.
     * Il chiamante NON deve chiudere il puntatore.
     */
    [[nodiscard]] sqlite3* rawHandle() const noexcept;

private:
    // =========================================================================
    // SEZIONE 3.6 — Metodi privati di supporto
    // =========================================================================

    /**
     * @brief Applica i PRAGMA di configurazione obbligatori dopo l'apertura.
     * @throws DatabaseQueryException  Se un PRAGMA fallisce.
     */
    void applyPragmas();

    /**
     * @brief Carica ed esegue lo script SQL di schema dalla path specificata.
     * @throws DatabaseQueryException        Se lettura o esecuzione falliscono.
     * @throws DatabaseConnectionException   Se il file non esiste.
     */
    void loadSchema(const std::string& schemaPath);

    /**
     * @brief Prepara uno statement SQLite parametrizzato.
     *
     * Wrappa sqlite3_prepare_v2() con gestione errori e restituisce
     * un unique_ptr con custom deleter (sqlite3_finalize).
     *
     * @param sql  Query SQL con placeholder '?'.
     * @return unique_ptr allo statement pronto per il bind.
     *
     * @throws DatabaseQueryException  Se prepare fallisce.
     */
    [[nodiscard]] std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>
    prepareStatement(const std::string& sql) const;

    /**
     * @brief Binda i parametri stringa allo statement.
     *
     * I valori vengono passati come SQLITE_TRANSIENT (SQLite ne fa una copia).
     * Una stringa vuota "" è interpretata come NULL SQL se il parametro
     * corrisponde a una colonna nullable (convenzione interna P-Force).
     *
     * @param stmt    Statement già preparato.
     * @param params  Vettore di valori in ordine.
     *
     * @throws DatabaseQueryException  Se un bind fallisce.
     */
    void bindParameters(sqlite3_stmt*                    stmt,
                        const std::vector<std::string>& params) const;

    /**
     * @brief Mappa una riga corrente dello statement in un oggetto Row.
     *
     * Itera sulle colonne dell'output e crea la mappa nome→valore.
     * I NULL SQLite diventano stringa vuota "".
     *
     * @param stmt  Statement posizionato su una riga valida.
     * @return Row  Mappa colonne → valori.
     */
    [[nodiscard]] Row extractRow(sqlite3_stmt* stmt) const;

    /**
     * @brief Analizza il messaggio di errore SQLite e rilancia l'eccezione
     *        più specifica (DatabaseConstraintException se trigger RAISE,
     *        DatabaseQueryException altrimenti).
     *
     * I trigger BEFORE usano RAISE(ABORT, 'CODICE'): il CODICE è
     * recuperabile da sqlite3_errmsg() e diventa il triggerCode
     * dell'eccezione.
     *
     * @param rc       Codice di ritorno SQLite.
     * @param context  Descrizione del contesto (es. "INSERT utenti").
     *
     * @throws DatabaseConstraintException  Per SQLITE_CONSTRAINT.
     * @throws DatabaseQueryException       Per altri errori.
     */
    [[noreturn]] void throwMappedException(int rc, const std::string& context) const;

    // =========================================================================
    // SEZIONE 3.7 — Attributi privati
    // =========================================================================

    sqlite3*    m_db;        ///< Handle connessione SQLite (nullptr se chiusa).
    std::string m_dbPath;    ///< Percorso file database.
    bool        m_inTransaction{ false }; ///< true se BEGIN aperto.
};

} // namespace pforce
