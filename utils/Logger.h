// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/Logger.h
//  Ruolo    : Dichiarazione del sistema di logging centralizzato.
//             Scrive messaggi categorizzati (INFO / WARNING / ERROR) su file
//             con timestamp ISO 8601, livello e contesto opzionale.
//             Implementa il pattern Singleton thread-safe con inizializzazione
//             lazy garantita da C++11 (magic static).
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//  Dipendenze   : <fstream>, <mutex>, <string>, <string_view>
//
//  Uso rapido:
//    Logger::instance().init("logs/pforce.log");
//    Logger::instance().info("AuthService", "Login riuscito per mario@test.it");
//    Logger::instance().error("DatabaseManager", "Connessione fallita", ex.what());
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include <fstream>
#include <mutex>
#include <string>
#include <string_view>

namespace pforce {

// =============================================================================
// ENUM LogLevel
//
// Livelli di severità in ordine crescente.
// Il filtro minLevel consente di silenziare i livelli inferiori
// (es. in produzione sopprimere INFO e lasciare solo WARNING/ERROR).
// =============================================================================

enum class LogLevel {
    Info    = 0,   ///< Informazioni operative normali (flussi attesi).
    Warning = 1,   ///< Condizioni anomale recuperabili (dati mancanti, retry).
    Error   = 2    ///< Errori che compromettono un'operazione (eccezioni, DB failure).
};

// =============================================================================
// CLASSE Logger
//
// Singleton con accesso globale tramite Logger::instance().
// Non istanziabile direttamente: costruttore e operatori di copia/move privati.
//
// Ogni riga di log ha il formato:
//   [2025-01-15 14:32:07]  [INFO ]  [AuthService]  Login riuscito per mario@test.it
//   [2025-01-15 14:32:08]  [ERROR]  [DatabaseManager]  Connessione fallita — detail: ...
//
// Thread safety: ogni scrittura è protetta da std::mutex.
// Il file viene aperto in modalità append (std::ios::app) per preservare
// i log delle sessioni precedenti.
// =============================================================================

class Logger {
public:
    // =========================================================================
    // Accesso Singleton
    // =========================================================================

    /**
     * @brief Restituisce l'istanza unica del Logger (magic static C++11).
     *
     * L'istanza è inizializzata al primo accesso e distrutta alla chiusura
     * del programma. La garanzia di thread-safety per magic static è fornita
     * dallo standard C++11 (§6.7).
     *
     * @return Riferimento all'istanza globale.
     */
    static Logger& instance();

    // =========================================================================
    // Non copiabile / non spostabile — invariante del Singleton
    // =========================================================================
    Logger(const Logger&)            = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&)                 = delete;
    Logger& operator=(Logger&&)      = delete;

    // =========================================================================
    // SEZIONE 1 — Inizializzazione
    // =========================================================================

    /**
     * @brief Apre (o crea) il file di log e imposta il livello minimo.
     *
     * Deve essere chiamato una sola volta all'avvio dell'applicazione,
     * prima di qualsiasi chiamata a info/warning/error.
     * Se il file non esiste viene creato; se esiste i nuovi messaggi
     * sono aggiunti in coda (append).
     *
     * Se init() non viene chiamato, i messaggi sono scritti solo su stderr.
     *
     * @param filePath   Percorso del file di log (es. "logs/pforce.log").
     *                   La directory deve esistere; il Logger non la crea.
     * @param minLevel   Livello minimo di severità da registrare.
     *                   Default: LogLevel::Info (registra tutto).
     *
     * @throws std::runtime_error  Se il file non può essere aperto.
     */
    void init(const std::string& filePath,
              LogLevel           minLevel = LogLevel::Info);

    /**
     * @brief Chiude il file di log e resetta lo stato.
     *
     * Chiamato automaticamente dal distruttore; può essere invocato
     * manualmente per forzare il flush e la chiusura anticipata.
     */
    void shutdown();

    // =========================================================================
    // SEZIONE 2 — Metodi di log per livello
    // =========================================================================

    /**
     * @brief Registra un messaggio di livello INFO.
     *
     * Usare per eventi operativi attesi: login riuscito, query completata,
     * sessione avviata, assegnazione effettuata.
     *
     * @param context  Classe o componente mittente (es. "AuthService").
     * @param message  Testo descrittivo dell'evento.
     * @param detail   Informazione aggiuntiva opzionale (es. ID utente, query).
     */
    void info(std::string_view context,
              std::string_view message,
              std::string_view detail = "") const;

    /**
     * @brief Registra un messaggio di livello WARNING.
     *
     * Usare per condizioni anomale ma recuperabili: tentativo di login fallito,
     * dato mancante non bloccante, operazione ritentata con successo.
     *
     * @param context  Classe o componente mittente.
     * @param message  Descrizione della condizione anomala.
     * @param detail   Dettaglio tecnico opzionale.
     */
    void warning(std::string_view context,
                 std::string_view message,
                 std::string_view detail = "") const;

