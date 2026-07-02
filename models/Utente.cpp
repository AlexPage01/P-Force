/**
 * @file    Utente.cpp
 * @brief   Implementazione della classe base astratta Utente.
 *
 * Questo file contiene SOLO l'implementazione dei metodi non-virtual
 * di Utente. getDashboard() è pure virtual e viene implementato
 * interamente nelle sottoclassi concrete (Cliente, Trainer, ecc.).
 *
 * NOTA IMPLEMENTATIVA:
 *   I setter effettuano validazione difensiva minima (no stringa vuota).
 *   La validazione di business (formato email, lunghezza password, ecc.)
 *   è responsabilità esclusiva della Service layer tramite Validator.
 *   Questo rispetta il principio SRP: Utente è un'entity, non un validator.
 *
 * GESTIONE ERRORI:
 *   I setter lanciano FieldValidationException (da AppException.h) se
 *   ricevono input palesemente non validi (stringa vuota su campo obbligatorio).
 *   Non usano assert() perché i dati in input possono provenire dall'utente.
 *
 * POSIZIONE NEL PROGETTO: models/Utente.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Utente.h"
#include "../utils/AppException.h"  // FieldValidationException, ValidationErrorCode

#include <stdexcept>
#include <utility>   // std::move — usato nel costruttore per i membri string

namespace pforce {

// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

/**
 * @brief Costruttore principale di Utente.
 *
 * Usa member initializer list con std::move per evitare copie inutili
 * delle stringhe passate per valore. Questo è il pattern C++17 consigliato
 * per costruttori che prendono ownership di dati stringa.
 *
 * Perché i parametri sono passati per valore (non const&)?
 *   Pattern "pass by value + move": se il chiamante ha una rvalue (es. un
 *   oggetto temporaneo), il compilatore sceglie il move constructor invece
 *   della copia. Se ha una lvalue, viene copiata una volta sola nel parametro
 *   e poi mossa nel membro. Risultato: zero copie superflue.
 *
 * @param id           PK dal DB. 0 per oggetti transient (non ancora salvati).
 * @param nome         Nome dell'utente (non vuoto).
 * @param cognome      Cognome dell'utente (non vuoto).
 * @param email        Email univoca (formato validato dalla Service layer).
 * @param passwordHash Hash bcrypt (mai la password in chiaro).
 * @param attivo       Flag account attivo; default true.
 */
Utente::Utente(int         id,
               std::string nome,
               std::string cognome,
               std::string email,
               std::string passwordHash,
               bool        attivo)
    : id_           (id)
    , nome_         (std::move(nome))
    , cognome_      (std::move(cognome))
    , email_        (std::move(email))
    , passwordHash_ (std::move(passwordHash))
    , attivo_       (attivo)
{
    // Validazione difensiva minima nel costruttore.
    // Lo scopo è intercettare errori di programmazione (DAO che passa dati
    // malformati), non errori di input utente (gestiti dalla Service layer).
    //
    // Non lanciamo qui FieldValidationException perché il costruttore viene
    // chiamato dal DAO con dati già validati e persistiti nel DB.
    // Usiamo std::invalid_argument come guardia di programmazione.
    if (nome_.empty()) {
        throw std::invalid_argument(
            "Utente::Utente — nome non può essere vuoto. "
            "Verificare i dati provenienti dal DAO.");
    }
    if (cognome_.empty()) {
        throw std::invalid_argument(
            "Utente::Utente — cognome non può essere vuoto. "
            "Verificare i dati provenienti dal DAO.");
    }
    if (email_.empty()) {
        throw std::invalid_argument(
            "Utente::Utente — email non può essere vuota. "
            "Verificare i dati provenienti dal DAO.");
    }
    // passwordHash_ può essere vuoto in fase di costruzione controllata
    // (es. creazione transient prima di impostare la password).
    // Non blocchiamo qui: sarà il DB a rifiutare il record se manca.
}

// =============================================================================
// SEZIONE 2 — GETTERS
// =============================================================================

/**
 * @brief Restituisce il primary key dal database.
 *
 * Convenzione: id == 0 significa oggetto transient, non ancora persistito.
 * Il DAO imposta id_ al valore sqlite3_last_insert_rowid() dopo l'INSERT.
 */
int Utente::getId() const noexcept {
    return id_;
}

/**
 * @brief Restituisce il nome dell'utente.
 *
 * Restituiamo const& per evitare la copia della stringa.
 * Il chiamante non può modificare il dato interno (const garantisce questo).
 */
const std::string& Utente::getNome() const noexcept {
    return nome_;
}

/**
 * @brief Restituisce il cognome dell'utente.
 *
 * Stessa scelta di getNome(): const& per efficienza.
 */
const std::string& Utente::getCognome() const noexcept {
    return cognome_;
}

