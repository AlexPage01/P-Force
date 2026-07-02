/**
 * @file    Trainer.cpp
 * @brief   Implementazione della classe Trainer — personal trainer di P-Force.
 *
 * ─── STRUTTURA DEL FILE ──────────────────────────────────────────────────────
 *
 * Sezione 1 — Costruttore
 * Sezione 2 — Override pure virtual (getSpecializzazione, getDashboard)
 * Sezione 3 — Implementazione IProgrammaManager (4 metodi)
 * Sezione 4 — Gestione libreria programmi (aggiungi/rimuovi/set/has)
 * Sezione 5 — Monitoring clienti (aderenza)
 * Sezione 6 — KPI dashboard setters
 *
 * POSIZIONE NEL PROGETTO: models/Trainer.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Trainer.h"
#include "../utils/AppException.h"   // BusinessRuleException, FieldValidationException

#include <algorithm>   // std::find, std::remove
#include <sstream>     // std::ostringstream — serializzazione JSON dashboard
#include <stdexcept>   // std::invalid_argument
#include <utility>     // std::move

namespace pforce {

// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

/**
 * @brief Costruttore di Trainer.
 *
 * Catena di delega verso il basso:
 *   Trainer → Professionista → Utente
 *
 * Ogni livello inizializza i propri attributi e delega il resto alla base.
 * Trainer aggiunge solo specializzazione_ agli attributi già gestiti
 * da Professionista (clientiAssegnatiIds_) e Utente (id_, nome_, ...).
 *
 * @param id              PK dal database.
 * @param nome            Nome del trainer.
 * @param cognome         Cognome del trainer.
 * @param email           Email univoca.
 * @param passwordHash    Hash bcrypt.
 * @param attivo          Flag account attivo.
 * @param specializzazione Specializzazione professionale (default: "Personal Trainer").
 */
Trainer::Trainer(int         id,
                 std::string nome,
                 std::string cognome,
                 std::string email,
                 std::string passwordHash,
                 bool        attivo,
                 std::string specializzazione)
    : Professionista(id,
                     std::move(nome),
                     std::move(cognome),
                     std::move(email),
                     std::move(passwordHash),
                     attivo)
    , specializzazione_(std::move(specializzazione))
    // programmiIds_      → inizializzato vuoto da vector<int>()
    // aderenzaReports_   → inizializzato vuoto da vector<AderenzaReport>()
    // sessioniSettimana_ → inizializzato a 0 (in-class initializer)
    // aderenzaMedia_     → inizializzato a 0.0 (in-class initializer)
    // programmiPubblici_ → inizializzato a 0 (in-class initializer)
{
    // Corpo vuoto: la catena di costruttori gestisce tutto.
    // La validazione di specializzazione_ non è necessaria qui:
    // una stringa vuota è accettabile (il default "Personal Trainer"
    // garantisce un valore sensato in assenza di input specifico).
}

// =============================================================================
// SEZIONE 2 — OVERRIDE PURE VIRTUAL
// =============================================================================

/**
 * @brief Restituisce la specializzazione professionale del Trainer.
 *
 * Implementa Professionista::getSpecializzazione() pure virtual.
 *
 * PERCHÉ QUESTO METODO ESISTE (vs dynamic_cast):
 *   Un Controller che vuole mostrare "Personal Trainer" nel badge UI
 *   potrebbe fare dynamic_cast<Trainer*>(utente.get()) e poi accedere
 *   a una proprietà specifica — ma questo viola OCP e richiede che
 *   il Controller conosca i tipi concreti della gerarchia.
 *
 *   Con getSpecializzazione() virtual, il Controller chiama semplicemente
 *   professionista->getSpecializzazione() e ottiene la stringa corretta
 *   indipendentemente dal tipo concreto (Trainer o Nutrizionista).
 *   Zero cast, zero dipendenze dai tipi concreti nel Controller.
 *
 * @return Specializzazione impostata al costruttore (es. "Personal Trainer").
 */
std::string Trainer::getSpecializzazione() const {
    return specializzazione_;
}

/**
 * @brief Restituisce i KPI della dashboard del Trainer.
 *
 * Implementa Utente::getDashboard() pure virtual.
 *
 * I valori per i KPI (sessioniSettimana_, aderenzaMedia_, ecc.) sono stati
 * pre-caricati dalla Service layer tramite i setter dedicati (Sezione 6).
 * getDashboard() è quindi una funzione di sola lettura che assembla
 * i dati già disponibili — non esegue query al DB.
 *
 * RESPONSABILITÀ DELLA SERVICE LAYER (prima di chiamare getDashboard()):
 *   trainerService.preparaDashboard(trainer):
 *     1. Conta sessioni questa settimana (vista v_sessioni_settimana)
 *     2. Calcola aderenza media dai clienti assegnati
 *     3. Conta programmi pubblici
 *     4. Chiama trainer.setSessioniSettimana(n)
 *                   .setAderenzaMedia(pct)
 *                   .setProgrammiPubblici(n)
 *
 * @return DashboardData con ruoloLabel="Trainer" e KPI in extraJson.
 */
