// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : database/DatabaseManager.cpp
//  Ruolo    : Implementazione del layer DAO (Data Access Object) per SQLite.
//             Gestisce apertura/chiusura connessione, esecuzione query
//             parametrizzate, transazioni ACID e mappatura errori in
//             eccezioni C++ tipizzate.
//
//  Architettura : MVC — Database Layer
//  Standard     : C++17
//  Dipendenza   : sqlite3.h, DatabaseManager.h, Logger.h
//
//  Note implementative:
//    — Ogni metodo pubblico è atomic rispetto alla connessione: nessun
//      metodo lascia lo statement pendente in caso di eccezione.
//    — I trigger BEFORE con RAISE(ABORT,'CODICE') producono un errore
//      SQLITE_ERROR (non SQLITE_CONSTRAINT); throwMappedException() legge
//      sqlite3_errmsg() per estrarre il codice e costruire
//      DatabaseConstraintException con triggerCode valorizzato.
//    — La convenzione "stringa vuota = NULL SQL" in bindParameters() è
//      intenzionale: semplifica il DAO evitando overload separati per
//      valori nullable.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "DatabaseManager.h"
#include "../utils/Logger.h"

#include <cassert>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace pforce {

// =============================================================================
// COSTANTI INTERNE
// =============================================================================

namespace {

/// Contesto usato nelle chiamate Logger da questo file.
constexpr std::string_view CTX = "DatabaseManager";

/// PRAGMA applicati a ogni connessione nell'ordine richiesto dallo schema.
constexpr const char* PRAGMAS =
    "PRAGMA foreign_keys  = ON;"
    "PRAGMA journal_mode  = WAL;"
    "PRAGMA synchronous   = NORMAL;"
    "PRAGMA cache_size    = -8000;"
    "PRAGMA temp_store    = MEMORY;";

/// Prefissi usati dai trigger RAISE(ABORT,'CODICE') per distinguere
/// gli errori di business dagli errori SQL generici.
/// Se sqlite3_errmsg() contiene uno di questi token, l'eccezione è
/// DatabaseConstraintException anziché DatabaseQueryException.
constexpr const char* TRIGGER_PREFIXES[] = {
    "EMAIL_",
    "ASSEGNAZIONE_",
    "PROGRESSI_",
    "PROGRAMMA_",
    "PIANO_",
    "SESSIONE_",
    "FEEDBACK_",
    "CONSIGLIO_",
    "CAMBIO_RUOLO_",
    "ASSEGN_",
};

/**
 * @brief Verifica se il messaggio di errore SQLite proviene da un trigger RAISE.
 *
 * I trigger P-Force usano codici maiuscoli con underscore (es. EMAIL_GIA_REGISTRATA).
 * Confrontando il prefisso del messaggio con la lista TRIGGER_PREFIXES possiamo
 * distinguere un trigger RAISE da un normale errore SQL.
 *
 * @param errMsg  Stringa restituita da sqlite3_errmsg().
 * @return true se il messaggio corrisponde a un trigger P-Force.
 */
bool isTriggerError(const std::string& errMsg) {
    for (const char* prefix : TRIGGER_PREFIXES) {
        if (errMsg.rfind(prefix, 0) == 0) {   // starts_with (C++17 compat)
            return true;
        }
    }
    return false;
}

} // namespace anonimo


// =============================================================================
// SEZIONE 1 — COSTRUTTORE / DISTRUTTORE
// =============================================================================

DatabaseManager::DatabaseManager(const std::string& dbPath,
                                 const std::string& schemaPath)
    : m_db(nullptr), m_dbPath(dbPath)
{
    // -------------------------------------------------------------------------
    // 1a. Apertura connessione SQLite
    // -------------------------------------------------------------------------
    const int rc = sqlite3_open(m_dbPath.c_str(), &m_db);

    if (rc != SQLITE_OK) {
        // sqlite3_open può allocare il handle anche in caso di errore:
        // va chiuso esplicitamente per evitare memory leak.
        const std::string errMsg = m_db ? sqlite3_errmsg(m_db) : "Impossibile allocare handle SQLite";
        if (m_db) { sqlite3_close(m_db); m_db = nullptr; }

        PFORCE_LOG_ERROR(CTX, "Apertura database fallita", errMsg);
        throw DatabaseConnectionException(
            "Impossibile aprire il database '" + m_dbPath + "': " + errMsg,
            std::string(CTX), rc);
    }

    PFORCE_LOG_INFO(CTX, "Database aperto", m_dbPath);

    // -------------------------------------------------------------------------
    // 1b. PRAGMA obbligatori (foreign keys, WAL, cache …)
    // -------------------------------------------------------------------------
    applyPragmas();

    // -------------------------------------------------------------------------
    // 1c. Schema — eseguito solo se le tabelle non esistono ancora
    //     (IF NOT EXISTS in ogni CREATE TABLE garantisce idempotenza)
    // -------------------------------------------------------------------------
    if (!schemaPath.empty()) {
        loadSchema(schemaPath);
    }
}

