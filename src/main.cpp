// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : src/main.cpp
//  Ruolo    : Entry point dell'eseguibile "pforce". Espone via HTTP gli
//             endpoint REST che gui/*.js si aspetta di chiamare, mappandoli
//             sui Controller di services/.
//
//  AGGIUNTA: main.cpp e il layer HTTP non esistevano nel progetto originale
//  (vedi nota nella Fase 2 della riorganizzazione). Implementati ora con
//  cpp-httplib (libreria header-only, MIT license, vendorizzata via CMake
//  FetchContent — non introduce dipendenze di sistema aggiuntive oltre a
//  quelle già richieste da pforce_core).
//
//  IMPORTANTE — Limite architetturale onesto:
//  SessionManager è un Singleton con un SOLO m_session in memoria (vedi
//  services/SessionManager.h). Questo significa che il server, così com'è,
//  supporta UNA sola sessione utente attiva alla volta per l'intero
//  processo — coerente con l'uso previsto (demo locale: un utente avvia
//  pforce, apre il browser su localhost, effettua login). NON è un server
//  multi-utente concorrente: due browser diversi che fanno login in
//  contemporanea condividerebbero la stessa sessione. Estendere
//  SessionManager a sessioni multiple (una per token/cookie) è un cambio
//  architetturale non banale, deliberatamente non fatto qui per non
//  alterare un contratto già usato da 5 Controller — resta lavoro futuro.
//
//  SCOPE DI QUESTA IMPLEMENTAZIONE:
//  Il frontend (gui/*.js) definisce complessivamente 30 endpoint REST
//  distinti, più i 2 aggiunti per il flusso "password dimenticata" (mai
//  esistito nel frontend originale: il link in gui/login.html puntava a
//  una pagina mai creata), 1 per il logout (il link "Esci" navigava
//  direttamente a login.html senza mai chiamare il server), 5 per la
//  pagina Profilo (gui/dashboard-cliente.html aveva già la voce di
//  navigazione "Profilo" ma nessuna sezione/JS corrispondente: nessuno di
//  questi 5 esisteva nel frontend originale), 6 per la sessione di
//  allenamento live (tabelle sessioni/sessione_esercizi già presenti nello
//  schema ma mai esposte da alcun Controller) e 1 per l'eliminazione di una
//  misurazione (ProgressController::eliminaProgresso esisteva ma era
//  Admin-only e mai esposta via HTTP: RBAC ampliato al proprietario per
//  l'icona cestino nella sezione Progressi) — 39 in totale. Qui ne sono
//  cablati un sottoinsieme rappresentativo che copre TUTTI e 6 i Controller
//  (incluso il nuovo ProgressController), a dimostrazione end-to-end
//  dell'architettura completa. Gli endpoint non ancora cablati sono
//  elencati in fondo a questo file: seguono esattamente lo stesso pattern
//  (parseJsonBody → Controller → jsonFrom* → invia risposta) e possono
//  essere aggiunti incrementalmente.
//
//  Endpoint implementati in questa fase:
//    POST /api/auth/login              → AuthController::login
//    POST /api/auth/logout             → AuthController::logout
//    POST /api/auth/registra           → AuthController::registra
//    GET  /api/auth/check              → verifica disponibilità username/email
//                                          (query diretta su 'utenti', no RBAC)
//    GET  /api/auth/session            → dati sessione corrente
//    POST /api/auth/password-reset/richiedi → AuthController::richiediResetPassword
//                                          (email simulata: nessun server SMTP)
//    POST /api/auth/password-reset/conferma → AuthController::confermaResetPassword
//    POST /api/auth/cambia-password    → AuthController::cambiaPassword
//                                          (utente già autenticato, pagina Profilo)
//    POST /api/progressi/nuova-misurazione → ProgressController::registraProgresso
//    GET  /api/progressi/storico       → ProgressController::storicoProgressi
//    POST /api/progressi/elimina       → ProgressController::eliminaProgresso
//    POST /api/feedback/invia          → FeedbackController::inserisciFeedback
//    GET  /api/feedback/miei           → FeedbackController::feedbackDelCliente
//    GET  /api/workout/storico         → WorkoutController::assegnazioniCliente
//    GET  /api/workout/programma-attivo → WorkoutController::assegnazioniCliente (filtro 'attivo')
//    GET  /api/workout/sessione-oggi   → WorkoutController::schedaOggi + sessioneAttivaCliente
//                                          + eserciziSessione
//    POST /api/workout/sessione/avvia  → WorkoutController::avviaSessione
//    POST /api/workout/sessione/salva  → WorkoutController::registraEsercizioSessione
//    POST /api/workout/sessione/completa → WorkoutController::completaSessione
//    POST /api/workout/sessione/interrompi → WorkoutController::interrompiSessione
//    GET  /api/nutrition/piano-attivo  → NutritionController::assegnazioniCliente + visualizzaPiano
//    GET  /api/profilo/me              → UserController::trovaPerId + profiloCliente
//    POST /api/profilo/anagrafica      → UserController::modificaAnagrafica
//    POST /api/profilo/dati-fisici     → UserController::modificaProfiloCliente
//                                          (colonne SQL corrette in questa fase:
//                                          vedi commento su ProfiloClienteRecord
//                                          in services/UserController.h)
//    GET  /api/obiettivi               → lookup tabella 'obiettivi' (query diretta,
//                                          catalogo pubblico, no RBAC)
//    GET  /api/admin/utenti            → UserController::listaPerRuolo
//
//  Architettura : MVC — entry point (src/)
//  Standard     : C++17
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "../services/AuthController.h"
#include "../services/FeedbackController.h"
#include "../services/NutritionController.h"
#include "../services/ProgressController.h"
#include "../services/SessionManager.h"
#include "../services/UserController.h"
#include "../services/WorkoutController.h"

#include "../utils/AppException.h"
#include "../utils/Json.h"
#include "../utils/Logger.h"

#include <httplib.h>

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

using namespace pforce;
using json::Value;

