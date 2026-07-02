/**
 * @file    Nutrizionista.cpp
 * @brief   Implementazione della classe Nutrizionista — esperto di nutrizione P-Force.
 *
 * ─── STRUTTURA DEL FILE ──────────────────────────────────────────────────────
 *
 * Sezione 1 — Costruttore
 * Sezione 2 — Override pure virtual (getSpecializzazione, getDashboard)
 * Sezione 3 — Implementazione IPianoNutrizionaleManager (4 metodi)
 * Sezione 4 — Gestione libreria piani (aggiungi/rimuovi/set/has)
 * Sezione 5 — ConsiglioGiornaliero (prepara/get/set)
 * Sezione 6 — Monitoring clienti (aderenza)
 * Sezione 7 — KPI dashboard setters
 * Sezione 8 — Helper statico (isCategoriaValida)
 *
 * POSIZIONE NEL PROGETTO: models/Nutrizionista.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Nutrizionista.h"
#include "../utils/AppException.h"   // BusinessRuleException, FieldValidationException

#include <algorithm>   // std::find, std::remove
#include <sstream>     // std::ostringstream — JSON dashboard
#include <utility>     // std::move

namespace pforce {

// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

/**
 * @brief Costruttore di Nutrizionista.
 *
 * Catena di delega: Nutrizionista → Professionista → Utente.
 * Nutrizionista aggiunge titoloProfessionale_ agli attributi ereditati.
 * Tutti i container (pianiIds_, consiglioInviati_, aderenzaReports_)
 * vengono inizializzati vuoti dai loro costruttori di default.
 *
 * @param id                  PK dal database.
 * @param nome                Nome del nutrizionista.
 * @param cognome             Cognome del nutrizionista.
 * @param email               Email univoca.
 * @param passwordHash        Hash bcrypt.
 * @param attivo              Flag account attivo.
 * @param titoloProfessionale Titolo professionale (default: "Nutrizionista").
 */
Nutrizionista::Nutrizionista(int         id,
                             std::string nome,
                             std::string cognome,
                             std::string email,
                             std::string passwordHash,
                             bool        attivo,
                             std::string titoloProfessionale)
    : Professionista(id,
                     std::move(nome),
                     std::move(cognome),
                     std::move(email),
                     std::move(passwordHash),
                     attivo)
    , titoloProfessionale_(std::move(titoloProfessionale))
    // pianiIds_          → vuoto (vector<int>())
    // consiglioInviati_  → vuoto (vector<ConsiglioGiornaliero>())
    // aderenzaReports_   → vuoto (vector<AderenzaReport>())
    // consiglInviatiOggi_ → 0  (in-class initializer)
    // aderenzaMedia_      → 0.0 (in-class initializer)
    // pianiPubblici_      → 0  (in-class initializer)
{
    // Corpo vuoto: la catena di costruttori gestisce tutta l'inizializzazione.
}

// =============================================================================
// SEZIONE 2 — OVERRIDE PURE VIRTUAL
// =============================================================================

/**
 * @brief Restituisce il titolo professionale del Nutrizionista.
 *
 * Implementa Professionista::getSpecializzazione() pure virtual.
 *
 * PARALLELO CON Trainer::getSpecializzazione():
 *   Stessa finalità — evitare dynamic_cast nel Controller.
 *   Il Controller che riceve Professionista* può chiamare
 *   getSpecializzazione() e ottenere "Biologo Nutrizionista" o
 *   "Personal Trainer" senza conoscere il tipo concreto.
 *   Il polimorfismo fa il lavoro — zero branching nel Controller.
 *
 * @return Titolo professionale impostato al costruttore.
 */
std::string Nutrizionista::getSpecializzazione() const {
    return titoloProfessionale_;
}