DatabaseManager::~DatabaseManager() {
    if (m_db) {
        // Rollback di eventuali transazioni aperte lasciate senza commit
        if (m_inTransaction) {
            PFORCE_LOG_WARNING(CTX, "Transazione aperta nel distruttore: eseguo ROLLBACK");
            sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        }

        const int rc = sqlite3_close(m_db);
        if (rc != SQLITE_OK) {
            // Il distruttore non può lanciare: solo log.
            PFORCE_LOG_ERROR(CTX, "Chiusura database fallita",
                             sqlite3_errmsg(m_db));
        } else {
            PFORCE_LOG_INFO(CTX, "Database chiuso", m_dbPath);
        }
        m_db = nullptr;
    }
}

// =============================================================================
// SEZIONE 2 — MOVE SEMANTICS
// =============================================================================

DatabaseManager::DatabaseManager(DatabaseManager&& other) noexcept
    : m_db(other.m_db),
      m_dbPath(std::move(other.m_dbPath)),
      m_inTransaction(other.m_inTransaction)
{
    other.m_db            = nullptr;
    other.m_inTransaction = false;
}

DatabaseManager& DatabaseManager::operator=(DatabaseManager&& other) noexcept {
    if (this != &other) {
        // Chiudi la connessione corrente prima di sovrascrivere
        if (m_db) {
            if (m_inTransaction) {
                sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
            }
            sqlite3_close(m_db);
        }
        m_db            = other.m_db;
        m_dbPath        = std::move(other.m_dbPath);
        m_inTransaction = other.m_inTransaction;

        other.m_db            = nullptr;
        other.m_inTransaction = false;
    }
    return *this;
}

// =============================================================================
// SEZIONE 3 — STATO CONNESSIONE
// =============================================================================

bool DatabaseManager::isOpen() const noexcept {
    if (!m_db) return false;
    // Testa la connessione con una query banale
    const int rc = sqlite3_exec(m_db, "SELECT 1;", nullptr, nullptr, nullptr);
    return rc == SQLITE_OK;
}

const std::string& DatabaseManager::databasePath() const noexcept {
    return m_dbPath;
}

sqlite3* DatabaseManager::rawHandle() const noexcept {
    return m_db;
}

// =============================================================================
// SEZIONE 4 — QUERY SELECT
// =============================================================================

ResultSet DatabaseManager::query(const std::string&              sql,
                                  const std::vector<std::string>& params) const
{
    auto stmt = prepareStatement(sql);
    bindParameters(stmt.get(), params);

    ResultSet results;
    int rc = SQLITE_OK;

    while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
        results.push_back(extractRow(stmt.get()));
    }

    if (rc != SQLITE_DONE) {
        throwMappedException(rc, "query: " + sql);
    }

    return results;
}

void DatabaseManager::queryWithCallback(const std::string&              sql,
                                        const std::vector<std::string>& params,
                                        const RowCallback&              callback) const
{
    auto stmt = prepareStatement(sql);
    bindParameters(stmt.get(), params);

    int rc = SQLITE_OK;

    while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
        const Row row = extractRow(stmt.get());
        // Se la callback restituisce false, interrompiamo l'iterazione
        if (!callback(row)) break;
    }

    // SQLITE_DONE è lo stato normale di completamento
    // SQLITE_ROW può avvenire se la callback ha interrotto con false
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
        throwMappedException(rc, "queryWithCallback: " + sql);
    }
}

Row DatabaseManager::queryOne(const std::string&              sql,
                               const std::vector<std::string>& params) const
{
    auto stmt = prepareStatement(sql);
    bindParameters(stmt.get(), params);

    const int rc = sqlite3_step(stmt.get());

    if (rc == SQLITE_ROW) {
        return extractRow(stmt.get());
    }

    if (rc != SQLITE_DONE) {
        throwMappedException(rc, "queryOne: " + sql);
    }

    // Nessuna riga trovata: restituisce Row vuota
    // Il chiamante controlla con row.empty()
    return {};
}