namespace {

constexpr std::string_view CTX = "main";

// =============================================================================
// SEZIONE 1 — SERIALIZZAZIONE: Record C++ → json::Value
//
// Un helper per ciascun DTO di risposta effettivamente usato dagli
// endpoint implementati in questa fase. Aggiungere un nuovo endpoint che
// restituisce un Record non ancora coperto richiede solo una nuova
// funzione jsonFromXxx() dello stesso tipo.
// =============================================================================

Value jsonFromUserSession(const UserSession& s) {
    return Value::object({
        {"id",       Value(s.id)},
        {"email",    Value(s.email)},
        {"username", Value(s.username)},
        {"nome",     Value(s.nome)},
        {"cognome",  Value(s.cognome)},
        {"role",     Value(std::string(SessionManager::roleToString(s.ruolo)))},
        {"attivo",   Value(s.attivo)},
    });
}

/**
 * @brief Formatta un DatePoint (chrono::system_clock::time_point) come
 *        "YYYY-MM-DD", simmetrico a ProgressController::parseData() che fa
 *        l'operazione inversa via mktime (fuso locale). Serve perché
 *        ProgressRecord::getDataMisura() esisteva già nel Model ma non era
 *        mai stato serializzato verso il JSON di risposta: senza questo la
 *        View non ha modo di mostrare le date delle misurazioni.
 */
std::string formatDateMisura(const std::chrono::system_clock::time_point& tp) {
    const std::time_t t = std::chrono::system_clock::to_time_t(tp);
    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%d");
    return oss.str();
}

Value jsonFromProgressRecord(const ProgressRecord& p) {
    return Value::object({
        {"id",                     Value(p.getId())},
        {"idUtente",               Value(p.getIdUtente())},
        {"dataMisura",             Value(formatDateMisura(p.getDataMisura()))},
        {"pesoKg",                 Value(p.getPesoKg())},
        {"bmi",                    p.getBmi().has_value() ? Value(*p.getBmi()) : Value(nullptr)},
        {"classificazioneBmi",     Value(p.classificazioneBmiToString())},
        {"massaGrassaPct",         p.getMassaGrassaPct().has_value()
                                        ? Value(*p.getMassaGrassaPct()) : Value(nullptr)},
        {"massaMagraKg",           p.getMassaMagraKg().has_value()
                                        ? Value(*p.getMassaMagraKg()) : Value(nullptr)},
        {"note",                   Value(p.getNote())},
        {"allenamentiCompletati",  Value(p.getAllenamentiCompletati())},
        {"durataTotaleSec",        Value(static_cast<int64_t>(p.getDurataTotaleSec()))},
    });
}

Value jsonFromFeedbackRecord(const FeedbackRecord& f) {
    return Value::object({
        {"id",            Value(f.id)},
        {"idCliente",     Value(f.idCliente)},
        {"nomeCliente",   Value(f.nomeCliente)},
        {"target",        Value(f.target == FeedbackTarget::PROGRAMMA ? "programma" : "piano")},
        {"idTarget",      Value(f.idTarget)},
        {"titoloTarget",  Value(f.titoloTarget)},
        {"voto",          Value(f.voto)},
        {"votoStelle",    Value(f.votoStelle)},
        {"commento",      f.commento.has_value() ? Value(*f.commento) : Value(nullptr)},
        {"dataFeedback",  Value(f.dataFeedback)},
        {"modificabile",  Value(f.modificabile)},
        {"giorniRimasti", Value(f.giorniRimasti)},
    });
}

Value jsonFromAssegnazioneRecord(const AssegnazioneRecord& a) {
    return Value::object({
        {"id",                    Value(a.id)},
        {"idProgramma",           Value(a.idProgramma)},
        {"titoloPrograma",        Value(a.titoloPrograma)},
        {"idCliente",             Value(a.idCliente)},
        {"nomeCliente",           Value(a.nomeCliente)},
        {"idTrainer",             Value(a.idTrainer)},
        {"nomeTrainer",           Value(a.nomeTrainer)},
        {"dataInizio",            Value(a.dataInizio)},
        {"dataFine",              a.dataFine.has_value() ? Value(*a.dataFine) : Value(nullptr)},
        {"stato",                 Value(a.stato)},
        {"note",                  a.note.has_value() ? Value(*a.note) : Value(nullptr)},
        {"numSessioniCompletate", Value(a.numSessioniCompletate)},
    });
}

// AGGIUNTA: serializzazione per la feature "sessione di allenamento live"
// (gui/dashboard-cliente.html, tab Allenamenti → Sessione di oggi).
Value jsonFromSlotEsercizio(const SlotEsercizio& s) {
    return Value::object({
        {"id",            Value(s.id)},
        {"idEsercizio",   Value(s.idEsercizio)},
        {"nomeEsercizio", Value(s.nomeEsercizio)},
        {"settimana",     Value(s.settimana)},
        {"giorno",        Value(s.giorno)},
        {"ordine",        Value(s.ordine)},
        {"serie",         Value(s.serie)},
        {"ripetizioni",   s.ripetizioni.has_value() ? Value(*s.ripetizioni) : Value(nullptr)},
        {"durataSec",     s.durataSec.has_value()   ? Value(*s.durataSec)   : Value(nullptr)},
        {"pesoKg",        s.pesoKg.has_value()      ? Value(*s.pesoKg)      : Value(nullptr)},
        {"riposoSec",     Value(s.riposoSec)},
        {"note",          s.note.has_value()        ? Value(*s.note)        : Value(nullptr)},
    });
}

Value jsonFromSessioneRecord(const SessioneRecord& s) {
    return Value::object({
        {"id",             Value(s.id)},
        {"idCliente",      Value(s.idCliente)},
        {"idAssegnazione", s.idAssegnazione.has_value() ? Value(*s.idAssegnazione) : Value(nullptr)},
        {"dataInizio",     Value(s.dataInizio)},
        {"dataFine",       s.dataFine.has_value()       ? Value(*s.dataFine)       : Value(nullptr)},
        {"durataSec",      s.durataSec.has_value()      ? Value(*s.durataSec)      : Value(nullptr)},
        {"calorieStimate", s.calorieStimate.has_value() ? Value(*s.calorieStimate) : Value(nullptr)},
        {"stato",          Value(s.stato)},
        {"noteCliente",    s.noteCliente.has_value()    ? Value(*s.noteCliente)    : Value(nullptr)},
    });
}

Value jsonFromEsercizioSessioneRecord(const EsercizioSessioneRecord& e) {
    return Value::object({
        {"id",             Value(e.id)},
        {"idSessione",     Value(e.idSessione)},
        {"idEsercizio",    Value(e.idEsercizio)},
        {"nomeEsercizio",  Value(e.nomeEsercizio)},
        {"ordine",         Value(e.ordine)},
        {"serieEseguite",  Value(e.serieEseguite)},
        {"ripetizioniEff", e.ripetizioniEff.has_value() ? Value(*e.ripetizioniEff) : Value(nullptr)},
        {"pesoKgEff",      e.pesoKgEff.has_value()      ? Value(*e.pesoKgEff)      : Value(nullptr)},
        {"durataEffSec",   e.durataEffSec.has_value()   ? Value(*e.durataEffSec)   : Value(nullptr)},
        {"completato",     Value(e.completato)},
    });
}

// AGGIUNTA: serializzazione per la sezione Nutrizione (gui/dashboard-cliente.html,
// #section-nutrizione — finora un placeholder statico senza alcun Controller
// collegato, pur essendo NutritionController::visualizzaPiano/assegnazioniCliente
// già completamente implementati).
Value jsonFromVoceAlimentare(const VoceAlimentare& v) {
    return Value::object({
        {"id",            Value(v.id)},
        {"idAlimento",    Value(v.idAlimento)},
        {"nomeAlimento",  Value(v.nomeAlimento)},
        {"quantitaG",     Value(v.quantitaG)},
        {"note",          v.note.has_value()         ? Value(*v.note)         : Value(nullptr)},
        {"kcalPorzione",  Value(v.kcalPorzione)},
        {"proteineG",     v.proteineG.has_value()    ? Value(*v.proteineG)    : Value(nullptr)},
        {"carboidratiG",  v.carboidratiG.has_value() ? Value(*v.carboidratiG) : Value(nullptr)},
        {"grassiG",       v.grassiG.has_value()      ? Value(*v.grassiG)      : Value(nullptr)},
    });
}

Value jsonFromPastoRecord(const PastoRecord& p) {
    json::Array voci;
    voci.reserve(p.voci.size());
    for (const auto& v : p.voci) voci.push_back(jsonFromVoceAlimentare(v));

    return Value::object({
        {"id",              Value(p.id)},
        {"idPiano",         Value(p.idPiano)},
        {"nome",            Value(p.nome)},
        {"ordine",          Value(p.ordine)},
        {"orarioSuggerito", p.orarioSuggerito.has_value() ? Value(*p.orarioSuggerito) : Value(nullptr)},
        {"kcalPasto",       Value(p.kcalPasto)},
        {"voci",            Value::array(std::move(voci))},
    });
}

Value jsonFromPianoRecord(const PianoRecord& r) {
    return Value::object({
        {"id",                 Value(r.id)},
        {"titolo",             Value(r.titolo)},
        {"descrizione",        r.descrizione.has_value()      ? Value(*r.descrizione)      : Value(nullptr)},
        {"kcalGiornaliere",    r.kcalGiornaliere.has_value()  ? Value(*r.kcalGiornaliere)  : Value(nullptr)},
        {"idNutrizionista",    Value(r.idNutrizionista)},
        {"nomeNutrizionista",  Value(r.nomeNutrizionista)},
        {"pubblico",           Value(r.pubblico)},
        {"dataCreazione",      Value(r.dataCreazione)},
        {"numFeedback",        Value(r.numFeedback)},
        {"ratingMedio",        r.ratingMedio.has_value()      ? Value(*r.ratingMedio)      : Value(nullptr)},
        {"kcalEffettive",      r.kcalEffettive.has_value()     ? Value(*r.kcalEffettive)     : Value(nullptr)},
        {"proteineGTotali",    r.proteineGTotali.has_value()   ? Value(*r.proteineGTotali)   : Value(nullptr)},
        {"carboidratiGTotali", r.carboidratiGTotali.has_value() ? Value(*r.carboidratiGTotali) : Value(nullptr)},
        {"grassiGTotali",      r.grassiGTotali.has_value()     ? Value(*r.grassiGTotali)     : Value(nullptr)},
    });
}

Value jsonFromAssegnazionePianoRecord(const AssegnazionePianoRecord& a) {
    return Value::object({
        {"id",                Value(a.id)},
        {"idPiano",           Value(a.idPiano)},
        {"titoloPiano",       Value(a.titoloPiano)},
        {"idCliente",         Value(a.idCliente)},
        {"nomeCliente",       Value(a.nomeCliente)},
        {"idNutrizionista",   Value(a.idNutrizionista)},
        {"nomeNutrizionista", Value(a.nomeNutrizionista)},
        {"dataInizio",        Value(a.dataInizio)},
        {"dataFine",          a.dataFine.has_value() ? Value(*a.dataFine) : Value(nullptr)},
        {"stato",             Value(a.stato)},
    });
}

Value jsonFromUtenteRecord(const UtenteRecord& u) {
    return Value::object({
        {"id",                Value(u.id)},
        {"email",             Value(u.email)},
        {"username",          Value(u.username)},
        {"nome",              Value(u.nome)},
        {"cognome",           Value(u.cognome)},
        {"ruolo",             Value(u.ruolo)},
        {"attivo",            Value(u.attivo)},
        {"dataRegistrazione", Value(u.dataRegistrazione)},
    });
}

/**
 * @brief Combina UtenteRecord + ProfiloClienteRecord (opzionale) nel JSON
 *        piatto atteso dalla pagina Profilo (gui/dashboard-cliente.js).
 *        `profilo` è nullopt per ruoli diversi da 'cliente' (o se il record
 *        non è ancora stato compilato): in quel caso i campi biometrici
 *        sono tutti null, non campi mancanti — la View li distingue da
 *        "non ancora caricato" (assenza della chiave) tramite questo.
 */
Value jsonFromProfiloCliente(const UtenteRecord&                       u,
                              const std::optional<ProfiloClienteRecord>& profilo) {
    return Value::object({
        {"id",                Value(u.id)},
        {"nome",              Value(u.nome)},
        {"cognome",           Value(u.cognome)},
        {"username",          Value(u.username)},
        {"email",             Value(u.email)},
        {"dataRegistrazione", Value(u.dataRegistrazione)},
        {"dataNascita",       (profilo && profilo->dataNascita.has_value())
                                   ? Value(*profilo->dataNascita) : Value(nullptr)},
        {"sesso",             (profilo && profilo->sesso.has_value())
                                   ? Value(*profilo->sesso) : Value(nullptr)},
        {"altezzaCm",         (profilo && profilo->altezzaCm.has_value())
                                   ? Value(*profilo->altezzaCm) : Value(nullptr)},
        {"pesoInizialeKg",    (profilo && profilo->pesoInizialeKg.has_value())
                                   ? Value(*profilo->pesoInizialeKg) : Value(nullptr)},
        {"idObiettivo",       (profilo && profilo->idObiettivo.has_value())
                                   ? Value(*profilo->idObiettivo) : Value(nullptr)},
        {"nomeObiettivo",     (profilo && profilo->nomeObiettivo.has_value())
                                   ? Value(*profilo->nomeObiettivo) : Value(nullptr)},
        {"noteMediche",       (profilo && profilo->noteMediche.has_value())
                                   ? Value(*profilo->noteMediche) : Value(nullptr)},
    });
}

// =============================================================================
// SEZIONE 2 — GESTIONE ERRORI CENTRALIZZATA
//
// Mappa ogni ramo della gerarchia AppException (utils/AppException.h) sul
// codice di stato HTTP appropriato, e serializza sempre {"message": "..."}
// — il formato già atteso da gui/*.js (vedi login.js: data?.message).
// =============================================================================

void sendException(httplib::Response& res, [[maybe_unused]] const std::exception& ex) {
    int status = 500;
    std::string message = "Errore interno del server.";

    // L'ordine dei catch segue la specificità: dal più derivato al più
    // generico, come richiesto per una gerarchia polimorfica.
    try {
        throw;
    } catch (const InvalidCredentialsException& e) {
        status = 401; message = e.userMessage();
    } catch (const SessionExpiredException& e) {
        status = 401; message = e.userMessage();
    } catch (const UnauthorizedException& e) {
        status = 403; message = e.userMessage();
    } catch (const AuthenticationException& e) {
        // AuthErrorCode::SessionNotFound (makeAuthenticationException) e
        // AuthErrorCode::Unauthorized (makeAuthorizationException) finiscono
        // qui: entrambi non hanno una sottoclasse dedicata, li distinguiamo
        // per codice.
        status = (e.code() == AuthErrorCode::Unauthorized) ? 403 : 401;
        message = e.userMessage();
    } catch (const DuplicateEntryException& e) {
        status = 409; message = e.userMessage();
    } catch (const EntityNotFoundException& e) {
        status = 404; message = e.userMessage();
    } catch (const ValidationException& e) {
        status = 400; message = e.userMessage();
    } catch (const DatabaseConstraintException& e) {
        status = 409; message = e.userMessage();
    } catch (const AppException& e) {
        status = 400; message = e.userMessage();
    } catch (const std::exception& e) {
        message = e.what();
    }

    PFORCE_LOG_ERROR(CTX, "Richiesta HTTP fallita",
                     "status=" + std::to_string(status) + " msg=" + message);

    res.status = status;
    res.set_content(Value::object({{"message", Value(message)}}).dump(),
                     "application/json");
}

/**
 * @brief Esegue `fn` e traduce automaticamente ogni eccezione applicativa
 *        in una risposta HTTP coerente. Ogni handler di rotta è avvolto
 *        con questo helper per centralizzare il try/catch (evita di
 *        ripeterlo identico in tutti e 30 gli endpoint).
 */
void handle(const httplib::Request& req, httplib::Response& res,
            const std::function<void(const httplib::Request&, httplib::Response&)>& fn) {
    try {
        fn(req, res);
    } catch (const std::exception& ex) {
        sendException(res, ex);
    }
}

/** @brief Effettua il parsing del body come JSON, con messaggio chiaro se assente/malformato. */
Value parseBody(const httplib::Request& req) {
    if (req.body.empty())
        throw std::runtime_error("Corpo della richiesta JSON mancante.");
    try {
        return Value::parse(req.body);
    } catch (const std::exception&) {
        throw std::runtime_error("Corpo della richiesta non è JSON valido.");
    }
}

} // namespace anonimo


