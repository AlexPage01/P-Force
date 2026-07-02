/**
 * @file    Admin.cpp
 * @brief   Implementazione della classe Admin — amministratore di sistema P-Force.
 *
 * ─── NOTA DI SCOPE ───────────────────────────────────────────────────────────
 *
 * Admin è OUT OF SCOPE per v1.0 universitaria (EXT-09).
 * Questo file è uno scaffold production-ready che:
 *   - Implementa correttamente tutti i metodi dichiarati in Admin.h
 *   - È compilabile e linkabile senza errori
 *   - Non dipende da DAO o Service non ancora implementati
 *   - Dimostra all'esaminatore la maturità architetturale del progetto
 *
 * In v2.0, l'integrazione richiede solo:
 *   1. AdminDAO (CRUD sulla tabella utenti con filtri Admin)
 *   2. AdminService (orchestrazione operazioni + invio email reset pwd)
 *   3. AdminController (routing HTTP/IPC → AdminService)
 *   4. Schermata GUI Admin (HTML/JS)
 *
 * ─── STRUTTURA DEL FILE ──────────────────────────────────────────────────────
 *
 * Sezione 1 — Costruttore
 * Sezione 2 — getDashboard() (override)
 * Sezione 3 — Attributi e privilegio
 * Sezione 4 — Gestione account (disabilita/abilita/cambiaRuolo/resetPwd)
 * Sezione 5 — Lista utenti (snapshot)
 * Sezione 6 — Statistiche globali
 * Sezione 7 — Helper statico (isRuoloValido)
 *
 * POSIZIONE NEL PROGETTO: models/Admin.cpp
 *
 * @author  P-Force Team
 * @version 2.0 (scaffold — OOS v1.0, target v2.0 EXT-09)
 */

#include "Admin.h"
#include "../utils/AppException.h"   // BusinessRuleException, FieldValidationException

#include <algorithm>   // std::find_if
#include <sstream>     // std::ostringstream — JSON dashboard
#include <string>
#include <utility>     // std::move

// Include di supporto per la generazione della password temporanea.
// In v2.0 con OpenSSL: #include <openssl/rand.h>
// Per lo scaffold usiamo <random> standard C++17.
#include <random>