/**
 * @brief Restituisce i KPI della dashboard del Nutrizionista.
 *
 * Implementa Utente::getDashboard() pure virtual.
 *
 * I valori (aderenzaMedia_, consiglInviatiOggi_, ecc.) sono stati
 * pre-caricati dalla Service layer tramite i setter della Sezione 7.
 *
 * CONFRONTO CON Trainer::getDashboard():
 *   Stessa struttura, KPI diversi. Trainer mostra sessioni completate;
 *   Nutrizionista mostra consigli inviati e aderenza ai piani alimentari.
 *   La serializzazione JSON è costruita con lo stesso approccio
 *   ostringstream — coerenza stilistica nell'intero layer Model.
 *
 * @return DashboardData con ruoloLabel="Nutrizionista" e KPI in extraJson.
 */
DashboardData Nutrizionista::getDashboard() const {
    std::ostringstream json;
    json << "{"
         << "\"clientiAttivi\":"       << getNumeroClientiAssegnati() << ","
         << "\"pianiCreati\":"         << getNumeroPiani()            << ","
         << "\"pianiPubblici\":"       << pianiPubblici_              << ","
         << "\"aderenzaMedia\":"       << aderenzaMedia_              << ","
         << "\"consiglInviatiOggi\":" << consiglInviatiOggi_
         << "}";

    DashboardData data;
    data.ruoloLabel        = "Nutrizionista";
    data.benvenuto         = "Ciao, " + getNome() + "!";
    data.notificheNonLette = 0;  // notifiche implementate in EXT-03
    data.extraJson         = json.str();

    return data;
}

// =============================================================================
// SEZIONE 3 — IMPLEMENTAZIONE IPianoNutrizionaleManager
// =============================================================================

/**
 * @brief Crea un nuovo piano nutrizionale nella libreria del Nutrizionista.
 *
 * FLUSSO COMPLETO (Service layer):
 *   NutrizionistService::creaPiano(nutrizionista, titolo, kcal, ...) {
 *     1. Valida input esteso (Validator)
 *     2. nutrizionista.creaPiano(titolo, kcal) → valida nel modello
 *     3. PianoDAO::insert(dati) → restituisce id reale dal DB
 *     4. nutrizionista.aggiungiPiano(nuovoId) → aggiorna lista in memoria
 *     5. return nuovoId
 *   }
 *
 * M-09 NOTA:
 *   Questo metodo NON aggiunge pasti o alimenti. La struttura interna del
 *   piano (pasti, alimenti con grammature) viene costruita separatamente
 *   dalla Service layer chiamando piano.aggiungiPasto() e poi
 *   pasto.aggiungiAlimento() — sul piano, non sul Nutrizionista.
 *   Nutrizionista è orchestratore, PianoNutrizionale gestisce se stesso.
 *
 * @param titolo           Titolo del piano (non vuoto).
 * @param kcalGiornaliere  Kcal giornaliere target (deve essere > 0).
 * @param descrizione      Descrizione opzionale.
 * @param isPublic         Visibilità nel catalogo pubblico.
 * @return 0 (id transient).
 * @throws FieldValidationException se titolo è vuoto.
 * @throws FieldValidationException se kcalGiornaliere <= 0.
 */
int Nutrizionista::creaPiano(const std::string& titolo,
                             double             kcalGiornaliere,
                             const std::string& descrizione,
                             bool               isPublic) {
    // Validazione titolo
    if (titolo.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "Il titolo del piano nutrizionale non può essere vuoto.",
            "titolo",
            "Nutrizionista::creaPiano");
    }

    // Validazione kcal: un piano con kcal <= 0 non ha senso clinico.
    // Il limite minimo accettabile per un piano nutrizionale è ~500 kcal
    // (regimi VLCD sotto supervisione medica). Usiamo 100 come guardia
    // tecnica, lasciando la validazione clinica alla Service layer.
    if (kcalGiornaliere <= 0.0) {
        throw FieldValidationException(
            ValidationErrorCode::OutOfRange,
            "Le calorie giornaliere del piano devono essere maggiori di zero.",
            "kcalGiornaliere",
            "Nutrizionista::creaPiano");
    }

    // I parametri descrizione e isPublic sono passati al DAO dalla Service layer.
    // Il modello non memorizza i dettagli completi dei piani (solo gli id).
    (void)descrizione;
    (void)isPublic;

    return 0;  // id transient — il DAO assegnerà quello reale
}

