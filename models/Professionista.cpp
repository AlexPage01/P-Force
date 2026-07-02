/**
 * @file    Professionista.cpp
 * @brief   Implementazione della classe astratta Professionista.
 *
 * Questo file implementa SOLO i metodi concreti di Professionista:
 * la gestione della lista dei clienti assegnati (aggiungi, rimuovi, query).
 *
 * I metodi pure virtual (getSpecializzazione, getDashboard) vengono
 * implementati esclusivamente nelle sottoclassi concrete Trainer e
 * Nutrizionista — non esistono implementazioni parziali qui.
 *
 * NOTA SULL'INCLUSIONE DI <algorithm>:
 *   std::find e std::remove_if sono usati per cercare e rimuovere elementi
 *   dal vettore clientiAssegnatiIds_. In C++17 questi rimangono la scelta
 *   idiomatica per operazioni su container sequenziali di dimensione piccola
 *   (< 100 elementi). Per dataset grandi si delegherebbe al DB con una query.
 *
 * POSIZIONE NEL PROGETTO: models/Professionista.cpp
 *
 * @author  P-Force Team
 * @version 2.0
 */

#include "Professionista.h"
#include "../utils/AppException.h"   // BusinessRuleException

#include <algorithm>   // std::find, std::remove
#include <utility>     // std::move