// =============================================================================
// SEZIONE 5 — QUERY DML (INSERT / UPDATE / DELETE)
// =============================================================================

int DatabaseManager::execute(const std::string&              sql,
                              const std::vector<std::string>& params)
{
    auto stmt = prepareStatement(sql);
    bindParameters(stmt.get(), params);

    const int rc = sqlite3_step(stmt.get());

    if (rc != SQLITE_DONE) {
        throwMappedException(rc, "execute: " + sql);
    }

    return sqlite3_changes(m_db);
}

int64_t DatabaseManager::insert(const std::string&              sql,
                                 const std::vector<std::string>& params)
{
    // execute() lancia in caso di errore; se ritorna normalmente l'INSERT
    // è avvenuto e possiamo leggere il rowid.
    execute(sql, params);
    return static_cast<int64_t>(sqlite3_last_insert_rowid(m_db));
}

// =============================================================================
// SEZIONE 6 — TRANSAZIONI
// =============================================================================

void DatabaseManager::beginTransaction() {
    if (m_inTransaction) {
        PFORCE_LOG_WARNING(CTX, "beginTransaction chiamato con transazione già aperta");
        return;
    }

    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, "BEGIN;", nullptr, nullptr, &errMsg);

    if (rc != SQLITE_OK) {
        const std::string msg = errMsg ? errMsg : "Errore BEGIN";
        sqlite3_free(errMsg);
        throw DatabaseQueryException("Errore durante l'elaborazione dei dati.",
                                "BEGIN fallito: " + msg, std::string(CTX), rc);
    }

    m_inTransaction = true;
    PFORCE_LOG_INFO(CTX, "Transazione aperta (BEGIN)");
}

void DatabaseManager::commitTransaction() {
    if (!m_inTransaction) {
        PFORCE_LOG_WARNING(CTX, "commitTransaction chiamato senza transazione aperta");
        return;
    }

    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, &errMsg);

    if (rc != SQLITE_OK) {
        const std::string msg = errMsg ? errMsg : "Errore COMMIT";
        sqlite3_free(errMsg);
        // Tentiamo il rollback prima di lanciare
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        m_inTransaction = false;
        throw DatabaseQueryException("Errore durante l'elaborazione dei dati.",
                                "COMMIT fallito (rollback eseguito): " + msg,
                                std::string(CTX), rc);
    }

    m_inTransaction = false;
    PFORCE_LOG_INFO(CTX, "Transazione confermata (COMMIT)");
}

void DatabaseManager::rollbackTransaction() noexcept {
    if (!m_inTransaction) return;

    sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
    m_inTransaction = false;
    PFORCE_LOG_WARNING(CTX, "Transazione annullata (ROLLBACK)");
}

void DatabaseManager::withTransaction(const std::function<void()>& operation) {
    beginTransaction();
    try {
        operation();
        commitTransaction();
    } catch (...) {
        // Rollback garantito prima di rilanciare qualsiasi eccezione
        rollbackTransaction();
        throw;
    }
}

// =============================================================================
// SEZIONE 7 — UTILITÀ
// =============================================================================

int64_t DatabaseManager::count(const std::string&              sql,
                                const std::vector<std::string>& params) const
{
    const Row row = queryOne(sql, params);
    if (row.empty()) return 0;

    // La colonna COUNT(*) può chiamarsi in vari modi; prendiamo il primo valore
    if (!row.empty()) {
        try {
            return static_cast<int64_t>(std::stoll(row.begin()->second));
        } catch (const std::exception&) {
            return 0;
        }
    }
    return 0;
}

bool DatabaseManager::exists(const std::string&              sql,
                              const std::vector<std::string>& params) const
{
    auto stmt = prepareStatement(sql);
    bindParameters(stmt.get(), params);

    const int rc = sqlite3_step(stmt.get());
    // SQLITE_ROW = almeno una riga trovata
    return rc == SQLITE_ROW;
}

void DatabaseManager::executeScript(const std::string& sql) {
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, sql.c_str(), nullptr, nullptr, &errMsg);

    if (rc != SQLITE_OK) {
        const std::string msg = errMsg ? errMsg : "Errore script SQL";
        sqlite3_free(errMsg);
        PFORCE_LOG_ERROR(CTX, "executeScript fallito", msg);
        throw DatabaseQueryException("Errore durante l'elaborazione dei dati.",
                                "Errore esecuzione script SQL: " + msg,
                                std::string(CTX), rc);
    }
}