/**
 * @brief Modifica i metadati di un piano esistente.
 *
 * Verifica ownership prima di accettare la modifica.
 * Se nuoveKcal è 0.0 il campo non viene modificato (convenzione "skip").
 *
 * PARALLELO CON Trainer::modificaProgramma():
 *   Stessa logica di verifica ownership + parametri opzionali.
 *   Il modello verifica solo l'appartenenza; la Service layer esegue
 *   l'UPDATE tramite PianoDAO.
 *
 * @param idPiano     PK del piano da modificare.
 * @param nuovoTitolo Nuovo titolo (vuoto = non modificare).
 * @param nuoveKcal   Nuove kcal (0.0 = non modificare).
 * @param nuovaDesc   Nuova descrizione (vuoto = non modificare).
 * @return true se il Nutrizionista è proprietario del piano.
 */
bool Nutrizionista::modificaPiano(int                idPiano,
                                  const std::string& nuovoTitolo,
                                  double             nuoveKcal,
                                  const std::string& nuovaDesc) {
    // Verifica ownership
    if (!haPiano(idPiano)) {
        return false;
    }

    // Validazione kcal opzionale: se fornite devono essere positive
    if (nuoveKcal < 0.0) {
        throw FieldValidationException(
            ValidationErrorCode::OutOfRange,
            "Le calorie giornaliere non possono essere negative.",
            "kcalGiornaliere",
            "Nutrizionista::modificaPiano");
    }

    // I parametri vengono passati al DAO dalla Service layer
    (void)nuovoTitolo;
    (void)nuovaDesc;

    return true;
}

/**
 * @brief Elimina un piano dalla libreria del Nutrizionista.
 *
 * Verifica ownership e rimuove l'id da pianiIds_.
 * La cancellazione fisica dal DB avviene nella Service layer tramite PianoDAO.
 *
 * @param idPiano PK del piano da eliminare.
 * @return true se il piano era di proprietà del Nutrizionista.
 */
bool Nutrizionista::eliminaPiano(int idPiano) {
    if (!haPiano(idPiano)) {
        return false;
    }

    rimuoviPiano(idPiano);
    return true;
}

/**
 * @brief Assegna un piano a un cliente assegnato.
 *
 * Due verifiche di ownership (defense in depth nel modello):
 *   1. Il cliente deve essere in clientiAssegnatiIds_ (da Professionista).
 *   2. Il piano deve essere in pianiIds_ (di questo Nutrizionista).
 *
 * La persistenza dell'assegnazione (INSERT in assegnazioni_piani)
 * avviene nella Service layer dopo questa verifica.
 *
 * NOTA CLINICA:
 *   Un cliente può avere UN SOLO piano nutrizionale attivo per volta.
 *   La verifica di questo vincolo è responsabilità della Service layer
 *   (query SELECT su assegnazioni_piani con stato='attivo' per idCliente).
 *   Il DB ha un partial index che rinforza questo vincolo (defense in depth).
 *
 * @param idCliente  PK del cliente.
 * @param idPiano    PK del piano da assegnare.
 * @param dataInizio Data inizio ISO 8601.
 * @param note       Note opzionali.
 * @return true se entrambe le verifiche di ownership passano.
 */
bool Nutrizionista::assegnaPiano(int                idCliente,
                                 int                idPiano,
                                 const std::string& dataInizio,
                                 const std::string& note) {
    // Verifica 1: il cliente deve essere assegnato a questo Nutrizionista
    if (!hasClienteAssegnato(idCliente)) {
        return false;
    }

    // Verifica 2: il piano deve appartenere a questo Nutrizionista
    if (!haPiano(idPiano)) {
        return false;
    }

    // Validazione data
    if (dataInizio.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "La data di inizio assegnazione non può essere vuota.",
            "dataInizio",
            "Nutrizionista::assegnaPiano");
    }

    (void)note;  // passato al DAO dalla Service layer
    return true;
}