namespace pforce {

// =============================================================================
// SEZIONE 1 — COSTRUTTORE
// =============================================================================

/**
 * @brief Costruttore di Professionista.
 *
 * Tutta l'inizializzazione anagrafica è delegata al costruttore di Utente
 * tramite la member initializer list. Il costruttore di Professionista
 * non ha ulteriori attributi da inizializzare oltre a clientiAssegnatiIds_,
 * che viene inizializzato come vettore vuoto dal costruttore di default.
 *
 * PATTERN: Costruttore "pass-through".
 * Professionista non aggiunge attributi che richiedono parametri al
 * momento della costruzione. I clienti assegnati vengono caricati
 * successivamente dal DAO tramite setClientiAssegnati().
 *
 * Questo è intenzionale: al momento della costruzione dell'oggetto dal DAO,
 * la lista clienti viene popolata con una chiamata separata dopo la
 * costruzione base, oppure passando un vettore a setClientiAssegnati().
 */
Professionista::Professionista(int         id,
                               std::string nome,
                               std::string cognome,
                               std::string email,
                               std::string passwordHash,
                               bool        attivo)
    : Utente(id,
             std::move(nome),
             std::move(cognome),
             std::move(email),
             std::move(passwordHash),
             attivo)
    // clientiAssegnatiIds_ viene inizializzato come vector vuoto dal
    // default constructor di std::vector<int> — nessuna azione richiesta.
{
    // Corpo vuoto: tutta l'inizializzazione è nella member initializer list.
    // Il costruttore di Utente effettua già la validazione difensiva
    // su nome, cognome ed email. Non duplichiamo i controlli qui.
}

// =============================================================================
// SEZIONE 2 — QUERY SUI CLIENTI ASSEGNATI
// =============================================================================

/**
 * @brief Restituisce la lista degli id dei clienti assegnati.
 *
 * Restituiamo const& al vettore interno per evitare la copia.
 * Il chiamante ottiene un riferimento read-only alla struttura interna.
 *
 * SICUREZZA:
 *   const& garantisce che il chiamante non possa modificare il vettore.
 *   noexcept: l'accesso a un membro non può lanciare eccezioni.
 */
const std::vector<int>& Professionista::getClientiAssegnatiIds() const noexcept {
    return clientiAssegnatiIds_;
}

/**
 * @brief Restituisce il numero di clienti assegnati.
 *
 * size() su std::vector è O(1) e noexcept per standard C++17.
 * Il cast a int è sicuro per dimensioni di lista realistiche (< 10.000).
 * In un progetto di scala maggiore useremmo size_t o ptrdiff_t.
 */
int Professionista::getNumeroClientiAssegnati() const noexcept {
    return static_cast<int>(clientiAssegnatiIds_.size());
}

/**
 * @brief Verifica se un cliente è già assegnato a questo professionista.
 *
 * ALGORITMO: std::find su vettore di int — O(n) lineare.
 * Giustificazione della scelta algoritmica:
 *   - Il numero tipico di clienti per professionista in una palestra
 *     è < 50. L'overhead di una std::unordered_set sarebbe maggiore
 *     del beneficio in termini di complessità asintotica.
 *   - Se il progetto scalasse a centinaia di clienti per professionista,
 *     convertiremmo clientiAssegnatiIds_ in std::unordered_set<int>.
 *     L'interfaccia pubblica (hasClienteAssegnato) rimarrebbe invariata.
 *
 * std::find restituisce un iterator. Se uguale a end() → elemento non trovato.
 *
 * @param idCliente  Id del cliente da cercare.
 * @return true se idCliente è presente nel vettore.
 */
bool Professionista::hasClienteAssegnato(int idCliente) const noexcept {
    // Usiamo cbegin/cend (const iterators) per sottolineare che questa
    // è un'operazione di sola lettura — buona pratica C++ moderna.
    return std::find(clientiAssegnatiIds_.cbegin(),
                     clientiAssegnatiIds_.cend(),
                     idCliente)
           != clientiAssegnatiIds_.cend();
}

// =============================================================================
// SEZIONE 3 — MODIFICA DEI CLIENTI ASSEGNATI
// =============================================================================

/**
 * @brief Aggiunge un cliente alla lista degli assegnati.
 *
 * IDEMPOTENZA:
 *   Se il cliente è già presente non viene aggiunto di nuovo.
 *   Questo previene duplicati nella lista in caso di chiamate multiple
 *   (es. bug nel DAO che chiama aggiungi() due volte per lo stesso cliente).
 *
 * PERCHÉ NON LANCIA ECCEZIONE SU DUPLICATO?
 *   Lanciare eccezione su un'operazione idempotente violerebbe il principio
 *   del minimo stupore (POLS). Il chiamante non dovrebbe dover verificare
 *   hasClienteAssegnato() prima di chiamare aggiungi().
 *   Il duplicato viene semplicemente ignorato — comportamento difensivo.
 *
 * QUANDO VIENE CHIAMATO:
 *   1. Dal DAO durante il caricamento (hydration) dell'oggetto dal DB,
 *      nel ciclo che itera le righe di assegnazioni_programmi.
 *   2. Dal Service layer (AssegnazioneService) dopo aver inserito
 *      una nuova assegnazione nel DB, per mantenere sincronizzato
 *      lo stato in memoria senza rileggere il DB.
 *
 * @param idCliente  Id del cliente da aggiungere (> 0).
 */
void Professionista::aggiungiClienteAssegnato(int idCliente) {
    // Validazione base: id deve essere positivo (0 = oggetto transient).
    // Usiamo BusinessRuleException perché questa è una regola di dominio,
    // non un errore di formato campo.
    if (idCliente <= 0) {
        throw BusinessRuleException(
            "Id cliente non valido per l'assegnazione.",
            "CLIENTE_ID_NON_VALIDO",
            "Professionista::aggiungiClienteAssegnato");
    }

    // Idempotenza: non aggiungere se già presente.
    if (hasClienteAssegnato(idCliente)) {
        // Log silenzioso — non è un errore, è difesa contro duplicati.
        // Il Logger verrebbe chiamato qui se includessimo Logger.h.
        // Per mantenere Professionista libero da dipendenze di infrastructure,
        // non includiamo Logger nel Model layer. Il Service layer logga.
        return;
    }

    clientiAssegnatiIds_.push_back(idCliente);
}

/**
 * @brief Rimuove un cliente dalla lista degli assegnati.
 *
 * IMPLEMENTAZIONE: Erase-Remove idiom — pattern C++ idiomatico per
 * rimuovere elementi da un vettore che soddisfano una condizione.
 *
 * Come funziona l'Erase-Remove idiom:
 *   1. std::remove sposta gli elementi da NON rimuovere verso l'inizio
 *      del vettore, restituendo un iterator alla prima posizione "spazzatura".
 *   2. vector::erase elimina gli elementi dalla posizione "spazzatura" alla fine.
 *
 * Perché non un semplice loop con erase()?
 *   Cancellare un elemento dal vettore durante l'iterazione invalida gli
 *   iterator successivi → comportamento indefinito. L'Erase-Remove idiom
 *   è la soluzione standard e corretta in C++.
 *
 * In C++20 si userebbe: std::erase(clientiAssegnatiIds_, idCliente);
 * Qui usiamo la versione C++17 per compatibilità con il toolchain del progetto.
 *
 * noexcept: vector::erase non lancia se gli elementi sono int (trivialmente distruggibili).
 *
 * @param idCliente  Id del cliente da rimuovere. No-op se non presente.
 */
void Professionista::rimuoviClienteAssegnato(int idCliente) noexcept {
    // std::remove "sposta" tutti gli elementi != idCliente verso l'inizio.
    // Restituisce un iterator al primo elemento "rimosso" (da cancellare).
    auto nuovaFine = std::remove(clientiAssegnatiIds_.begin(),
                                 clientiAssegnatiIds_.end(),
                                 idCliente);

    // erase elimina fisicamente gli elementi dalla posizione nuovaFine alla fine.
    // Se idCliente non era presente, nuovaFine == end() e erase è no-op.
    clientiAssegnatiIds_.erase(nuovaFine, clientiAssegnatiIds_.end());
}

/**
 * @brief Sostituisce l'intera lista dei clienti assegnati.
 *
 * USO ESCLUSIVO DEL DAO — non chiamare dalla Service layer o dai Controller.
 *
 * Questo metodo esiste per rendere efficiente il caricamento (hydration)
 * dal database. Il DAO legge tutte le assegnazioni con una query JOIN
 * e le passa in una sola chiamata, evitando n chiamate ad aggiungiClienteAssegnato().
 *
 * Esempio di uso nel DAO:
 *   // Dopo aver caricato il Trainer dal DB:
 *   auto ids = db.queryColumn<int>(
 *       "SELECT id_cliente FROM assegnazioni_programmi "
 *       "WHERE id_trainer = ? AND stato = 'attiva'",
 *       trainerId);
 *   trainer->setClientiAssegnati(std::move(ids)); // zero copie
 *
 * MOVE SEMANTICS:
 *   Il parametro è preso per valore e mosso nel membro. Il chiamante
 *   che passa un vettore temporaneo ottiene zero copie (move construction).
 *   Il chiamante che passa un lvalue subisce una copia nel parametro +
 *   un move nel membro — ancora più efficiente di due copie.
 *
 * @param ids  Vettore degli id clienti da impostare (sostituisce la lista esistente).
 */
void Professionista::setClientiAssegnati(std::vector<int> ids) {
    // std::move sposta il contenuto di 'ids' nel membro — O(1), zero copie.
    clientiAssegnatiIds_ = std::move(ids);
}

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * File:            models/Professionista.cpp
 * Classe:          Professionista (abstract)
 * Eredita da:      Utente (abstract)
 * Namespace:       pforce
 *
 * Metodi implementati: 6
 *
 *   Sezione 1 — Costruttore (1):
 *     Professionista(id, nome, cognome, email, passwordHash, attivo)
 *       → delega a Utente via MIL con std::move su tutti i parametri string.
 *       → clientiAssegnatiIds_ inizializzato vuoto dal default ctor di vector.
 *
 *   Sezione 2 — Query clienti (3):
 *     getClientiAssegnatiIds()       → const vector<int>&, noexcept
 *     getNumeroClientiAssegnati()    → int, noexcept (cast da size_t)
 *     hasClienteAssegnato(id)        → bool, noexcept (std::find O(n))
 *
 *   Sezione 3 — Modifica clienti (3):
 *     aggiungiClienteAssegnato(id)   → idempotente, lancia su id <= 0
 *     rimuoviClienteAssegnato(id)    → Erase-Remove idiom, noexcept
 *     setClientiAssegnati(vector)    → move assignment, uso esclusivo DAO
 *
 * Metodi NON implementati (pure virtual — nelle sottoclassi):
 *     getSpecializzazione()          → Trainer, Nutrizionista
 *     getDashboard()                 → Trainer, Nutrizionista
 *
 * Dipendenze incluse:
 *     Professionista.h    → dichiarazioni della classe
 *     AppException.h      → BusinessRuleException
 *     <algorithm>         → std::find, std::remove
 *     <utility>           → std::move
 *
 * Pattern algoritmici applicati:
 *     - std::find per ricerca lineare O(n) su vector piccolo.
 *     - Erase-Remove idiom per rimozione sicura da vector in C++17.
 *     - Pass-by-value + move in setClientiAssegnati() per zero copie.
 *     - Idempotenza in aggiungiClienteAssegnato() come difesa contro duplicati.
 *
 * File successivo: models/Cliente.h
 * ────────────────────────────────────────────────────────────────────────────
 */