// =============================================================================
// SEZIONE 3 — ENTRY POINT
// =============================================================================

int main(int argc, char** argv) {
    // -------------------------------------------------------------------
    // Configurazione: path DB e schema da CLI o default relativo
    // -------------------------------------------------------------------
    const std::string dbPath     = (argc > 1) ? argv[1] : "pforce.sqlite";
    const std::string schemaPath = (argc > 2) ? argv[2] : "database/pforce_schema_v2.sql";
    const int         port       = (argc > 3) ? std::atoi(argv[3]) : 8080;

    try {
        DatabaseManager db(dbPath, schemaPath);

        // I trigger sono in un file .sql separato dallo schema (convenzione
        // del progetto: pforce_schema_v2.sql + pforce_triggers.sql + seed).
        // Caricati solo se il file esiste, per non bloccare l'avvio in
        // ambienti dove il DB è già stato inizializzato in precedenza.
        {
            const std::string triggersPath = "database/pforce_triggers.sql";
            std::ifstream triggerFile(triggersPath);
            if (triggerFile.is_open()) {
                std::ostringstream buf;
                buf << triggerFile.rdbuf();
                db.executeScript(buf.str());
                PFORCE_LOG_INFO(CTX, "Trigger caricati", triggersPath);
            } else {
                PFORCE_LOG_WARNING(CTX, "File trigger non trovato, salto il caricamento",
                                   triggersPath);
            }
        }

        // SessionManager è un Singleton con dipendenza iniettata via init()
        // (deliberatamente separata dal costruttore per evitare dipendenze
        // circolari, vedi services/SessionManager.h). Va chiamato prima di
        // qualsiasi Controller che usi SessionManager::instance().
        SessionManager::instance().init(db);

        AuthController       auth(db);
        UserController       users(db);
        WorkoutController    workouts(db);
        NutritionController  nutrition(db);
        FeedbackController   feedback(db);
        ProgressController   progress(db);

        httplib::Server svr;

        // CORS permissivo: coerente con lo scope "demo locale" del server
        // (vedi nota architetturale in testa al file). Per un deployment
        // multi-origine andrebbe ristretto a domini espliciti.
        svr.set_default_headers({
            {"Access-Control-Allow-Origin", "*"},
            {"Access-Control-Allow-Headers", "Content-Type"},
            {"Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS"},
        });
        svr.Options(".*", [](const httplib::Request&, httplib::Response& res) {
            res.status = 204;
        });

        // =====================================================================
        // AUTH
        // =====================================================================

        svr.Post("/api/auth/login", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                auth.login(body.getString("email"), body.getString("password"));

                const auto& s = SessionManager::instance().currentSession();
                rs.set_header("Set-Cookie", "pf_session=active; HttpOnly; Path=/; SameSite=Strict");
                rs.set_content(jsonFromUserSession(s).dump(), "application/json");
            });
        });

        // MANCANTE: AuthController::logout() esisteva già ma non era mai
        // stato esposto via HTTP — nessun endpoint /api/auth/logout, e i
        // link "Esci" nelle dashboard (es. gui/dashboard-cliente.html)
        // navigano semplicemente a login.html senza chiamare nulla lato
        // server. Con SessionManager singleton mono-sessione (vedi nota
        // architetturale in testa a questo file) questo significava che la
        // sessione in memoria restava attiva: login.html, appena corretto
        // il controllo di sessione esistente (gui/login.js), rimbalzava
        // l'utente dritto in dashboard — "uscita" che non usciva mai
        // davvero. Endpoint idempotente: logout() è noexcept e non fallisce
        // mai, anche se non c'è alcuna sessione attiva.
        svr.Post("/api/auth/logout", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                auth.logout();
                // Scade il cookie applicativo. Non è la fonte di verità per
                // l'autenticazione (che è SessionManager::isAuthenticated()),
                // ma è comunque corretto ripulirlo lato client.
                rs.set_header("Set-Cookie", "pf_session=; HttpOnly; Path=/; SameSite=Strict; Max-Age=0");
                rs.set_content(Value::object({{"message", Value("Logout effettuato.")}}).dump(),
                              "application/json");
            });
        });

        svr.Post("/api/auth/registra", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                RegistrazioneInput input;
                input.email            = body.getString("email");
                input.username         = body.getString("username");
                input.nome             = body.getString("nome");
                input.cognome          = body.getString("cognome");
                input.password         = body.getString("password");
                input.confermaPassword = body.getString("confermaPassword");
                input.ruolo            = body.getString("ruolo");

                auth.registra(input);
                rs.status = 201;
                rs.set_content(Value::object({{"message", Value("Registrazione completata.")}}).dump(),
                              "application/json");
            });
        });

        // NOTA: questo endpoint verifica la DISPONIBILITÀ di username/email in
        // fase di registrazione (vedi gui/register.js: checkUniqueness()),
        // NON lo stato di autenticazione — nome fuorviante ereditato dal bug
        // originale (usava auth.isAuthenticated()). Interroga direttamente la
        // tabella 'utenti' invece di passare da UserController, il cui RBAC è
        // pensato per utenti già loggati (qui il chiamante è anonimo, in fase
        // di wizard di registrazione).
		svr.Get("/api/auth/check", [&](const httplib::Request& req, httplib::Response& res) {
		    handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
		        if (!rq.has_param("field") || !rq.has_param("value")) {
		            throw std::runtime_error("Parametri 'field' e 'value' mancanti.");
		        }
		        const std::string field = rq.get_param_value("field");
		        const std::string value = rq.get_param_value("value");
		
		        bool available = true;
		        if (field == "email") {
		            available = !db.exists(
		                "SELECT 1 FROM utenti WHERE LOWER(email) = LOWER(?) LIMIT 1",
		                { value });
		        } else if (field == "username") {
		            available = !db.exists(
		                "SELECT 1 FROM utenti WHERE LOWER(username) = LOWER(?) LIMIT 1",
		                { value });
		        } else {
		            throw std::runtime_error("Campo '" + field + "' non supportato (atteso: email|username).");
		        }
		
		        rs.set_content(Value::object({{"available", Value(available)}}).dump(),
		                      "application/json");
		    });
		});

        svr.Get("/api/auth/session", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                if (!auth.isAuthenticated()) {
                    rs.status = 401;
                    rs.set_content(Value::object({{"message", Value("Nessuna sessione attiva.")}}).dump(),
                                  "application/json");
                    return;
                }
                const auto& s = SessionManager::instance().currentSession();
                rs.set_content(jsonFromUserSession(s).dump(), "application/json");
            });
        });

        // Recupero password ("password dimenticata") — vedi il commento in
        // services/AuthController.h (Sezione 2.4b) per il razionale del
        // flusso simulato: nessun server SMTP è configurato in questo
        // progetto, quindi /richiedi restituisce il token direttamente nella
        // risposta HTTP (gui/recovery.js lo mostra a video come link
        // cliccabile) invece di spedirlo per email.
        svr.Post("/api/auth/password-reset/richiedi",
                 [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                const std::string email = body.getString("email");

                const auto token = auth.richiediResetPassword(email);

                // Risposta identica indipendentemente dal fatto che l'email
                // esista o meno (mitigazione user enumeration): il campo
                // "resetToken" compare SOLO se il token è stato generato.
                json::Object responseObj;
                responseObj["message"] = Value(
                    "Se l'indirizzo è registrato, riceverai le istruzioni per reimpostare la password.");
                if (token.has_value()) {
                    responseObj["resetToken"] = Value(*token);
                }
                rs.set_content(Value::object(std::move(responseObj)).dump(), "application/json");
            });
        });

        svr.Post("/api/auth/password-reset/conferma",
                 [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                ConfermaResetPasswordInput input;
                input.token            = body.getString("token");
                input.nuovaPassword    = body.getString("nuovaPassword");
                input.confermaPassword = body.getString("confermaPassword");

                auth.confermaResetPassword(input);

                rs.set_content(
                    Value::object({{"message", Value("Password reimpostata con successo. Ora puoi accedere.")}}).dump(),
                    "application/json");
            });
        });

        // Cambio password per un utente già autenticato (pagina Profilo) —
        // diverso dal flusso "password dimenticata" sopra: qui la prova di
        // identità è la password attuale, non un token. Vedi
        // AuthController::cambiaPassword (Sezione 2.4c).
        svr.Post("/api/auth/cambia-password",
                 [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                CambiaPasswordInput input;
                input.passwordAttuale  = body.getString("passwordAttuale");
                input.nuovaPassword    = body.getString("nuovaPassword");
                input.confermaPassword = body.getString("confermaPassword");

                auth.cambiaPassword(input);

                rs.set_content(
                    Value::object({{"message", Value("Password aggiornata con successo.")}}).dump(),
                    "application/json");
            });
        });

        // =====================================================================
        // PROGRESSI (esercita il nuovo ProgressController)
        // =====================================================================

        svr.Post("/api/progressi/nuova-misurazione",
                 [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                RegistraProgressoInput input;
                input.idCliente = body.getInt("idCliente");
                input.pesoKg    = body.getDouble("pesoKg");
                if (body.has("massaGrassaPct") && body.at("massaGrassaPct").type() == json::Type::Number)
                    input.massaGrassaPct = body.getDouble("massaGrassaPct");
                if (body.has("massaMagraKg") && body.at("massaMagraKg").type() == json::Type::Number)
                    input.massaMagraKg = body.getDouble("massaMagraKg");
                if (!body.getString("note").empty())
                    input.note = body.getString("note");

                const int64_t newId = progress.registraProgresso(input);
                rs.status = 201;
                rs.set_content(Value::object({{"id", Value(newId)}}).dump(), "application/json");
            });
        });

        svr.Get("/api/progressi/storico", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                if (!rq.has_param("idCliente"))
                    throw std::runtime_error("Parametro 'idCliente' mancante.");
                const int idCliente = std::atoi(rq.get_param_value("idCliente").c_str());

                const auto storico = progress.storicoProgressi(idCliente);
                json::Array arr;
                arr.reserve(storico.size());
                for (const auto& rec : storico) arr.push_back(jsonFromProgressRecord(rec));
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // AGGIUNTA: ProgressController::eliminaProgresso() esisteva già ma non
        // era mai stata esposta via HTTP. Il RBAC del Controller è stato
        // ampliato da "solo Admin" a "proprietario o Admin" (vedi commento in
        // ProgressController.h/.cpp) per permettere al Cliente di eliminare
        // una propria misurazione dalla sezione Progressi (icona cestino).
        // POST invece di DELETE: coerente con lo stile già usato in tutto il
        // file per le azioni di scrittura (nessun endpoint DELETE/PUT altrove).
        svr.Post("/api/progressi/elimina", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                const int idProgresso = body.getInt("idProgresso");

                progress.eliminaProgresso(idProgresso);

                rs.set_content(Value::object({{"message", Value("Misurazione eliminata.")}}).dump(),
                              "application/json");
            });
        });

        // =====================================================================
        // FEEDBACK
        // =====================================================================

        svr.Post("/api/feedback/invia", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                InserisciFeedbackInput input;
                input.idCliente = body.getInt("idCliente");
                input.target    = (body.getString("target") == "piano")
                                       ? FeedbackTarget::PIANO : FeedbackTarget::PROGRAMMA;
                input.idTarget  = body.getInt("idTarget");
                input.voto      = body.getInt("voto");
                if (!body.getString("commento").empty())
                    input.commento = body.getString("commento");

                const int64_t newId = feedback.inserisciFeedback(input);
                rs.status = 201;
                rs.set_content(Value::object({{"id", Value(newId)}}).dump(), "application/json");
            });
        });

        svr.Get("/api/feedback/miei", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                if (!rq.has_param("idCliente"))
                    throw std::runtime_error("Parametro 'idCliente' mancante.");
                const int idCliente = std::atoi(rq.get_param_value("idCliente").c_str());

                const auto lista = feedback.feedbackDelCliente(idCliente);
                json::Array arr;
                arr.reserve(lista.size());
                for (const auto& f : lista) arr.push_back(jsonFromFeedbackRecord(f));
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // =====================================================================
        // WORKOUT
        // =====================================================================

        svr.Get("/api/workout/storico", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                if (!rq.has_param("idCliente"))
                    throw std::runtime_error("Parametro 'idCliente' mancante.");
                const int idCliente = std::atoi(rq.get_param_value("idCliente").c_str());

                const auto lista = workouts.assegnazioniCliente(idCliente);
                json::Array arr;
                arr.reserve(lista.size());
                for (const auto& a : lista) arr.push_back(jsonFromAssegnazioneRecord(a));
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // AGGIUNTA: dashboard-trainer.js chiamava già GET /api/trainer/clienti
        // (loadClientsFromServer()), ma l'endpoint non era mai stato cablato:
        // la fetch falliva silenziosamente e la tabella statica demo (5
        // clienti fittizi) restava sempre visibile, anche per un Trainer
        // appena registrato senza nessuna assegnazione. L'idTrainer è
        // SEMPRE derivato dalla sessione, mai da input del client (stesso
        // principio già applicato alle sessioni di allenamento live).
        svr.Get("/api/trainer/clienti", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto& session = SessionManager::instance().currentSession();
                const auto lista = workouts.assegnazioniDelTrainer(session.id);
                json::Array arr;
                arr.reserve(lista.size());
                for (const auto& a : lista) arr.push_back(jsonFromAssegnazioneRecord(a));
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // =====================================================================
        // SESSIONI DI ALLENAMENTO (live) — tab "Sessione di oggi" /
        // "Scheda completa" di gui/dashboard-cliente.html, finora placeholder
        // vuoti. Le tabelle sessioni/sessione_esercizi e i relativi trigger
        // esistevano già nello schema (vedi WorkoutController.h SEZIONE 8b/8c)
        // ma non erano mai state esposte da nessun Controller.
        //
        // L'identità del cliente è SEMPRE derivata da SessionManager
        // (pattern già usato da /api/profilo/me), mai da un idCliente
        // fornito dal client: un cliente non può leggere/scrivere la
        // sessione di qualcun altro passando un ID diverso nel body/query.
        // =====================================================================

        svr.Get("/api/workout/programma-attivo", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto& session = SessionManager::instance().currentSession();

                // Nessun metodo dedicato: assegnazioniCliente() espone già
                // tutte le assegnazioni, filtriamo qui quella 'attivo'
                // (al più una, garantito dal trigger AP_CLIENTE_HA_PROGRAMMA_ATTIVO).
                const auto lista = workouts.assegnazioniCliente(session.id);
                std::optional<AssegnazioneRecord> attiva;
                for (const auto& a : lista) {
                    if (a.stato == "attivo") { attiva = a; break; }
                }

                rs.set_content(
                    (attiva.has_value() ? jsonFromAssegnazioneRecord(*attiva) : Value(nullptr)).dump(),
                    "application/json");
            });
        });

        svr.Get("/api/workout/sessione-oggi", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto& session = SessionManager::instance().currentSession();

                // schedaOggi() vuoto = nessun programma attivo OPPURE giorno
                // di riposo: il frontend distingue i due casi controllando se
                // /api/workout/programma-attivo ha restituito null.
                const auto slots = workouts.schedaOggi(session.id);
                json::Array slotsArr;
                slotsArr.reserve(slots.size());
                for (const auto& s : slots) slotsArr.push_back(jsonFromSlotEsercizio(s));

                // Se il cliente ha già una sessione 'in_corso' (es. ha
                // ricaricato la pagina a metà allenamento) la restituiamo
                // insieme a quanto già registrato, così la View può
                // ripristinare lo stato invece di offrire un nuovo "Avvia".
                const auto sessioneAttiva = workouts.sessioneAttivaCliente(session.id);
                json::Array eserciziArr;
                if (sessioneAttiva.has_value()) {
                    const auto esercizi = workouts.eserciziSessione(sessioneAttiva->id);
                    eserciziArr.reserve(esercizi.size());
                    for (const auto& e : esercizi) eserciziArr.push_back(jsonFromEsercizioSessioneRecord(e));
                }

                rs.set_content(Value::object({
                    {"slots",              Value::array(std::move(slotsArr))},
                    {"sessioneAttiva",     sessioneAttiva.has_value()
                                                ? jsonFromSessioneRecord(*sessioneAttiva) : Value(nullptr)},
                    {"eserciziRegistrati", Value::array(std::move(eserciziArr))},
                }).dump(), "application/json");
            });
        });

        svr.Post("/api/workout/sessione/avvia", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto& session = SessionManager::instance().currentSession();
                const int64_t idSessione = workouts.avviaSessione(session.id);

                rs.set_content(Value::object({
                    {"id",      Value(idSessione)},
                    {"message", Value("Sessione avviata.")},
                }).dump(), "application/json");
            });
        });

        svr.Post("/api/workout/sessione/salva", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);

                // L'appartenenza di idSessione al cliente di sessione viene
                // verificata dentro registraEsercizioSessione() (requireProprietarioSessioneOAdmin).
                RegistraEsercizioSessioneInput input;
                input.idSessione     = body.getInt("idSessione");
                input.idEsercizio    = body.getInt("idEsercizio");
                input.ordine         = body.getInt("ordine", 1);
                input.serieEseguite  = body.getInt("serieEseguite", 0);
                if (!body.getString("ripetizioniEff").empty())
                    input.ripetizioniEff = body.getString("ripetizioniEff");
                if (body.has("pesoKgEff") && body.at("pesoKgEff").type() == json::Type::Number)
                    input.pesoKgEff = body.getDouble("pesoKgEff");
                if (body.has("durataEffSec") && body.at("durataEffSec").type() == json::Type::Number)
                    input.durataEffSec = body.getInt("durataEffSec");
                input.completato = body.getBool("completato", false);

                workouts.registraEsercizioSessione(input);

                rs.set_content(Value::object({{"message", Value("Esercizio registrato.")}}).dump(),
                              "application/json");
            });
        });

        svr.Post("/api/workout/sessione/completa", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                const int idSessione = body.getInt("idSessione");

                std::optional<std::string> noteCliente;
                if (!body.getString("noteCliente").empty())
                    noteCliente = body.getString("noteCliente");

                workouts.completaSessione(idSessione, noteCliente);

                rs.set_content(Value::object({{"message", Value("Sessione completata. Ottimo lavoro!")}}).dump(),
                              "application/json");
            });
        });

        svr.Post("/api/workout/sessione/interrompi", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                const int idSessione = body.getInt("idSessione");

                workouts.interrompiSessione(idSessione);

                rs.set_content(Value::object({{"message", Value("Sessione interrotta.")}}).dump(),
                              "application/json");
            });
        });

        // =====================================================================
        // NUTRIZIONE (tab Nutrizione di gui/dashboard-cliente.html — finora un
        // placeholder statico. NutritionController::visualizzaPiano/
        // assegnazioniCliente erano già completamente implementati (creazione,
        // modifica e assegnazione piani da parte del Nutrizionista) ma mai
        // esposti via HTTP: mancava solo questo endpoint di lettura lato Cliente.
        //
        // Nessun endpoint "aderenza": lo schema non ha una tabella di log dei
        // pasti effettivamente consumati (solo il piano prescritto), quindi
        // un'"aderenza" del cliente al piano non è un dato calcolabile onestamente
        // — a differenza di /api/workout/sessione-oggi, dove le sessioni
        // registrate sono un log reale di quanto svolto.
        // =====================================================================

        svr.Get("/api/nutrition/piano-attivo", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto& session = SessionManager::instance().currentSession();

                const auto assegnazioni = nutrition.assegnazioniCliente(session.id);
                std::optional<AssegnazionePianoRecord> attiva;
                for (const auto& a : assegnazioni) {
                    if (a.stato == "attivo") { attiva = a; break; }
                }

                if (!attiva.has_value()) {
                    rs.set_content(Value(nullptr).dump(), "application/json");
                    return;
                }

                const auto dettaglio = nutrition.visualizzaPiano(attiva->idPiano);
                if (!dettaglio.has_value()) {
                    // Assegnazione presente ma piano non trovato/non visibile
                    // (caso limite: piano cancellato dopo l'assegnazione).
                    rs.set_content(Value(nullptr).dump(), "application/json");
                    return;
                }

                json::Array pastiArr;
                pastiArr.reserve(dettaglio->pasti.size());
                for (const auto& p : dettaglio->pasti) pastiArr.push_back(jsonFromPastoRecord(p));

                rs.set_content(Value::object({
                    {"piano",        jsonFromPianoRecord(dettaglio->record)},
                    {"pasti",        Value::array(std::move(pastiArr))},
                    {"assegnazione", jsonFromAssegnazionePianoRecord(*attiva)},
                }).dump(), "application/json");
            });
        });

        // AGGIUNTA: stesso bug/fix di /api/trainer/clienti sopra, versione
        // Nutrizionista — dashboard-nutrizionista.js chiamava già questo
        // endpoint (loadClientsFromServer()) ma non era mai stato cablato.
        svr.Get("/api/nutrizionista/clienti", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto& session = SessionManager::instance().currentSession();
                const auto lista = nutrition.assegnazioniDelNutrizionista(session.id);
                json::Array arr;
                arr.reserve(lista.size());
                for (const auto& a : lista) arr.push_back(jsonFromAssegnazionePianoRecord(a));
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // =====================================================================
        // PROFILO (pagina Profilo di gui/dashboard-cliente.html — esercita
        // UserController::modificaAnagrafica/modificaProfiloCliente, mai
        // esposti via HTTP finora, più AuthController::cambiaPassword sopra)
        // =====================================================================

        svr.Get("/api/profilo/me", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                if (!auth.isAuthenticated()) {
                    rs.status = 401;
                    rs.set_content(Value::object({{"message", Value("Nessuna sessione attiva.")}}).dump(),
                                  "application/json");
                    return;
                }
                const auto& session = SessionManager::instance().currentSession();

                const auto utente = users.trovaPerId(session.id);
                if (!utente.has_value())
                    throw std::runtime_error("Utente di sessione non trovato nel database.");

                std::optional<ProfiloClienteRecord> profilo;
                if (session.isCliente()) profilo = users.profiloCliente(session.id);

                rs.set_content(jsonFromProfiloCliente(*utente, profilo).dump(), "application/json");
            });
        });

        svr.Post("/api/profilo/anagrafica", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                const auto& session = SessionManager::instance().currentSession();

                // PATCH semantics: un campo compare nell'input solo se non
                // vuoto nel body (stesso pattern di "note"/"commento" negli
                // altri endpoint POST di questo file).
                ModificaAnagraficaInput input;
                if (!body.getString("nome").empty())     input.nome     = body.getString("nome");
                if (!body.getString("cognome").empty())  input.cognome  = body.getString("cognome");
                if (!body.getString("email").empty())    input.email    = body.getString("email");
                if (!body.getString("username").empty()) input.username = body.getString("username");

                users.modificaAnagrafica(session.id, input);

                rs.set_content(Value::object({{"message", Value("Dati account aggiornati.")}}).dump(),
                              "application/json");
            });
        });

        svr.Post("/api/profilo/dati-fisici", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const Value body = parseBody(rq);
                const auto& session = SessionManager::instance().currentSession();

                ProfiloClienteRecord profilo;
                if (!body.getString("dataNascita").empty())
                    profilo.dataNascita = body.getString("dataNascita");
                if (!body.getString("sesso").empty())
                    profilo.sesso = body.getString("sesso");
                if (body.has("altezzaCm") && body.at("altezzaCm").type() == json::Type::Number)
                    profilo.altezzaCm = body.getDouble("altezzaCm");
                if (body.has("pesoInizialeKg") && body.at("pesoInizialeKg").type() == json::Type::Number)
                    profilo.pesoInizialeKg = body.getDouble("pesoInizialeKg");
                if (body.has("idObiettivo") && body.at("idObiettivo").type() == json::Type::Number)
                    profilo.idObiettivo = body.getInt("idObiettivo");
                if (!body.getString("noteMediche").empty())
                    profilo.noteMediche = body.getString("noteMediche");

                users.modificaProfiloCliente(session.id, profilo);

                rs.set_content(Value::object({{"message", Value("Dati fisici aggiornati.")}}).dump(),
                              "application/json");
            });
        });

        // Tabella di lookup 'obiettivi' (id, nome, descrizione): popola la
        // dropdown "Obiettivo" del form Dati fisici. Nessun Controller la
        // espone (WorkoutController la consuma solo internamente via JOIN
        // per i programmi di allenamento — vedi id_obiettivo/nomeObiettivo
        // in WorkoutRecord): stesso pattern di query diretta già usato da
        // GET /api/auth/check per una tabella di sola lettura senza RBAC
        // per-utente (è un catalogo pubblico, non un dato personale).
        svr.Get("/api/obiettivi", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request&, httplib::Response& rs) {
                const auto rows = db.query(
                    "SELECT id, nome, descrizione FROM obiettivi ORDER BY nome", {});
                json::Array arr;
                arr.reserve(rows.size());
                for (const auto& row : rows) {
                    arr.push_back(Value::object({
                        {"id",          Value(std::atoi(row.at("id").c_str()))},
                        {"nome",        Value(row.at("nome"))},
                        {"descrizione", row.count("descrizione") && !row.at("descrizione").empty()
                                            ? Value(row.at("descrizione")) : Value(nullptr)},
                    }));
                }
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // =====================================================================
        // ADMIN (EXT-09 — scaffolding v1.0, sola lettura)
        // =====================================================================

        svr.Get("/api/admin/utenti", [&](const httplib::Request& req, httplib::Response& res) {
            handle(req, res, [&](const httplib::Request& rq, httplib::Response& rs) {
                const std::string ruolo = rq.has_param("ruolo")
                                               ? rq.get_param_value("ruolo") : "cliente";
                const auto lista = users.listaPerRuolo(ruolo);
                json::Array arr;
                arr.reserve(lista.size());
                for (const auto& u : lista) arr.push_back(jsonFromUtenteRecord(u));
                rs.set_content(Value::array(std::move(arr)).dump(), "application/json");
            });
        });

        // =====================================================================
        // STATIC FILES — serve gui/ così com'è (nessuna build step frontend)
        // =====================================================================
        svr.set_mount_point("/", "./gui");

        std::cout << "P-Force server in ascolto su http://localhost:" << port << "\n";
        std::cout << "Endpoint implementati in questa fase: 28/39 (vedi commento in testa a main.cpp)\n";
        PFORCE_LOG_INFO(CTX, "Server avviato", "porta=" + std::to_string(port));

        svr.listen("0.0.0.0", port);

    } catch (const std::exception& ex) {
        std::cerr << "Errore fatale all'avvio: " << ex.what() << "\n";
        return 1;
    }

    return 0;
}