// =============================================================================
// SEZIONE 4 — GESTIONE LIBRERIA PIANI
// =============================================================================

/**
 * @brief Restituisce la lista degli id dei piani del Nutrizionista.
 *
 * const& per zero copie. Coerente con getProgrammiIds() di Trainer.
 */
const std::vector<int>& Nutrizionista::getPianiIds() const noexcept {
    return pianiIds_;
}

/**
 * @brief Restituisce il numero di piani nella libreria.
 *
 * O(1), noexcept — stesso pattern di Trainer::getNumeroProgrammi().
 */
int Nutrizionista::getNumeroPiani() const noexcept {
    return static_cast<int>(pianiIds_.size());
}

/**
 * @brief Verifica se il Nutrizionista è proprietario di un piano.
 *
 * Ricerca lineare O(n) — accettabile per dimensioni tipiche (< 20 piani).
 *
 * @param idPiano PK del piano da cercare.
 * @return true se trovato in pianiIds_.
 */
bool Nutrizionista::haPiano(int idPiano) const noexcept {
    return std::find(pianiIds_.cbegin(), pianiIds_.cend(), idPiano)
           != pianiIds_.cend();
}

/**
 * @brief Aggiunge un piano alla libreria (idempotente).
 *
 * Stesso pattern di Trainer::aggiungiProgramma():
 *   - Valida id > 0
 *   - Verifica non-duplicato
 *   - push_back
 *
 * @param idPiano PK del piano da aggiungere.
 * @throws BusinessRuleException se idPiano <= 0.
 */
void Nutrizionista::aggiungiPiano(int idPiano) {
    if (idPiano <= 0) {
        throw BusinessRuleException(
            "Id piano non valido.",
            "PIANO_ID_NON_VALIDO",
            "Nutrizionista::aggiungiPiano");
    }

    if (haPiano(idPiano)) {
        return;  // Idempotente: no duplicati
    }

    pianiIds_.push_back(idPiano);
}

/**
 * @brief Rimuove un piano dalla libreria (Erase-Remove idiom, noexcept).
 *
 * @param idPiano PK del piano da rimuovere. No-op se non presente.
 */
void Nutrizionista::rimuoviPiano(int idPiano) noexcept {
    auto nuovaFine = std::remove(pianiIds_.begin(), pianiIds_.end(), idPiano);
    pianiIds_.erase(nuovaFine, pianiIds_.end());
}

/**
 * @brief Sostituisce l'intera lista dei piani (uso esclusivo DAO).
 *
 * Move semantics per zero copie — identico a Trainer::setProgrammiIds().
 *
 * @param ids Vettore degli id piani letti dal DB.
 */
void Nutrizionista::setPianiIds(std::vector<int> ids) {
    pianiIds_ = std::move(ids);
}

// =============================================================================
// SEZIONE 5 — ConsiglioGiornaliero
// =============================================================================

/**
 * @brief Prepara un ConsiglioGiornaliero validato per un cliente.
 *
 * RESPONSABILITÀ SPECIFICHE DI QUESTO METODO:
 *   1. Verifica che idCliente sia assegnato a questo Nutrizionista.
 *   2. Valida titolo, testo, categoria.
 *   3. Costruisce e restituisce la struct ConsiglioGiornaliero.
 *
 * RESPONSABILITÀ DELLA SERVICE LAYER (dopo questo metodo):
 *   4. Persiste il consiglio tramite ConsiglioDAO::insert().
 *   5. Imposta dataInvio (gestita dal DB: DEFAULT (datetime('now'))).
 *   6. Aggiorna consiglInviatiOggi_ tramite setConsiglInviatiOggi().
 *   7. Aggiorna la cache consiglioInviati_ se necessario.
 *
 * PERCHÉ NON AGGIUNGE DIRETTAMENTE ALLA CACHE consiglioInviati_?
 *   Il consiglio viene persistito dalla Service layer. Solo dopo la
 *   conferma del DB (nessuna eccezione da DAO::insert) la cache deve
 *   essere aggiornata. Il modello non deve "ottimisticamente" aggiornare
 *   la cache prima della conferma — comportamento corretto in presenza
 *   di transazioni DB.
 *
 * @param idCliente  PK del cliente destinatario.
 * @param titolo     Titolo breve (non vuoto).
 * @param testo      Corpo del consiglio (non vuoto).
 * @param categoria  Categoria del consiglio.
 * @return ConsiglioGiornaliero con id=0 (transient), pronto per l'INSERT.
 */
