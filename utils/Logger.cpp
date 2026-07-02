// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/Logger.cpp
//  Ruolo    : Implementazione del sistema di logging centralizzato.
//             Gestisce apertura/chiusura del file di log, formattazione
//             delle righe con timestamp ISO 8601, filtraggio per livello
//             e output opzionale su stderr per sviluppo locale.
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//  Dipendenze   : Logger.h, <chrono>, <ctime>, <iomanip>, <iostream>,
//                 <sstream>, <stdexcept>
//
//  Note implementative:
//    — Il mutex m_file e m_mutex sono dichiarati mutable nell'header
//      per consentire la scrittura nei metodi const (info/warning/error).
//      Questa è la pratica standard per i logger che espongono un'interfaccia
//      logicamente immutabile ma fisicamente scrivono su file.
//    — currentTimestamp() usa std::localtime (thread-unsafe su alcune
//      implementazioni) protetto dal mutex: sufficiente per un'app desktop
//      mono-thread. Per v2.0 multi-thread sostituire con localtime_r (POSIX)
//      o localtime_s (MSVC).
//    — Il livello ERROR ignora il filtro m_minLevel: gli errori sono
//      sempre registrati indipendentemente dalla configurazione runtime.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "Logger.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace pforce {

// =============================================================================
// SEZIONE 1 — ACCESSO SINGLETON
// =============================================================================

Logger& Logger::instance() {
    // Magic static: inizializzazione thread-safe garantita da C++11 §6.7.
    // L'istanza è costruita al primo accesso e distrutta all'uscita
    // dal programma (RAII automatico).
    static Logger instance;
    return instance;
}

// =============================================================================
// SEZIONE 2 — INIZIALIZZAZIONE
// =============================================================================

void Logger::init(const std::string& filePath, LogLevel minLevel) {
    std::lock_guard<std::mutex> lock(m_mutex);

    // Chiudi l'eventuale file già aperto prima di riaprirne uno nuovo
    if (m_file.is_open()) {
        m_file.close();
    }

    m_filePath = filePath;
    m_minLevel = minLevel;

    // Apertura in append: i log delle sessioni precedenti sono preservati
    m_file.open(m_filePath, std::ios::out | std::ios::app);

    if (!m_file.is_open()) {
        throw std::runtime_error(
            "Logger: impossibile aprire il file di log '" + m_filePath + "'");
    }

    // Riga separatrice per distinguere sessioni consecutive nel file
    m_file << "\n"
           << "============================================================\n"
           << "  P-FORCE  |  Sessione avviata: " << currentTimestamp()       << "\n"
           << "============================================================\n"
           << std::flush;
}

void Logger::shutdown() {
    std::lock_guard<std::mutex> lock(m_mutex);

    if (m_file.is_open()) {
        // Riga di chiusura sessione per leggibilità del file di log
        m_file << "============================================================\n"
               << "  P-FORCE  |  Sessione chiusa:  " << currentTimestamp()   << "\n"
               << "============================================================\n\n"
               << std::flush;
        m_file.close();
    }

    m_filePath.clear();
}

// =============================================================================
// SEZIONE 3 — METODI DI LOG PER LIVELLO
// =============================================================================

void Logger::info(std::string_view context,
                  std::string_view message,
                  std::string_view detail) const
{
    // INFO rispetta il filtro: se minLevel > Info non viene scritto
    if (m_minLevel > LogLevel::Info) return;
    writeEntry(LogLevel::Info, context, message, detail);
}

void Logger::warning(std::string_view context,
                     std::string_view message,
                     std::string_view detail) const
{
    // WARNING rispetta il filtro: soppresso solo se minLevel == Error
    if (m_minLevel > LogLevel::Warning) return;
    writeEntry(LogLevel::Warning, context, message, detail);
}

void Logger::error(std::string_view context,
                   std::string_view message,
                   std::string_view detail) const
{
    // ERROR ignora sempre il filtro: gli errori sono registrati
    // indipendentemente dal livello minimo configurato
    writeEntry(LogLevel::Error, context, message, detail);
}