// =============================================================================
// ENDPOINT NON ANCORA CABLATI (11/39) — stesso pattern, da aggiungere
// incrementalmente. Elenco completo per riferimento:
//
//   /api/esercizi/ricerca              /api/nutrizionista/assegna-piano
//   /api/feedback/da-lasciare          /api/nutrizionista/consigli/invia
//   /api/feedback/ricevuti             /api/nutrizionista/consigli/storico
//   /api/nutrizionista/piani           /api/trainer/assegna-programma
//   /api/trainer/programmi             /api/admin/statistiche
//
// (i 6 endpoint /api/workout/programma-attivo, /sessione-oggi,
//  /sessione/avvia, /sessione/salva, /sessione/completa, /sessione/interrompi
//  sono stati cablati in questa fase — vedi sezione "SESSIONI DI ALLENAMENTO"
//  sopra e commento in testa al file — così come /api/nutrition/piano-attivo,
//  vedi sezione "NUTRIZIONE", /api/progressi/elimina (RBAC ampliato dal solo
//  Admin al proprietario), e /api/trainer/clienti + /api/nutrizionista/clienti
//  (bug: mostravano sempre 5/8 clienti demo hardcoded nell'HTML anche per un
//  professionista appena registrato — WorkoutController::assegnazioniDelTrainer/
//  NutritionController::assegnazioniDelNutrizionista sono nuovi metodi, vedi
//  doc-comment nei rispettivi .h). /api/nutrition/aderenza non è più in
//  elenco: non è un dato calcolabile onestamente con lo schema attuale
//  (nessuna tabella di log dei pasti consumati), vedi commento sulla
//  sezione NUTRIZIONE sopra.)
// =============================================================================