ConsiglioGiornaliero Nutrizionista::preparaConsiglio(int                idCliente,
                                                      const std::string& titolo,
                                                      const std::string& testo,
                                                      const std::string& categoria) {
    // Verifica che il cliente sia assegnato a questo Nutrizionista
    if (!hasClienteAssegnato(idCliente)) {
        throw BusinessRuleException(
            "Il cliente non è assegnato a questo Nutrizionista. "
            "Impossibile inviare un consiglio a un cliente non seguito.",
            "CLIENTE_NON_ASSEGNATO",
            "Nutrizionista::preparaConsiglio");
    }

    // Validazione titolo
    if (titolo.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "Il titolo del consiglio non può essere vuoto.",
            "titolo",
            "Nutrizionista::preparaConsiglio");
    }

    // Validazione testo
    if (testo.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "Il testo del consiglio non può essere vuoto.",
            "testo",
            "Nutrizionista::preparaConsiglio");
    }

    // Validazione categoria (CHECK constraint nel DB)
    if (!isCategoriaValida(categoria)) {
        throw FieldValidationException(
            ValidationErrorCode::InvalidFormat,
            "Categoria non valida. Valori ammessi: "
            "idratazione, macro, timing, recupero, altro.",
            "categoria",
            "Nutrizionista::preparaConsiglio");
    }

    // Costruzione della struct ConsiglioGiornaliero validata
    ConsiglioGiornaliero consiglio;
    consiglio.id              = 0;       // transient — assegnato dal DB dopo INSERT
    consiglio.idNutrizionista = getId(); // FK su utenti.id (questo Nutrizionista)
    consiglio.idCliente       = idCliente;
    consiglio.titolo          = titolo;
    consiglio.testo           = testo;
    consiglio.categoria       = categoria;
    consiglio.dataInvio       = {};      // impostata dal DB (DEFAULT datetime('now'))
    consiglio.letto           = false;   // non ancora letto al momento dell'invio

    return consiglio;
}

/**
 * @brief Restituisce lo storico consigli inviati (cache dal DB).
 *
 * const& per zero copie. La cache viene caricata dalla Service layer
 * tramite setConsiglioInviati().
 */
const std::vector<ConsiglioGiornaliero>& Nutrizionista::getConsiglioInviati() const noexcept {
    return consiglioInviati_;
}

/**
 * @brief Imposta la cache dei consigli inviati.
 *
 * Move semantics: zero copie del vettore.
 * Chiamato dalla Service layer dopo aver letto i consigli dal DB.
 *
 * @param consigli Vettore dei ConsiglioGiornaliero letti dal DB.
 */
void Nutrizionista::setConsiglioInviati(std::vector<ConsiglioGiornaliero> consigli) {
    consiglioInviati_ = std::move(consigli);
}

// =============================================================================
// SEZIONE 6 — MONITORING CLIENTI
// =============================================================================