// =============================================================================
// SEZIONE 4 — CONFIGURAZIONE RUNTIME
// =============================================================================

void Logger::setMinLevel(LogLevel level) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_minLevel = level;
}

void Logger::setConsoleOutput(bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_consoleOutput = enabled;
}

const std::string& Logger::filePath() const noexcept {
    return m_filePath;
}

bool Logger::isOpen() const noexcept {
    return m_file.is_open();
}

// =============================================================================
// SEZIONE 5 — METODI PRIVATI
// =============================================================================

// -----------------------------------------------------------------------------
// 5a. writeEntry — formatta e scrive una singola riga di log
//
// Formato prodotto:
//   [2025-01-15 14:32:07]  [INFO   ]  [AuthService]  Login riuscito
//   [2025-01-15 14:32:08]  [ERROR  ]  [DatabaseManager]  Query fallita  — detail: SQLITE_ERROR
//
// Il mutex protegge sia la scrittura su file che quella su stderr,
// garantendo che righe di thread diversi non si interleghino.
// -----------------------------------------------------------------------------
void Logger::writeEntry(LogLevel         level,
                        std::string_view context,
                        std::string_view message,
                        std::string_view detail) const
{
    // Costruiamo la riga in un ostringstream per minimizzare il tempo
    // in cui teniamo il lock (una sola write atomica sul file).
    std::ostringstream oss;

    oss << '[' << currentTimestamp() << ']'
        << "  [" << levelLabel(level) << ']'
        << "  [" << context           << ']'
        << "  "  << message;

    // Il dettaglio è opzionale: omesso se vuoto per non sporcare il log
    if (!detail.empty()) {
        oss << "  \u2014 detail: " << detail;  // — (em dash) come separatore
    }

    oss << '\n';

    const std::string line = oss.str();

    // Lock acquisito una volta sola per entrambe le destinazioni di output
    std::lock_guard<std::mutex> lock(m_mutex);

    // Scrittura su file (se aperto)
    if (m_file.is_open()) {
        m_file << line << std::flush;
    }

    // Scrittura su stderr (se abilitata o se file non disponibile)
    if (m_consoleOutput || !m_file.is_open()) {
        // Gli errori vanno su stderr; info e warning su stdout
        if (level == LogLevel::Error) {
            std::cerr << line;
        } else {
            std::cout << line;
        }
    }
}

// -----------------------------------------------------------------------------
// 5b. currentTimestamp — timestamp ISO 8601 locale
//
// Produce: "2025-01-15 14:32:07"
// Usa std::put_time per formattazione locale-indipendente.
// -----------------------------------------------------------------------------
std::string Logger::currentTimestamp() {
    // Ottieni il tempo corrente come time_t
    const auto now     = std::chrono::system_clock::now();
    const auto time_t_ = std::chrono::system_clock::to_time_t(now);

    // std::localtime restituisce un puntatore a struttura statica:
    // NON thread-safe in isolamento, ma qui è chiamato solo dall'interno
    // di writeEntry che tiene già il mutex → safe nel nostro contesto.
    std::tm tmBuf{};

    // Usiamo la versione thread-safe dove disponibile
#if defined(_WIN32) || defined(_WIN64)
    localtime_s(&tmBuf, &time_t_);          // MSVC / MinGW
#else
    localtime_r(&time_t_, &tmBuf);          // POSIX (Linux, macOS)
#endif

    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

// -----------------------------------------------------------------------------
// 5c. levelLabel — etichetta testuale a larghezza fissa per il log
//
// Larghezza fissa 7 caratteri: allinea le colonne nel file di log
// rendendo più leggibile la scansione visiva delle righe.
// -----------------------------------------------------------------------------
std::string_view Logger::levelLabel(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Info:    return "INFO   ";  // 7 caratteri
        case LogLevel::Warning: return "WARNING";  // 7 caratteri
        case LogLevel::Error:   return "ERROR  ";  // 7 caratteri
        default:                return "UNKNOWN";
    }
}

} // namespace pforce