DashboardData Trainer::getDashboard() const {
    // ── Serializzazione JSON manuale dei KPI ──────────────────────────────
    // Stesso approccio di Cliente::getDashboard(): ostringstream senza
    // dipendenze da librerie JSON esterne.
    std::ostringstream json;
    json << "{"
         << "\"clientiAttivi\":"     << getNumeroClientiAssegnati() << ","
         << "\"sessioniSettimana\":" << sessioniSettimana_          << ","
         << "\"aderenzaMedia\":"     << aderenzaMedia_              << ","
         << "\"programmiCreati\":"   << getNumeroProgrammi()        << ","
         << "\"programmiPubblici\":" << programmiPubblici_
         << "}";

    // ── Costruzione DashboardData ─────────────────────────────────────────
    DashboardData data;
    data.ruoloLabel        = "Trainer";
    data.benvenuto         = "Ciao, " + getNome() + "!";
    data.notificheNonLette = 0;  // Le notifiche Trainer saranno implementate in EXT-03
    data.extraJson         = json.str();

    return data;
}

// =============================================================================
// SEZIONE 3 — IMPLEMENTAZIONE IProgrammaManager
// =============================================================================

/**
 * @brief Crea un nuovo programma nella libreria del Trainer.
 *
 * NOTA ARCHITETTURALE IMPORTANTE:
 *   Questo metodo NON persiste nel DB. Il flusso completo è:
 *
 *   Controller → TrainerService::creaProgramma(trainer, titolo, ...) {
 *     1. Valida input (Validator)
 *     2. Chiama trainer.creaProgramma(titolo, ...) → verifica ownership, prepara
 *     3. ProgrammaDAO::insert(dati) → restituisce id reale dal DB
 *     4. trainer.aggiungiProgramma(nuovoId) → aggiorna la lista in memoria
 *     5. return nuovoId
 *   }
 *
 *   Il metodo del modello restituisce 0 (transient): l'id definitivo
 *   viene assegnato dal DB e impostato tramite aggiungiProgramma().
 *
 * @param titolo      Titolo del programma.
 * @param idObiettivo FK su tabella obiettivi.
 * @param livello     Livello di difficoltà.
 * @param descrizione Descrizione opzionale.
 * @param isPublic    Visibilità nel catalogo pubblico.
 * @return 0 (l'id definitivo sarà assegnato dal DB).
 * @throws FieldValidationException se titolo è vuoto.
 * @throws FieldValidationException se livello non è valido.
 */
int Trainer::creaProgramma(const std::string& titolo,
                           int                idObiettivo,
                           const std::string& livello,
                           const std::string& descrizione,
                           bool               isPublic) {
    // Validazione difensiva nel modello.
    // La validazione completa (lunghezza, caratteri speciali) è in TrainerService.
    if (titolo.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "Il titolo del programma non può essere vuoto.",
            "titolo",
            "Trainer::creaProgramma");
    }

    // Verifica che il livello sia uno dei valori ammessi dal DB
    // (CHECK constraint: 'principiante' | 'intermedio' | 'avanzato')
    if (livello != "principiante" &&
        livello != "intermedio"   &&
        livello != "avanzato") {
        throw FieldValidationException(
            ValidationErrorCode::InvalidFormat,
            "Livello non valido. Valori ammessi: principiante, intermedio, avanzato.",
            "livello",
            "Trainer::creaProgramma");
    }

    // Il programma verrà persistito dalla Service layer tramite DAO.
    // Restituiamo 0: l'id reale sarà impostato con aggiungiProgramma()
    // dopo la risposta del DB (sqlite3_last_insert_rowid).
    // L'idObiettivo e isPublic sono parametri passati al DAO, non memorizzati qui.
    // Il modello tiene solo gli id, non i dettagli completi dei programmi.
    (void)idObiettivo;  // usato dal DAO, non dal modello
    (void)descrizione;  // usato dal DAO, non dal modello
    (void)isPublic;     // usato dal DAO, non dal modello

    return 0;  // id transient — il DAO assegnerà quello reale
}