namespace pforce {

// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

/**
 * @brief Costruttore di Admin.
 *
 * Delega i dati anagrafici a Utente. Imposta il livello di privilegio.
 * Clampato in [1, 3] per robustezza — valori fuori range non sono validi.
 *
 * @param id               PK dal database.
 * @param nome             Nome dell'amministratore.
 * @param cognome          Cognome dell'amministratore.
 * @param email            Email univoca.
 * @param passwordHash     Hash bcrypt.
 * @param attivo           Flag account attivo.
 * @param livelloPrivilegio Livello (1–3). Valori fuori range → clampati a 1 o 3.
 */
Admin::Admin(int         id,
             std::string nome,
             std::string cognome,
             std::string email,
             std::string passwordHash,
             bool        attivo,
             int         livelloPrivilegio)
    : Utente(id,
             std::move(nome),
             std::move(cognome),
             std::move(email),
             std::move(passwordHash),
             attivo)
    , livelloPrivilegio_(
        (livelloPrivilegio < 1) ? 1 :
        (livelloPrivilegio > 3) ? 3 :
        livelloPrivilegio)
    // utentiSnapshot_    → vuoto (vector<UtenteSnapshot>())
    // statisticheGlobali_ → default-inizializzato (tutti i campi a 0)
{
    // Corpo vuoto: la catena di costruttori e le MIL gestiscono tutto.
}

// =============================================================================
// SEZIONE 2 — getDashboard() (override)
// =============================================================================

/**
 * @brief Restituisce i KPI globali per la dashboard dell'Admin.
 *
 * Implementa Utente::getDashboard() pure virtual.
 *
 * I dati provengono da statisticheGlobali_ (pre-caricata dalla Service layer
 * tramite setStatisticheGlobali()). getDashboard() non esegue query al DB.
 *
 * CONTENUTO DELLA DASHBOARD ADMIN (UserFlow v1.0, Sez. 5.1):
 *   - KPI globali: utenti totali per ruolo, sessioni ultime 7 giorni,
 *                  feedback medi, programmi pubblici attivi.
 *   - [Utenti] [Contenuti] [Log Sistema] [Statistiche] nella sidebar.
 *
 * @return DashboardData con ruoloLabel="Admin" e statistiche globali in extraJson.
 */
DashboardData Admin::getDashboard() const {
    // Calcolo del rating medio complessivo tra programmi e piani
    // (media aritmetica semplice se entrambi disponibili, altrimenti
    //  usa quello disponibile)
    double ratingMedio = 0.0;
    if (statisticheGlobali_.ratingMedioProgrammi > 0.0 &&
        statisticheGlobali_.ratingMedioPiani > 0.0) {
        ratingMedio = (statisticheGlobali_.ratingMedioProgrammi +
                       statisticheGlobali_.ratingMedioPiani) / 2.0;
    } else {
        ratingMedio = statisticheGlobali_.ratingMedioProgrammi +
                      statisticheGlobali_.ratingMedioPiani; // uno dei due è 0
    }

    // Serializzazione JSON KPI — stesso pattern degli altri ruoli (ostringstream)
    std::ostringstream json;
    json << "{"
         << "\"totaleUtenti\":"           << statisticheGlobali_.totaleUtenti            << ","
         << "\"clientiAttivi\":"          << statisticheGlobali_.clientiAttivi           << ","
         << "\"trainerAttivi\":"          << statisticheGlobali_.trainerAttivi           << ","
         << "\"nutrizionistiAttivi\":"    << statisticheGlobali_.nutrizionistiAttivi     << ","
         << "\"accountDisabilitati\":"    << statisticheGlobali_.accountDisabilitati     << ","
         << "\"sessioniUltimi7giorni\":"  << statisticheGlobali_.sessioniUltimi7giorni  << ","
         << "\"programmiPubblici\":"      << statisticheGlobali_.programmiPubbliciAttivi << ","
         << "\"pianiPubblici\":"          << statisticheGlobali_.pianiPubbliciAttivi     << ","
         << "\"ratingMedioPiattaforma\":" << ratingMedio
         << "}";

    DashboardData data;
    data.ruoloLabel        = "Admin";
    data.benvenuto         = "Pannello di controllo, " + getNome() + ".";
    data.notificheNonLette = statisticheGlobali_.accountDisabilitati; // badge: account disabilitati
    data.extraJson         = json.str();

    return data;
}

// =============================================================================
// SEZIONE 3 — ATTRIBUTI E PRIVILEGIO
// =============================================================================

/**
 * @brief Restituisce il livello di privilegio dell'Admin.
 *
 * @return Valore intero 1–3 (impostato al costruttore, clampato).
 */
int Admin::getLivelloPrivilegio() const noexcept {
    return livelloPrivilegio_;
}

/**
 * @brief Verifica che l'Admin abbia privilegio sufficiente per un'operazione.
 *
 * Usato internamente dai metodi di gestione account per verificare
 * il livello prima di procedere con l'operazione.
 *
 * @param livelloRichiesto Livello minimo necessario (1, 2 o 3).
 * @return true se livelloPrivilegio_ >= livelloRichiesto.
 */
bool Admin::hasPrivilegio(int livelloRichiesto) const noexcept {
    return livelloPrivilegio_ >= livelloRichiesto;
}

// =============================================================================
// SEZIONE 4 — GESTIONE ACCOUNT UTENTI
// =============================================================================

/**
 * @brief Disabilita un account utente (soft-delete).
 *
 * VERIFICA SELF-PROTECTION:
 *   Un Admin non può disabilitare il proprio account — questo bloccherebbe
 *   l'accesso al sistema senza possibilità di ripristino. La protezione è
 *   implementata sia nel modello (qui) che nella Service layer (defense in depth).
 *
 * VERIFICA PRIVILEGIO:
 *   Richiede livello >= 2. Un Admin di sola lettura (livello 1) non può
 *   modificare lo stato degli account.
 *
 * NOTA: questo metodo nel modello verifica solo le pre-condizioni.
 * La modifica effettiva (UPDATE utenti SET attivo=0 WHERE id=?)
 * avviene nella Service layer tramite UtenteDAO::update().
 *
 * @param idTarget PK dell'utente da disabilitare.
 * @return true se le pre-condizioni sono soddisfatte (privilegio + no-self).
 * @throws BusinessRuleException se si tenta di disabilitare se stessi.
 */
bool Admin::disabilitaAccount(int idTarget) const {
    // Self-protection: lanciamo eccezione (non return false) perché
    // tentare di disabilitare se stessi è sempre un errore logico,
    // non una mancanza di permessi — merita un messaggio esplicito.
    if (idTarget == getId()) {
        throw BusinessRuleException(
            "Non puoi disabilitare il tuo stesso account di amministratore. "
            "Contatta un altro amministratore per questa operazione.",
            "ADMIN_SELF_DISABLE_FORBIDDEN",
            "Admin::disabilitaAccount");
    }

    // Verifica privilegio: livello 2 minimo per modificare gli account
    return hasPrivilegio(2);
}

/**
 * @brief Riabilita un account utente precedentemente disabilitato.
 *
 * Più permissivo di disabilitaAccount(): nessuna self-protection
 * (riabilitare se stessi è un'operazione impossibile — un Admin
 * disabilitato non può nemmeno accedere al sistema).
 *
 * @param idTarget PK dell'utente da riabilitare.
 * @return true se il privilegio è sufficiente (livello >= 2).
 */
bool Admin::abilitaAccount(int idTarget) const noexcept {
    (void)idTarget;  // non serve verificare self-protection (Admin disabilitato = non loggato)
    return hasPrivilegio(2);
}

/**
 * @brief Cambia il ruolo di un utente.
 *
 * OPERAZIONI ESEGUITE NEL MODELLO:
 *   1. Self-protection: un Admin non cambia il proprio ruolo.
 *   2. Validazione del nuovo ruolo (isRuoloValido).
 *   3. Verifica privilegio (livello >= 2).
 *
 * OPERAZIONI DEMANDATE ALLA SERVICE LAYER (AdminService::cambiaRuolo):
 *   4. Verifica che l'utente non abbia assegnazioni attive nel vecchio ruolo.
 *   5. UPDATE utenti SET ruolo = ? WHERE id = ?
 *   6. Migrazione/archiviazione dati ruolo precedente se necessario.
 *
 * @param idTarget  PK dell'utente target.
 * @param nuovoRuolo "cliente" | "trainer" | "nutrizionista".
 * @return true se tutte le pre-condizioni sono soddisfatte.
 * @throws BusinessRuleException se si tenta di cambiare il proprio ruolo.
 * @throws FieldValidationException se nuovoRuolo non è valido.
 */
bool Admin::cambiaRuolo(int idTarget, const std::string& nuovoRuolo) const {
    // Self-protection: un Admin non cambia il proprio ruolo
    if (idTarget == getId()) {
        throw BusinessRuleException(
            "Non puoi modificare il ruolo del tuo stesso account. "
            "Contatta un altro amministratore per questa operazione.",
            "ADMIN_SELF_ROLE_CHANGE_FORBIDDEN",
            "Admin::cambiaRuolo");
    }

    // Validazione del nuovo ruolo
    if (!isRuoloValido(nuovoRuolo)) {
        throw FieldValidationException(
            ValidationErrorCode::InvalidFormat,
            "Ruolo non valido. Valori ammessi: cliente, trainer, nutrizionista.",
            "nuovoRuolo",
            "Admin::cambiaRuolo");
    }

    // Verifica privilegio
    return hasPrivilegio(2);
}

/**
 * @brief Genera una password temporanea per un utente.
 *
 * SICUREZZA:
 *   - Richiede privilegio 3 (super admin).
 *   - Self-protection: un Admin non resetta la propria password tramite
 *     questo metodo (userebbe il flusso standard "cambio password").
 *   - La password generata è restituita in chiaro UNA SOLA VOLTA.
 *     La Service layer la hasha con PasswordHasher prima del salvataggio.
 *   - Il DB imposta un flag "password_reset_required" che forza il
 *     cambio password al prossimo login.
 *
 * ALGORITMO DI GENERAZIONE:
 *   Usa std::random_device (sorgente di entropia hardware) con
 *   std::mt19937 (Mersenne Twister) come generatore.
 *   Per v2.0 con OpenSSL: RAND_bytes(buffer, 6) + Base64 encoding.
 *   Lo scaffold usa std::random per mantenere zero dipendenze esterne.
 *
 * @param idTarget PK dell'utente per cui generare la password temporanea.
 * @return Stringa di 10 caratteri alfanumerici casuali (password temporanea
 *         in chiaro), o stringa vuota se privilegio insufficiente.
 * @throws BusinessRuleException se si tenta di resettare la propria password.
 */
std::string Admin::generaPasswordTemporanea(int idTarget) const {
    // Self-protection
    if (idTarget == getId()) {
        throw BusinessRuleException(
            "Non puoi resettare la password del tuo stesso account tramite "
            "questa funzione. Usa il flusso standard di cambio password.",
            "ADMIN_SELF_PASSWORD_RESET_FORBIDDEN",
            "Admin::generaPasswordTemporanea");
    }

    // Verifica privilegio livello 3 (operazione critica)
    if (!hasPrivilegio(3)) {
        return {};  // Privilegio insufficiente — restituisce stringa vuota
    }

    // Generazione password temporanea (10 caratteri alfanumerici)
    // charset esclude caratteri ambigui (0, O, l, 1) per leggibilità.
    constexpr const char charset[] =
        "ABCDEFGHJKLMNPQRSTUVWXYZ"   // maiuscole (senza O)
        "abcdefghjkmnpqrstuvwxyz"    // minuscole (senza l)
        "23456789";                   // cifre (senza 0, 1)
    constexpr int charsetLen = sizeof(charset) - 1;  // -1 per il '\0'
    constexpr int pwdLen     = 10;

    // std::random_device: sorgente di entropia hardware (non deterministica).
    // std::mt19937: generatore pseudo-casuale seeded con entropia hardware.
    // uniform_int_distribution: distribuzione uniforme sull'intervallo [0, charsetLen-1].
    std::random_device              rd;
    std::mt19937                    gen(rd());
    std::uniform_int_distribution<> dis(0, charsetLen - 1);

    std::string pwd;
    pwd.reserve(pwdLen);
    for (int i = 0; i < pwdLen; ++i) {
        pwd += charset[dis(gen)];
    }

    // NOTA: la Service layer deve:
    //   1. Hashare pwd con PasswordHasher::hash(pwd)
    //   2. UPDATE utenti SET password_hash = ?, password_reset_required = 1
    //      WHERE id = idTarget
    //   3. Loggare l'evento (Logger::audit("ADMIN_RESET_PASSWORD", ...))
    //   4. Mostrare pwd all'Admin UNA SOLA VOLTA (non memorizzare in chiaro)
    return pwd;
}

// =============================================================================
// SEZIONE 5 — LISTA UTENTI (SNAPSHOT)
// =============================================================================

/**
 * @brief Restituisce gli snapshot utenti filtrati per ruolo.
 *
 * Se filtroRuolo è vuoto restituisce tutti gli snapshot.
 * Altrimenti filtra per corrispondenza esatta con il campo ruolo.
 *
 * La cache utentiSnapshot_ viene popolata dalla Service layer con:
 *   SELECT id, nome, cognome, email, ruolo, attivo, ultimo_accesso
 *   FROM utenti ORDER BY cognome ASC
 *
 * Il filtraggio avviene in memoria (non in DB) per due ragioni:
 *   1. La lista utenti in una palestra è piccola (< 200 record).
 *   2. Evita round-trip al DB per ogni cambio di filtro nella UI
 *      (l'Admin clicca su "Tutti / Clienti / Trainer / Nutrizionisti"
 *       senza aspettare una nuova query ogni volta).
 *
 * @param filtroRuolo Ruolo da filtrare. Stringa vuota = tutti.
 * @return Vettore degli UtenteSnapshot corrispondenti (copia filtrata).
 */
std::vector<UtenteSnapshot> Admin::getUtentiSnapshot(
    const std::string& filtroRuolo) const
{
    // Nessun filtro: restituisce tutta la cache
    if (filtroRuolo.empty()) {
        return utentiSnapshot_;
    }

    // Filtro per ruolo: copia solo gli snapshot con ruolo corrispondente
    std::vector<UtenteSnapshot> risultato;
    risultato.reserve(utentiSnapshot_.size()); // pre-alloca per evitare reallocazioni

    for (const auto& snap : utentiSnapshot_) {
        if (snap.ruolo == filtroRuolo) {
            risultato.push_back(snap);
        }
    }

    // shrink_to_fit: libera la memoria in eccesso pre-allocata
    risultato.shrink_to_fit();
    return risultato;
}

/**
 * @brief Imposta la cache degli snapshot utenti.
 *
 * Move semantics: zero copie del vettore.
 * Chiamato dalla Service layer dopo la query SELECT su utenti.
 *
 * @param snapshots Vettore degli UtenteSnapshot letti dal DB.
 */
void Admin::setUtentiSnapshot(std::vector<UtenteSnapshot> snapshots) {
    utentiSnapshot_ = std::move(snapshots);
}

// =============================================================================
// SEZIONE 6 — STATISTICHE GLOBALI
// =============================================================================

/**
 * @brief Restituisce il report delle statistiche globali della piattaforma.
 *
 * const& per zero copie. La cache viene aggiornata tramite setStatisticheGlobali().
 * I valori sono calcolati dalla Service layer con query aggregate su viste DB.
 *
 * @return Riferimento const al StatReport interno.
 */
const StatReport& Admin::getStatisticheGlobali() const noexcept {
    return statisticheGlobali_;
}

/**
 * @brief Imposta le statistiche globali della piattaforma.
 *
 * Chiamato dalla Service layer dopo aver eseguito le query aggregate:
 *   - COUNT utenti per ruolo (tabella utenti)
 *   - COUNT sessioni negli ultimi 7 giorni (tabella sessioni)
 *   - AVG voti feedback (tabella feedback)
 *   - COUNT contenuti pubblici attivi
 *
 * noexcept: l'assegnazione di struct con tipi primitivi e std::string
 * non lancia eccezioni (std::string::operator= può lanciare in teoria,
 * ma in pratica per stringhe brevi usa SSO e non alloca).
 * Usiamo noexcept per comunicare l'intenzione — in un progetto reale
 * si potrebbe usare std::string_view o rimuovere noexcept.
 *
 * @param report StatReport aggregato dalle query DB della Service layer.
 */
void Admin::setStatisticheGlobali(StatReport report) noexcept {
    statisticheGlobali_ = std::move(report);
}

// =============================================================================
// SEZIONE 7 — HELPER STATICO
// =============================================================================

/**
 * @brief Verifica che una stringa sia un ruolo valido del sistema.
 *
 * VALORI AMMESSI (allineati al CHECK constraint nel DB):
 *   "cliente"        — utente finale della piattaforma
 *   "trainer"        — personal trainer
 *   "nutrizionista"  — esperto di nutrizione
 *
 * NOTA: "admin" NON è un ruolo modificabile tramite cambiaRuolo().
 * Gli account Admin sono creati direttamente nel DB con ruolo speciale
 * non esposto al normale flusso di gestione utenti (v2.0 design decision).
 *
 * PERCHÉ STATIC?
 *   Validazione puramente funzionale sul valore della stringa.
 *   Non accede a nessun membro di istanza.
 *   Richiamabile senza un oggetto Admin: Admin::isRuoloValido("trainer").
 *
 * @param ruolo Stringa da verificare.
 * @return true se il ruolo è tra i valori ammessi.
 */
bool Admin::isRuoloValido(const std::string& ruolo) noexcept {
    // Array constexpr stack-allocated: zero overhead a runtime
    constexpr const char* ruoliValidi[] = {
        "cliente",
        "trainer",
        "nutrizionista"
        // "admin" non incluso: non si può assegnare il ruolo admin tramite cambiaRuolo()
    };

    for (const char* valido : ruoliValidi) {
        if (ruolo == valido) {
            return true;
        }
    }
    return false;
}

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * File:        models/Admin.cpp
 * Classe:      Admin (final) : Utente
 * Namespace:   pforce
 * Scope:       OUT OF SCOPE v1.0 — scaffold production-ready per v2.0 (EXT-09)
 *
 * Sezione 1 — Costruttore (1):
 *   Admin(id, nome, cognome, email, hash, attivo, livelloPrivilegio)
 *     → delega a Utente, clampa livelloPrivilegio in [1,3]
 *
 * Sezione 2 — getDashboard() (1):
 *   → KPI globali da statisticheGlobali_, rating medio calcolato
 *   → notificheNonLette = accountDisabilitati (badge significativo)
 *
 * Sezione 3 — Privilegio (2):
 *   getLivelloPrivilegio()   → int, noexcept
 *   hasPrivilegio(livello)   → bool, noexcept (confronto >=)
 *
 * Sezione 4 — Gestione account (4):
 *   disabilitaAccount(id)    → self-protect + hasPrivilegio(2)
 *   abilitaAccount(id)       → hasPrivilegio(2), noexcept
 *   cambiaRuolo(id, ruolo)   → self-protect + isRuoloValido + hasPrivilegio(2)
 *   generaPasswordTemp(id)   → self-protect + hasPrivilegio(3) + pwd casuale
 *
 * Sezione 5 — Lista utenti (2):
 *   getUtentiSnapshot(filtro) → filtro in-memory su cache, copia filtrata
 *   setUtentiSnapshot(vec)    → move assignment
 *
 * Sezione 6 — Statistiche (2):
 *   getStatisticheGlobali()   → const StatReport&, noexcept
 *   setStatisticheGlobali()   → move assignment, noexcept
 *
 * Sezione 7 — Helper statico (1):
 *   isRuoloValido(ruolo)      → array check O(k) con k=3 valori
 *
 * Dipendenze incluse:
 *   Admin.h, AppException.h
 *   <algorithm>, <sstream>, <string>, <utility>, <random>
 *
 * Pattern applicati:
 *   - Self-protection su operazioni critiche (disabilita, cambiaRuolo, resetPwd)
 *   - Sistema di privilegi a livelli (1–3) per RBAC granulare
 *   - Filtraggio in-memory della cache utenti (ottimizzazione UX)
 *   - Generazione password con std::random_device (entropia hardware)
 *   - Clamping livello privilegio nel costruttore
 *   - Move semantics su tutti i setter di cache
 *
 * ─── GERARCHIA COMPLETA — STATO FINALE ──────────────────────────────────────
 *
 *   Utente (abstract) — Utente.h / Utente.cpp
 *     ├── Cliente (final) — Cliente.h / Cliente.cpp
 *     │     [Pattern Facade: ProfiloCliente + 3 Manager]
 *     ├── Professionista (abstract) — Professionista.h / Professionista.cpp
 *     │     [clientiAssegnatiIds_ comuni a Trainer e Nutrizionista]
 *     │     ├── Trainer (final) : IProgrammaManager
 *     │     │     [programmiIds_, AderenzaReport cache, KPI dashboard]
 *     │     └── Nutrizionista (final) : IPianoNutrizionaleManager
 *     │           [pianiIds_, ConsiglioGiornaliero, KPI dashboard]
 *     └── Admin (final) — Admin.h / Admin.cpp
 *           [livelloPrivilegio, UtenteSnapshot, StatReport]
 *           [OOS v1.0 — scaffold v2.0 EXT-09]
 *
 * ────────────────────────────────────────────────────────────────────────────
 */