    /**
     * @brief Registra un messaggio di livello ERROR.
     *
     * Usare per errori che interrompono un'operazione: eccezione non gestita,
     * connessione DB fallita, violazione di vincolo inattesa.
     * Gli errori sono sempre scritti su file anche se il livello minimo
     * è impostato a Warning.
     *
     * @param context  Classe o componente mittente.
     * @param message  Descrizione sintetica dell'errore.
     * @param detail   Dettaglio tecnico (es. what() dell'eccezione, SQL fallito).
     */
    void error(std::string_view context,
               std::string_view message,
               std::string_view detail = "") const;

    // =========================================================================
    // SEZIONE 3 — Configurazione runtime
    // =========================================================================

    /**
     * @brief Modifica il livello minimo di log a runtime.
     *
     * Permette di alzare la verbosità in modalità debug senza riavviare
     * l'applicazione.
     *
     * @param level  Nuovo livello minimo.
     */
    void setMinLevel(LogLevel level);

    /**
     * @brief Abilita o disabilita la stampa su stderr in aggiunta al file.
     *
     * Utile in fase di sviluppo per vedere i log nella console VS Code
     * senza aprire il file.
     *
     * @param enabled  true = stampa anche su stderr (default: false).
     */
    void setConsoleOutput(bool enabled);

    /**
     * @brief Restituisce il percorso del file di log corrente.
     * @return Stringa vuota se il Logger non è stato inizializzato.
     */
    [[nodiscard]] const std::string& filePath() const noexcept;

    /**
     * @brief Verifica se il Logger è stato inizializzato e il file è aperto.
     */
    [[nodiscard]] bool isOpen() const noexcept;

private:
    // =========================================================================
    // Costruttore / Distruttore privati (Singleton)
    // =========================================================================

    Logger()  = default;
    ~Logger() { shutdown(); }

    // =========================================================================
    // SEZIONE 4 — Metodi privati di supporto
    // =========================================================================

    /**
     * @brief Costruisce e scrive una singola riga di log.
     *
     * Formato: [timestamp]  [LEVEL]  [context]  message  — detail: ...
     *
     * @param level    Livello del messaggio.
     * @param context  Componente mittente.
     * @param message  Testo principale.
     * @param detail   Dettaglio opzionale (omesso se vuoto).
     */
    void writeEntry(LogLevel         level,
                    std::string_view context,
                    std::string_view message,
                    std::string_view detail) const;

    /**
     * @brief Genera il timestamp corrente nel formato ISO 8601 locale.
     *
     * Formato output: "2025-01-15 14:32:07"
     *
     * @return Stringa timestamp pronta per l'inserimento nella riga di log.
     */
    [[nodiscard]] static std::string currentTimestamp();

    /**
     * @brief Converte LogLevel in etichetta testuale allineata a 7 caratteri.
     *
     * Padding fisso per allineare le colonne nel file di log:
     *   INFO    → "INFO   "
     *   WARNING → "WARNING"
     *   ERROR   → "ERROR  "
     *
     * @param level  Livello da convertire.
     * @return Etichetta stringa per il file di log.
     */
    [[nodiscard]] static std::string_view levelLabel(LogLevel level) noexcept;

    // =========================================================================
    // SEZIONE 5 — Attributi privati
    // =========================================================================

    mutable std::ofstream m_file;              ///< Stream file di log (mutable: scrittura in metodi const).
    mutable std::mutex    m_mutex;             ///< Mutex per thread-safety delle scritture.
    std::string           m_filePath;          ///< Percorso file corrente.
    LogLevel              m_minLevel{ LogLevel::Info }; ///< Livello minimo registrato.
    bool                  m_consoleOutput{ false };     ///< Se true, stampa anche su stderr.
};

// =============================================================================
// MACRO DI CONVENIENZA
//
// Semplificano le chiamate più frequenti eliminando il boilerplate
// Logger::instance(). Il contesto è passato come stringa letterale.
//
// Uso:
//   PFORCE_LOG_INFO("AuthService", "Login riuscito");
//   PFORCE_LOG_ERROR("DatabaseManager", "Query fallita", ex.what());
// =============================================================================

#define PFORCE_LOG_INFO(ctx, msg, ...)    pforce::Logger::instance().info(ctx, msg, ##__VA_ARGS__)
#define PFORCE_LOG_WARNING(ctx, msg, ...) pforce::Logger::instance().warning(ctx, msg, ##__VA_ARGS__)
#define PFORCE_LOG_ERROR(ctx, msg, ...)   pforce::Logger::instance().error(ctx, msg, ##__VA_ARGS__)

} // namespace pforce