/**
 * @brief Restituisce il report di aderenza al piano per un cliente.
 *
 * DIFFERENZA RISPETTO A Trainer::getAderenzaCliente():
 *   Il Trainer monitora l'aderenza alle SESSIONI di allenamento.
 *   Il Nutrizionista monitora l'aderenza ai PASTI del piano nutrizionale.
 *   La struttura AderenzaReport è condivisa (definita in Trainer.h),
 *   ma il significato dei campi è contestuale al dominio:
 *     - sessioniTotali → nel Nutrizionista si intende "pasti registrati"
 *     - sessioniSettimana → "pasti registrati questa settimana"
 *   Nella versione completa si userebbe un NutrizionistaAderenzaReport
 *   separato. Qui riusiamo AderenzaReport per semplicità (il DB ha
 *   una sola vista v_aderenza_settimanale).
 *
 * @param idCliente PK del cliente.
 * @return optional<AderenzaReport> o nullopt se non trovato.
 */
std::optional<AderenzaReport> Nutrizionista::getAderenzaCliente(int idCliente) const {
    for (const auto& report : aderenzaReports_) {
        if (report.idCliente == idCliente) {
            return report;
        }
    }
    return std::nullopt;
}

/**
 * @brief Imposta la cache dei report di aderenza.
 *
 * Identico a Trainer::setAderenzaReports() — stesso pattern.
 * Move semantics per zero copie.
 *
 * @param reports Vettore dei report per tutti i clienti assegnati.
 */
void Nutrizionista::setAderenzaReports(std::vector<AderenzaReport> reports) {
    aderenzaReports_ = std::move(reports);
}

// =============================================================================
// SEZIONE 7 — KPI DASHBOARD SETTERS
// =============================================================================

/**
 * @brief Imposta il numero di consigli inviati oggi.
 *
 * Aggregato dalla Service layer tramite:
 *   SELECT COUNT(*) FROM consiglio_giornaliero
 *   WHERE id_nutrizionista = ? AND date(data_invio) = date('now')
 *
 * @param n Numero di consigli inviati nella giornata corrente.
 */
void Nutrizionista::setConsiglInviatiOggi(int n) noexcept {
    consiglInviatiOggi_ = (n >= 0) ? n : 0;
}

/**
 * @brief Imposta l'aderenza media ai piani di tutti i clienti.
 *
 * Clampata in [0.0, 100.0] — stesso pattern di Trainer::setAderenzaMedia().
 *
 * @param pct Percentuale di aderenza media (0.0–100.0).
 */
void Nutrizionista::setAderenzaMedia(double pct) noexcept {
    if      (pct < 0.0)   aderenzaMedia_ = 0.0;
    else if (pct > 100.0) aderenzaMedia_ = 100.0;
    else                  aderenzaMedia_ = pct;
}

/**
 * @brief Imposta il numero di piani pubblici nel catalogo.
 *
 * Aggregato dalla Service layer tramite:
 *   SELECT COUNT(*) FROM piani_nutrizionali
 *   WHERE id_nutrizionista = ? AND is_public = 1 AND attivo = 1
 *
 * @param n Numero di piani visibili nel catalogo pubblico.
 */
void Nutrizionista::setPianiPubblici(int n) noexcept {
    pianiPubblici_ = (n >= 0) ? n : 0;
}

// =============================================================================
// SEZIONE 8 — HELPER STATICO PRIVATO
// =============================================================================

/**
 * @brief Verifica che la categoria del consiglio sia tra quelle ammesse.
 *
 * CATEGORIE AMMESSE (allineate al CHECK constraint nel DB):
 *   "idratazione" — consigli su assunzione di liquidi
 *   "macro"       — distribuzione macronutrienti (proteine, carboidrati, grassi)
 *   "timing"      — distribuzione temporale dei pasti
 *   "recupero"    — nutrizione per il recupero post-allenamento
 *   "altro"       — qualsiasi altro tipo di consiglio nutrizionale
 *
 * PERCHÉ STATIC?
 *   Non accede a nessun membro di istanza. È una validazione puramente
 *   funzionale sul valore della stringa. Static comunica questa indipendenza
 *   dall'istanza e permette di chiamarla senza un oggetto Nutrizionista.
 *
 * PERCHÉ NOEXCEPT?
 *   Il confronto di stringhe non lancia eccezioni. L'array di valori validi
 *   è stack-allocated. La funzione è trivialmente safe.
 *
 * @param categoria Stringa da verificare.
 * @return true se la categoria è tra quelle ammesse.
 */