// =============================================================================
// SEZIONE 8 — METODI PRIVATI
// =============================================================================

// -----------------------------------------------------------------------------
// 8a. applyPragmas
// -----------------------------------------------------------------------------
void DatabaseManager::applyPragmas() {
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, PRAGMAS, nullptr, nullptr, &errMsg);

    if (rc != SQLITE_OK) {
        const std::string msg = errMsg ? errMsg : "Errore PRAGMA";
        sqlite3_free(errMsg);
        PFORCE_LOG_ERROR(CTX, "Applicazione PRAGMA fallita", msg);
        throw DatabaseQueryException("Errore durante l'elaborazione dei dati.",
                                "PRAGMA falliti: " + msg, std::string(CTX), rc);
    }

    PFORCE_LOG_INFO(CTX, "PRAGMA applicati (foreign_keys, WAL, cache)");
}

// -----------------------------------------------------------------------------
// 8b. loadSchema
// -----------------------------------------------------------------------------
void DatabaseManager::loadSchema(const std::string& schemaPath) {
    // Lettura del file SQL dallo disco
    std::ifstream file(schemaPath);
    if (!file.is_open()) {
        const std::string msg = "File schema non trovato: " + schemaPath;
        PFORCE_LOG_ERROR(CTX, "loadSchema", msg);
        throw DatabaseConnectionException(msg, std::string(CTX));
    }

    std::ostringstream ss;
    ss << file.rdbuf();
    const std::string schemaSql = ss.str();

    if (schemaSql.empty()) {
        PFORCE_LOG_WARNING(CTX, "File schema vuoto", schemaPath);
        return;
    }

    executeScript(schemaSql);
    PFORCE_LOG_INFO(CTX, "Schema caricato", schemaPath);
}

// -----------------------------------------------------------------------------
// 8c. prepareStatement
// -----------------------------------------------------------------------------
std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>
DatabaseManager::prepareStatement(const std::string& sql) const
{
    sqlite3_stmt* rawStmt = nullptr;
    const int rc = sqlite3_prepare_v2(
        m_db,
        sql.c_str(),
        static_cast<int>(sql.size()),
        &rawStmt,
        nullptr
    );

    // Wrapping immediato nel unique_ptr: garantisce sqlite3_finalize
    // anche se lanciamo eccezione subito dopo.
    auto stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>(
        rawStmt, &sqlite3_finalize
    );

    if (rc != SQLITE_OK) {
        const std::string errMsg = sqlite3_errmsg(m_db);
        PFORCE_LOG_ERROR(CTX, "Prepare fallito", sql + " — " + errMsg);
        throw DatabaseQueryException("Errore durante l'elaborazione dei dati.",
                                "sqlite3_prepare_v2 fallito: " + errMsg + "\nSQL: " + sql,
                                std::string(CTX), rc);
    }

    return stmt;
}

// -----------------------------------------------------------------------------
// 8d. bindParameters
// -----------------------------------------------------------------------------
void DatabaseManager::bindParameters(sqlite3_stmt*                    stmt,
                                      const std::vector<std::string>& params) const
{
    for (int i = 0; i < static_cast<int>(params.size()); ++i) {
        const std::string& value = params[static_cast<size_t>(i)];
        const int          idx   = i + 1; // SQLite usa indici 1-based

        int rc = SQLITE_OK;

        if (value.empty()) {
            // Convenzione P-Force: stringa vuota → NULL SQL
            // Permette di bindare valori nullable senza overload separati
            rc = sqlite3_bind_null(stmt, idx);
        } else {
            // SQLITE_TRANSIENT: SQLite copia il valore internamente;
            // sicuro anche se il vettore params viene deallocato prima
            // che lo statement venga eseguito.
            rc = sqlite3_bind_text(
                stmt, idx,
                value.c_str(),
                static_cast<int>(value.size()),
                SQLITE_TRANSIENT
            );
        }

        if (rc != SQLITE_OK) {
            const std::string errMsg = sqlite3_errmsg(m_db);
            PFORCE_LOG_ERROR(CTX, "Bind parametro fallito",
                             "indice=" + std::to_string(idx) + " — " + errMsg);
            throw DatabaseQueryException("Errore durante l'elaborazione dei dati.",
                                    "sqlite3_bind fallito al parametro " + std::to_string(idx) +
                                    ": " + errMsg, std::string(CTX), rc);
        }
    }
}