/**
 * @brief Modifica un programma nella libreria del Trainer.
 *
 * Verifica che il Trainer sia proprietario del programma prima di
 * consentire la modifica. La modifica effettiva dei campi nel DB
 * avviene nella Service layer tramite ProgrammaDAO::update().
 *
 * @param idProgramma  PK del programma da modificare.
 * @param nuovoTitolo  Nuovo titolo (vuoto = non modificare).
 * @param nuovoLivello Nuovo livello (vuoto = non modificare).
 * @param nuovaDesc    Nuova descrizione (vuoto = non modificare).
 * @return true se il Trainer è proprietario, false altrimenti.
 */
bool Trainer::modificaProgramma(int                idProgramma,
                                const std::string& nuovoTitolo,
                                const std::string& nuovoLivello,
                                const std::string& nuovaDesc) {
    // Verifica ownership: il Trainer può modificare solo i propri programmi.
    // Questo è un controllo di sicurezza del modello — la Service layer
    // deve fare la stessa verifica tramite query DB (defense in depth).
    if (!haProgramma(idProgramma)) {
        return false;  // Non è un errore: il Controller mostra "Non autorizzato"
    }

    // Validazione del livello se fornito
    if (!nuovoLivello.empty()       &&
        nuovoLivello != "principiante" &&
        nuovoLivello != "intermedio"   &&
        nuovoLivello != "avanzato") {
        throw FieldValidationException(
            ValidationErrorCode::InvalidFormat,
            "Livello non valido. Valori ammessi: principiante, intermedio, avanzato.",
            "livello",
            "Trainer::modificaProgramma");
    }

    // I parametri nuovoTitolo, nuovoLivello, nuovaDesc sono passati al DAO
    // dalla Service layer. Il modello non tiene una copia in memoria dei
    // dettagli del programma — solo gli id.
    (void)nuovoTitolo;
    (void)nuovaDesc;

    return true;  // ownership verificata — la Service layer procede con il DAO
}

/**
 * @brief Elimina un programma dalla libreria del Trainer.
 *
 * Verifica ownership e rimuove l'id dalla lista locale.
 * La cancellazione fisica dal DB (DELETE su programmi_allenamento)
 * avviene nella Service layer tramite ProgrammaDAO::remove().
 *
 * PRE-CONDIZIONE (verificata dalla Service layer, NON qui):
 *   Il programma non deve avere assegnazioni attive (stato='attivo').
 *   Se la pre-condizione non è rispettata, il DB solleverà un constraint
 *   error catturato dal DatabaseManager come DbConstraintException.
 *
 * @param idProgramma PK del programma da eliminare.
 * @return true se il programma era di proprietà del Trainer, false altrimenti.
 */
bool Trainer::eliminaProgramma(int idProgramma) {
    if (!haProgramma(idProgramma)) {
        return false;
    }

    // Rimuovi l'id dalla lista locale — Erase-Remove idiom (C++17)
    rimuoviProgramma(idProgramma);

    return true;
}

/**
 * @brief Assegna un programma a un cliente assegnato.
 *
 * Esegue due verifiche di ownership:
 *   1. Il cliente deve essere assegnato a questo Trainer (clientiAssegnatiIds_).
 *   2. Il programma deve appartenere a questo Trainer (programmiIds_).
 *
 * La persistenza dell'assegnazione (INSERT in assegnazioni_programmi)
 * avviene nella Service layer dopo questa verifica.
 *
 * NOTA SU dataInizio:
 *   Il formato ISO 8601 "YYYY-MM-DD" è il formato atteso dal DB.
 *   La validazione del formato è in Validator (Service layer).
 *   Qui verifichiamo solo che non sia vuota.
 *
 * @param idCliente   PK del cliente.
 * @param idProgramma PK del programma.
 * @param dataInizio  Data inizio assegnazione (ISO 8601).
 * @param note        Note opzionali.
 * @return true se entrambe le verifiche di ownership passano.
 */
bool Trainer::assegnaProgramma(int                idCliente,
                               int                idProgramma,
                               const std::string& dataInizio,
                               const std::string& note) {
    // Verifica 1: il cliente deve essere assegnato a questo Trainer
    if (!hasClienteAssegnato(idCliente)) {
        return false;
    }

    // Verifica 2: il programma deve appartenere a questo Trainer
    if (!haProgramma(idProgramma)) {
        return false;
    }

    // Validazione data
    if (dataInizio.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "La data di inizio assegnazione non può essere vuota.",
            "dataInizio",
            "Trainer::assegnaProgramma");
    }

    // I parametri sono validati — la Service layer procede con l'INSERT
    (void)note;  // passato al DAO dalla Service layer

    return true;
}