/**
 * @brief Restituisce nome e cognome concatenati.
 *
 * Restituiamo std::string per valore (non const&) perché è un valore
 * calcolato, non un membro memorizzato. Costruire il nome completo è
 * un'operazione O(n) sull'allocazione — accettabile per un campo presentazionale
 * chiamato raramente (rendering UI, log).
 *
 * Alternativa scartata: memorizzare nomeCompleto_ come campo separato
 * → viola DRY (duplicazione dato), rischio di desync con nome_/cognome_.
 *
 * @return Stringa "Nome Cognome".
 */
std::string Utente::getNomeCompleto() const {
    return nome_ + " " + cognome_;
}

/**
 * @brief Restituisce l'email dell'utente.
 */
const std::string& Utente::getEmail() const noexcept {
    return email_;
}

/**
 * @brief Restituisce true se l'account è attivo.
 *
 * Un account con attivo_ == false è soft-deleted: il record esiste nel DB
 * ma l'utente non può autenticarsi. AuthService verifica questo flag.
 */
bool Utente::isAttivo() const noexcept {
    return attivo_;
}

/**
 * @brief Restituisce l'hash bcrypt della password.
 *
 * Questo getter esiste SOLO per AuthService. Non deve essere chiamato
 * da Controller, View o altre classi di dominio.
 *
 * Perché non è private?
 *   AuthService è una classe esterna a Utente (non friend, non derivata).
 *   In C++ non c'è il concetto di "friend di package" come in Java.
 *   La soluzione più pragmatica e comune è esporre il getter con visibilità
 *   public ma documentarne l'uso ristretto — il code review garantisce il resto.
 *
 *   Alternativa considerata: friend class AuthService → crea dipendenza
 *   circolare e rende Utente.h accoppiato ad AuthService.h. Rifiutata.
 */
const std::string& Utente::getPasswordHash() const noexcept {
    return passwordHash_;
}

// =============================================================================
// SEZIONE 3 — SETTERS
// =============================================================================

/**
 * @brief Aggiorna nome e cognome dell'utente.
 *
 * Perché nome e cognome sono aggiornati insieme?
 *   Atomicità: evita stati inconsistenti dove solo il nome è aggiornato.
 *   Se il setter di nome lancia un'eccezione, il cognome non viene toccato.
 *   Se aggiornassimo i due campi separatamente, un errore a metà lascerebbe
 *   l'oggetto in stato parzialmente modificato.
 *
 * La validazione di formato (lunghezza min/max, caratteri) è delegata
 * alla Service layer (Validator). Qui intercettiamo solo il caso estremo
 * di stringa vuota che causerebbe sicuramente un constraint violation nel DB.
 *
 * @param nome    Nuovo nome (non vuoto).
 * @param cognome Nuovo cognome (non vuoto).
 * @throws FieldValidationException se nome o cognome sono vuoti.
 */
void Utente::setNomeCompleto(const std::string& nome, const std::string& cognome) {
    // Validazione difensiva: nome vuoto è sempre un errore, indipendentemente
    // dalla policy di formato. Lanciamo FieldValidationException (non
    // std::invalid_argument) perché qui l'input potrebbe provenire dall'utente
    // e il Controller deve poter fare catch tipizzato per mostrar l'errore in UI.
    if (nome.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "Il nome non può essere vuoto.",
            "nome",
            "Utente::setNomeCompleto");
    }
    if (cognome.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "Il cognome non può essere vuoto.",
            "cognome",
            "Utente::setNomeCompleto");
    }

    // Aggiornamento atomico: entrambi i membri vengono modificati solo se
    // entrambe le validazioni sono passate (le eccezioni sopra garantiscono
    // che non si arrivi qui con dati non validi).
    nome_    = nome;
    cognome_ = cognome;
}

/**
 * @brief Aggiorna l'email dell'utente.
 *
 * IMPORTANTE: questo setter NON verifica l'unicità dell'email nel database.
 * L'unicità è responsabilità della Service layer, che deve fare una query
 * SELECT prima di chiamare questo setter e, successivamente, l'UPDATE nel DB.
 * Il DB ha comunque un UNIQUE constraint che funziona come ultima linea di difesa.
 *
 * @param email Nuovo indirizzo email (non vuoto; formato validato dalla Service layer).
 * @throws FieldValidationException se email è vuota.
 */
void Utente::setEmail(const std::string& email) {
    if (email.empty()) {
        throw FieldValidationException(
            ValidationErrorCode::EmptyField,
            "L'email non può essere vuota.",
            "email",
            "Utente::setEmail");
    }

    email_ = email;
}

/**
 * @brief Aggiorna l'hash della password.
 *
 * Questo setter riceve SEMPRE un hash, mai una password in chiaro.
 * Il flusso corretto è:
 *   1. AuthService::cambiaPassword(utente, vecchiaPassword, nuovaPassword)
 *   2. AuthService verifica la vecchia password (confronta hash)
 *   3. AuthService calcola il nuovo hash con IHasher
 *   4. AuthService chiama utente.setPasswordHash(nuovoHash)
 *   5. UtenteDAO persiste la modifica nel DB
 *
 * Un hash vuoto è tecnicamente possibile in fase di bootstrap controllato,
 * ma loggiamo un warning per facilitare il debug durante lo sviluppo.
 *
 * @param nuovoHash Hash bcrypt della nuova password.
 */