bool Nutrizionista::isCategoriaValida(const std::string& categoria) noexcept {
    // Array stack-allocated dei valori ammessi.
    // Allineato al CHECK constraint della tabella consiglio_giornaliero nel DB.
    // Se il DB aggiunge una nuova categoria, aggiornare anche qui (DRY: considerare
    // di centralizzare i valori in un enum o in una costante condivisa).
    constexpr const char* categorieValide[] = {
        "idratazione",
        "macro",
        "timing",
        "recupero",
        "altro"
    };

    for (const char* valida : categorieValide) {
        if (categoria == valida) {
            return true;
        }
    }
    return false;
}

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * File:            models/Nutrizionista.cpp
 * Classe:          Nutrizionista (final) : Professionista, IPianoNutrizionaleManager
 * Namespace:       pforce
 *
 * Sezione 1 — Costruttore (1):
 *   Nutrizionista(id, nome, cognome, email, hash, attivo, titoloProfessionale)
 *     → catena: Nutrizionista → Professionista → Utente
 *
 * Sezione 2 — Override pure virtual (2):
 *   getSpecializzazione() → titoloProfessionale_ (stringa costruttore)
 *   getDashboard()        → DashboardData con 5 KPI in extraJson
 *
 * Sezione 3 — IPianoNutrizionaleManager (4):
 *   creaPiano()     → valida titolo e kcal > 0, ritorna 0 transient
 *   modificaPiano() → verifica ownership, valida kcal >= 0
 *   eliminaPiano()  → verifica ownership, rimuove da pianiIds_
 *   assegnaPiano()  → doppia verifica ownership (cliente + piano)
 *
 * Sezione 4 — Gestione piani (5):
 *   getPianiIds()    → const vector<int>&, noexcept
 *   getNumeroPiani() → int, noexcept
 *   haPiano(id)      → bool, noexcept (std::find O(n))
 *   aggiungiPiano()  → idempotente, lancia su id <= 0
 *   rimuoviPiano()   → Erase-Remove idiom, noexcept
 *   setPianiIds()    → move assignment, uso esclusivo DAO
 *
 * Sezione 5 — ConsiglioGiornaliero (3):
 *   preparaConsiglio()     → valida cliente, titolo, testo, categoria
 *                            → costruisce struct transient (id=0)
 *   getConsiglioInviati()  → const vector<ConsiglioGiornaliero>&, noexcept
 *   setConsiglioInviati()  → move assignment
 *
 * Sezione 6 — Monitoring (2):
 *   getAderenzaCliente(id) → optional<AderenzaReport>
 *   setAderenzaReports()   → move assignment
 *
 * Sezione 7 — KPI setters (3):
 *   setConsiglInviatiOggi() → clampa a >= 0
 *   setAderenzaMedia()      → clampa a [0.0, 100.0]
 *   setPianiPubblici()      → clampa a >= 0
 *
 * Sezione 8 — Helper statico (1):
 *   isCategoriaValida()  → static noexcept, array check O(k) con k=5 costanti
 *
 * Dipendenze incluse:
 *   Nutrizionista.h, AppException.h
 *   <algorithm>, <sstream>, <utility>
 *
 * Pattern architetturali applicati:
 *   - M-09: aggiungiPasto/aggiungiAlimentoPasto ASSENTI (Tell Don't Ask)
 *   - preparaConsiglio() restituisce struct validata (pre-persistenza)
 *   - Cache pre-caricata dalla Service layer (pull-on-demand)
 *   - isCategoriaValida() — difesa in depth rispetto al CHECK del DB
 *   - Clamping difensivo su tutti i KPI numerici
 *   - Parallelo strutturale speculare con Trainer (coerenza modello)
 *
 * File successivo: models/Admin.h
 * ────────────────────────────────────────────────────────────────────────────
 */