// =============================================================================
// SEZIONE 4 — GESTIONE LIBRERIA PROGRAMMI
// =============================================================================

/**
 * @brief Restituisce la lista degli id dei programmi del Trainer.
 *
 * const& per zero copie. Il chiamante non modifica la lista interna.
 */
const std::vector<int>& Trainer::getProgrammiIds() const noexcept {
    return programmiIds_;
}

/**
 * @brief Restituisce il numero di programmi nella libreria.
 *
 * size() su vector è O(1) e noexcept. Cast a int sicuro per quantità realistiche.
 */
int Trainer::getNumeroProgrammi() const noexcept {
    return static_cast<int>(programmiIds_.size());
}

/**
 * @brief Verifica se il Trainer è proprietario di un programma.
 *
 * Ricerca lineare O(n) — accettabile per librerie di dimensione
 * tipica (< 50 programmi per trainer).
 *
 * @param idProgramma PK del programma da cercare.
 * @return true se trovato in programmiIds_.
 */
bool Trainer::haProgramma(int idProgramma) const noexcept {
    return std::find(programmiIds_.cbegin(),
                     programmiIds_.cend(),
                     idProgramma)
           != programmiIds_.cend();
}

/**
 * @brief Aggiunge un programma alla libreria.
 *
 * Idempotente: se il programma è già presente non viene aggiunto.
 * Chiamato dal DAO durante il caricamento o dalla Service layer dopo INSERT.
 *
 * @param idProgramma PK del programma da aggiungere (deve essere > 0).
 * @throws BusinessRuleException se idProgramma <= 0.
 */
void Trainer::aggiungiProgramma(int idProgramma) {
    if (idProgramma <= 0) {
        throw BusinessRuleException(
            "Id programma non valido.",
            "PROGRAMMA_ID_NON_VALIDO",
            "Trainer::aggiungiProgramma");
    }

    // Idempotenza: non aggiungere duplicati
    if (haProgramma(idProgramma)) {
        return;
    }

    programmiIds_.push_back(idProgramma);
}

/**
 * @brief Rimuove un programma dalla libreria.
 *
 * Erase-Remove idiom (C++17). noexcept perché int è trivialmente distruggibile
 * e vector::erase non lancia per tipi triviali.
 *
 * @param idProgramma PK del programma da rimuovere. No-op se non presente.
 */
void Trainer::rimuoviProgramma(int idProgramma) noexcept {
    auto nuovaFine = std::remove(programmiIds_.begin(),
                                 programmiIds_.end(),
                                 idProgramma);
    programmiIds_.erase(nuovaFine, programmiIds_.end());
}

/**
 * @brief Sostituisce l'intera lista dei programmi.
 *
 * Uso esclusivo del DAO durante il caricamento (hydration).
 * Move semantics: zero copie del vettore.
 *
 * @param ids Vettore degli id programmi letti dal DB.
 */
void Trainer::setProgrammiIds(std::vector<int> ids) {
    programmiIds_ = std::move(ids);
}

// =============================================================================
// SEZIONE 5 — MONITORING CLIENTI
// =============================================================================

/**
 * @brief Restituisce il report di aderenza per un cliente specifico.
 *
 * Cerca nella cache aderenzaReports_ (popolata da setAderenzaReports())
 * il report corrispondente all'idCliente richiesto.
 *
 * Restituisce std::nullopt se:
 *   - Il cliente non è assegnato a questo Trainer
 *   - La cache non è stata caricata dalla Service layer
 *
 * COMPLESSITÀ: O(n) sul numero di clienti assegnati.
 *
 * @param idCliente PK del cliente.
 * @return optional<AderenzaReport> con i dati, o nullopt se non trovato.
 */
std::optional<AderenzaReport> Trainer::getAderenzaCliente(int idCliente) const {
    // Cerca il report nella cache
    for (const auto& report : aderenzaReports_) {
        if (report.idCliente == idCliente) {
            return report;  // Copia della struct (struct leggera, copia economica)
        }
    }
    return std::nullopt;  // Cliente non trovato o cache non caricata
}

/**
 * @brief Imposta la cache dei report di aderenza.
 *
 * Chiamato dalla Service layer dopo aver eseguito le query di aderenza.
 * Move semantics: zero copie del vettore di report.
 *
 * @param reports Vettore dei report per tutti i clienti assegnati.
 */
void Trainer::setAderenzaReports(std::vector<AderenzaReport> reports) {
    aderenzaReports_ = std::move(reports);
}

// =============================================================================
// SEZIONE 6 — KPI DASHBOARD SETTERS
// =============================================================================