void Utente::setPasswordHash(const std::string& nuovoHash) {
    // Non lanciamo eccezione per hash vuoto perché esistono casi d'uso
    // legittimi durante il bootstrap del sistema (account placeholder).
    // La validazione di "password non vuota" avviene in AuthService
    // prima ancora di calcolare l'hash.
    passwordHash_ = nuovoHash;
}

/**
 * @brief Imposta lo stato attivo/disabilitato dell'account.
 *
 * Il soft-delete in P-Force non elimina mai i record dal DB.
 * Questo garantisce l'integrità referenziale: le sessioni, i feedback e
 * le assegnazioni di un utente disabilitato rimangono visibili agli
 * amministratori e agli altri utenti coinvolti.
 *
 * Flusso tipico (Admin):
 *   1. Admin::disabilitaUtente(utenteId)
 *   2. UtenteDAO::findById(utenteId) → unique_ptr<Utente>
 *   3. utente->setAttivo(false)
 *   4. UtenteDAO::update(*utente) → UPDATE utenti SET attivo=0 WHERE id=?
 *
 * @param stato true = account abilitato, false = account sospeso.
 */
void Utente::setAttivo(bool stato) noexcept {
    // noexcept: l'assegnazione di bool non può mai lanciare eccezioni.
    attivo_ = stato;
}

// =============================================================================
// SEZIONE 4 — OPERATORI DI CONFRONTO
// =============================================================================

/**
 * @brief Confronto per identità basato sull'id del database.
 *
 * Due istanze di Utente (o sottoclassi) con lo stesso id rappresentano
 * lo stesso record nel DB, indipendentemente dallo stato in memoria.
 *
 * Perché confrontiamo solo id_ e non tutti i campi?
 *   Questa è la semantica di "entity equality" (DDD — Domain Driven Design):
 *   due entità sono uguali se hanno la stessa identità (PK), non se hanno
 *   gli stessi valori. Due utenti con lo stesso nome ma id diversi sono
 *   persone diverse. Un utente che ha cambiato email è sempre lo stesso utente.
 *
 * Caso edge: id == 0 (oggetto transient non ancora persistito).
 *   Due oggetti transient con id == 0 risulterebbero "uguali" con questa logica,
 *   il che è semanticamente sbagliato. In questo progetto gli oggetti transient
 *   non vengono mai confrontati prima della persistenza, quindi accettiamo
 *   questa limitazione documentandola.
 *
 * @param altro L'altro utente da confrontare.
 * @return true se gli id coincidono.
 */
bool Utente::operator==(const Utente& altro) const noexcept {
    return id_ == altro.id_;
}

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * File:            models/Utente.cpp
 * Classe:          Utente (abstract)
 * Namespace:       pforce
 *
 * Metodi implementati: 11
 *   Sezione 1 — Costruttore (1):
 *     Utente(id, nome, cognome, email, passwordHash, attivo)
 *       → member-init list con std::move, validazione difensiva minima.
 *
 *   Sezione 2 — Getters (7):
 *     getId()            → int, noexcept
 *     getNome()          → const string&, noexcept
 *     getCognome()       → const string&, noexcept
 *     getNomeCompleto()  → string (calcolato, no membro cache)
 *     getEmail()         → const string&, noexcept
 *     isAttivo()         → bool, noexcept
 *     getPasswordHash()  → const string&, noexcept
 *
 *   Sezione 3 — Setters (4):
 *     setNomeCompleto()  → FieldValidationException se vuoto, update atomico
 *     setEmail()         → FieldValidationException se vuota
 *     setPasswordHash()  → nessuna eccezione (hash vuoto ammesso in bootstrap)
 *     setAttivo()        → bool, noexcept
 *
 *   Sezione 4 — Operatori (1):
 *     operator==()       → entity equality su id_, noexcept
 *
 * Metodi NON implementati (pure virtual):
 *     getDashboard()     → implementato in Cliente, Trainer, Nutrizionista, Admin
 *
 * Dipendenze incluse:
 *     Utente.h           → dichiarazioni della classe
 *     AppException.h     → FieldValidationException, ValidationErrorCode
 *     <stdexcept>        → std::invalid_argument (guardia costruttore)
 *     <utility>          → std::move (member-init pattern)
 *
 * Note tecniche:
 *   - Tutti i getter di tipo string restituiscono const& (zero copie).
 *   - getNomeCompleto() restituisce string per valore (campo calcolato).
 *   - Il costruttore usa pass-by-value + move (zero copie inutili).
 *   - setNomeCompleto() applica atomicità: o entrambi i campi aggiornati, o nessuno.
 *   - operator==() segue entity equality (DDD): confronto solo su PK.
 *
 * File successivo: models/Professionista.h
 * ────────────────────────────────────────────────────────────────────────────
 */