// -----------------------------------------------------------------------------
// 8e. extractRow
// -----------------------------------------------------------------------------
Row DatabaseManager::extractRow(sqlite3_stmt* stmt) const {
    Row row;
    const int colCount = sqlite3_column_count(stmt);

    for (int i = 0; i < colCount; ++i) {
        // Nome colonna (include alias AS se presente nella query)
        const char* colName = sqlite3_column_name(stmt, i);
        std::string key     = colName ? colName : ("col" + std::to_string(i));

        // Valore: NULL SQLite diventa stringa vuota per convenzione
        const unsigned char* raw = sqlite3_column_text(stmt, i);
        std::string          val = raw ? reinterpret_cast<const char*>(raw) : "";

        row.emplace(std::move(key), std::move(val));
    }

    return row;
}

// -----------------------------------------------------------------------------
// 8f. throwMappedException
// -----------------------------------------------------------------------------
[[noreturn]] void DatabaseManager::throwMappedException(int                rc,
                                                         const std::string& context) const
{
    // Leggiamo il messaggio di errore dal database PRIMA di qualsiasi altra
    // operazione che potrebbe sovrascriverlo.
    const std::string errMsg = m_db ? sqlite3_errmsg(m_db) : "Handle database nullo";

    PFORCE_LOG_ERROR(CTX, "Errore SQLite in: " + context, errMsg);

    // -------------------------------------------------------------------------
    // CORREZIONE (trovata da test automatico BE-03): l'ordine originale
    // controllava "rc == SQLITE_CONSTRAINT" PRIMA di "rc == SQLITE_ERROR &&
    // isTriggerError(...)", assumendo che RAISE(ABORT,'CODICE') producesse
    // sempre SQLITE_ERROR. Verificato empiricamente (SQLite 3.45) che un
    // BEFORE trigger con RAISE(ABORT,'CODICE') produce invece
    // SQLITE_CONSTRAINT (codice esteso SQLITE_CONSTRAINT_TRIGGER=1811,
    // riportato come SQLITE_CONSTRAINT=19 senza extended result codes
    // abilitati). Il vecchio Caso 1 catturava quindi SEMPRE anche gli
    // errori dei trigger P-Force, lasciando triggerCode() sempre vuoto:
    // il ramo "Caso 2" sottostante era codice morto per RAISE(ABORT,...).
    //
    // Fix: il controllo sul messaggio (isTriggerError) va fatto per primo,
    // indipendentemente dal codice rc — è il messaggio, non il codice
    // numerico, a distinguere in modo affidabile un trigger P-Force da un
    // vincolo SQLite standard (UNIQUE/FK/CHECK).
    // -------------------------------------------------------------------------

    // -------------------------------------------------------------------------
    // Caso 1 — Trigger RAISE(ABORT, 'CODICE')
    //
    // Il messaggio d'errore coincide esattamente col codice passato a
    // RAISE(ABORT,'CODICE') nei trigger P-Force. Lo riconosciamo dal
    // prefisso (TRIGGER_PREFIXES), indipendentemente dal codice rc.
    // -------------------------------------------------------------------------
    if (isTriggerError(errMsg)) {
        throw DatabaseConstraintException(
            "Regola di business violata [" + context + "]: " + errMsg,
            errMsg,             // triggerCode = il codice stringa del trigger
            errMsg,             // detail
            std::string(CTX),   // context (componente mittente)
            rc
        );
    }

    // -------------------------------------------------------------------------
    // Caso 2 — Violazione di vincolo esplicita standard (UNIQUE, FK, CHECK)
    // -------------------------------------------------------------------------
    if (rc == SQLITE_CONSTRAINT) {
        throw DatabaseConstraintException(
            "Vincolo DB violato [" + context + "]: " + errMsg,
            "",                 // nessun triggerCode per vincoli standard
            errMsg,             // detail
            std::string(CTX),   // context (componente mittente)
            rc
        );
    }

    // -------------------------------------------------------------------------
    // Caso 3 — Errore tecnico generico (SQL malformato, step fallito, ecc.)
    // -------------------------------------------------------------------------
    throw DatabaseQueryException(
        "Errore durante l'elaborazione dei dati.",
        "Errore SQLite [" + context + "] (codice " + std::to_string(rc) + "): " + errMsg,
        std::string(CTX),
        rc
    );
}

} // namespace pforce