/**
 * @brief Imposta il numero di sessioni della settimana corrente.
 *
 * Valore aggregato dalla Service layer tramite:
 *   SELECT COUNT(*) FROM sessioni s
 *   JOIN assegnazioni_programmi ap ON s.id_assegnazione = ap.id
 *   WHERE ap.id_trainer = ? AND s.data_inizio >= date('now', 'weekday 0', '-7 days')
 *   AND s.stato = 'completata'
 *
 * @param n Numero di sessioni completate questa settimana.
 */
void Trainer::setSessioniSettimana(int n) noexcept {
    sessioniSettimana_ = (n >= 0) ? n : 0;  // Protezione contro valori negativi
}

/**
 * @brief Imposta l'aderenza media di tutti i clienti.
 *
 * Valore aggregato dalla vista v_aderenza_settimanale filtrata per trainer.
 * Clampata nell'intervallo [0.0, 100.0] per robustezza.
 *
 * @param pct Percentuale di aderenza media (0.0–100.0).
 */
void Trainer::setAderenzaMedia(double pct) noexcept {
    // Clamping difensivo: il DB dovrebbe già garantire valori nel range,
    // ma il modello non si fida ciecamente dei dati ricevuti.
    if      (pct < 0.0)   aderenzaMedia_ = 0.0;
    else if (pct > 100.0) aderenzaMedia_ = 100.0;
    else                  aderenzaMedia_ = pct;
}

/**
 * @brief Imposta il numero di programmi pubblici nel catalogo.
 *
 * Valore aggregato dalla Service layer tramite:
 *   SELECT COUNT(*) FROM programmi_allenamento
 *   WHERE id_trainer = ? AND is_public = 1 AND attivo = 1
 *
 * @param n Numero di programmi visibili nel catalogo pubblico.
 */
void Trainer::setProgrammiPubblici(int n) noexcept {
    programmiPubblici_ = (n >= 0) ? n : 0;
}

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * File:            models/Trainer.cpp
 * Classe:          Trainer (final) : Professionista, IProgrammaManager
 * Namespace:       pforce
 *
 * Sezione 1 — Costruttore (1):
 *   Trainer(id, nome, cognome, email, hash, attivo, specializzazione)
 *     → catena di delega: Trainer → Professionista → Utente
 *
 * Sezione 2 — Override pure virtual (2):
 *   getSpecializzazione()  → specializzazione_ (stringa del costruttore)
 *   getDashboard()         → DashboardData con JSON KPI pre-caricati
 *
 * Sezione 3 — IProgrammaManager (4):
 *   creaProgramma()        → validazione titolo/livello, ritorna 0 (transient)
 *   modificaProgramma()    → verifica ownership, valida livello se fornito
 *   eliminaProgramma()     → verifica ownership, rimuove da programmiIds_
 *   assegnaProgramma()     → verifica cliente + programma ownership
 *
 * Sezione 4 — Gestione programmi (5):
 *   getProgrammiIds()      → const vector<int>&, noexcept
 *   getNumeroProgrammi()   → int, noexcept
 *   haProgramma(id)        → bool, noexcept (std::find O(n))
 *   aggiungiProgramma(id)  → idempotente, lancia su id <= 0
 *   rimuoviProgramma(id)   → Erase-Remove idiom, noexcept
 *   setProgrammiIds(vec)   → move assignment, uso esclusivo DAO
 *
 * Sezione 5 — Monitoring (2):
 *   getAderenzaCliente(id) → optional<AderenzaReport> (ricerca in cache)
 *   setAderenzaReports(v)  → move assignment della cache
 *
 * Sezione 6 — KPI setters (3):
 *   setSessioniSettimana(n) → clampa a >= 0
 *   setAderenzaMedia(pct)   → clampa a [0.0, 100.0]
 *   setProgrammiPubblici(n) → clampa a >= 0
 *
 * Dipendenze incluse:
 *   Trainer.h, AppException.h
 *   <algorithm>, <sstream>, <stdexcept>, <utility>
 *
 * Pattern architetturali applicati:
 *   - Ereditarietà multipla (MI) per mixin interfaccia: Professionista + IProgrammaManager
 *   - Erase-Remove idiom per rimozione sicura da vector
 *   - Verifica ownership nel modello + defense-in-depth nel DB (RBAC)
 *   - Cache dei report di aderenza (caricata lazy dalla Service layer)
 *   - Clamping difensivo sui KPI numerici (valori negativi o > 100)
 *
 * File successivo: models/Nutrizionista.h
 * ────────────────────────────────────────────────────────────────────────────
 */
