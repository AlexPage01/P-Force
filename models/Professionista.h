/**
 * @file    Professionista.h
 * @brief   Classe astratta intermedia nella gerarchia degli utenti P-Force.
 *
 * ─── RUOLO ARCHITETTURALE ────────────────────────────────────────────────────
 *
 * Professionista si posiziona tra Utente e le classi concrete Trainer e
 * Nutrizionista. La sua esistenza è giustificata dal miglioramento M-03
 * della OOP Review v2.0:
 *
 *   PRIMA (v1.0):
 *     Utente → Trainer          (campi duplicati: clientiAssegnati)
 *     Utente → Nutrizionista    (campi duplicati: clientiAssegnati)
 *
 *   DOPO (v2.0):
 *     Utente → Professionista → Trainer
 *     Utente → Professionista → Nutrizionista
 *
 * Professionista porta i comportamenti e i dati COMUNI a entrambi i ruoli:
 *   - Lista degli id dei clienti assegnati.
 *   - Metodo getClientiAssegnati() / aggiungiCliente() / rimuoviCliente().
 *   - Conteggio clienti e verifica appartenenza.
 *   - Pure virtual getSpecializzazione() → le sottoclassi comunicano
 *     alla UI il proprio tipo senza richiedere dynamic_cast.
 *
 * ─── PRINCIPI SOLID APPLICATI ────────────────────────────────────────────────
 *
 *   SRP  — Professionista ha una sola responsabilità: tenere il registro
 *           dei clienti assegnati e fornire il contratto comune ai professionisti.
 *
 *   OCP  — Per aggiungere un terzo ruolo professionale (es. Fisioterapista)
 *           basta derivare da Professionista. Zero modifiche a Trainer e
 *           Nutrizionista.
 *
 *   LSP  — Trainer e Nutrizionista sono intercambiabili dove il codice
 *           richiede un Professionista* (es. visualizzazione lista professionisti).
 *
 *   DIP  — I Controller che devono solo sapere "quanti clienti ha questo
 *           professionista" ricevono Professionista& anziché Trainer& o
 *           Nutrizionista&, riducendo l'accoppiamento.
 *
 * ─── DESIGN CHOICE: clienti come vector<int> (non vector<Cliente*>) ──────────
 *
 * I clienti assegnati sono memorizzati come vector<int> di id, NON come
 * puntatori a oggetti Cliente. Questa scelta elimina la dipendenza circolare:
 *
 *   Trainer.h → include Cliente.h → include Trainer.h (CICLO!)
 *
 * La relazione Professionista → Cliente è di ASSOCIAZIONE (non composizione):
 * i clienti esistono indipendentemente dal professionista che li segue.
 * Conservare solo gli id e delegare il caricamento completo al DAO o alla
 * Service layer è il pattern corretto per le associazioni nel modello OOP.
 *
 * ─── POSIZIONE NEL PROGETTO ──────────────────────────────────────────────────
 *
 * models/Professionista.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include "Utente.h"

#include <string>
#include <vector>
#include <algorithm>  // std::find, std::remove

namespace pforce {

// ─── Classe Professionista ────────────────────────────────────────────────────

/**
 * @brief Classe astratta base per Trainer e Nutrizionista.
 *
 * Non è istanziabile direttamente: getSpecializzazione() e getDashboard()
 * sono pure virtual e richiedono implementazione nelle sottoclassi concrete.
 *
 * Gerarchia completa:
 *   Utente (abstract)
 *     ├── Cliente
 *     ├── Professionista (abstract)   ← questo file
 *     │     ├── Trainer
 *     │     └── Nutrizionista
 *     └── Admin
 */
class Professionista : public Utente {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore che delega l'inizializzazione dei dati anagrafici a Utente.
     *
     * Chiama esplicitamente il costruttore della classe base tramite
     * member initializer list. Questo è obbligatorio perché Utente non ha
     * un costruttore di default (quello con zero parametri).
     *
     * @param id           PK dal database.
     * @param nome         Nome del professionista.
     * @param cognome      Cognome del professionista.
     * @param email        Email univoca.
     * @param passwordHash Hash bcrypt della password.
     * @param attivo       Flag account attivo.
     */
    Professionista(int         id,
                   std::string nome,
                   std::string cognome,
                   std::string email,
                   std::string passwordHash,
                   bool        attivo = true);

    /**
     * @brief Destructor virtuale.
     *
     * Ridichiarato nella classe intermedia per chiarezza documentale.
     * Il compilatore lo tratterebbe comunque come virtual per ereditarietà
     * da Utente, ma la dichiarazione esplicita rende l'intento ovvio.
     */
    virtual ~Professionista() = default;

    // Copy e Move ereditati da Utente (copy=delete, move=default).
    // Non è necessario ridichiarare qui: le regole C++ propagano la
    // soppressione del copy costruttore dalla classe base alle derivate.

    // ── Metodi virtuali puri (contratto per Trainer e Nutrizionista) ──────

    /**
     * @brief Restituisce la specializzazione professionale leggibile.
     *
     * Permette ai Controller e alla View di identificare il tipo concreto
     * senza ricorrere a dynamic_cast o RTTI — rispetta il principio OCP.
     *
     * Implementazioni attese:
     *   Trainer::getSpecializzazione()       → "Personal Trainer"
     *   Nutrizionista::getSpecializzazione() → "Nutrizionista"
     *
     * @return Stringa descrittiva del ruolo professionale.
     */
    virtual std::string getSpecializzazione() const = 0;

    /**
     * @brief Metodo puro ereditato da Utente, rimane non implementato qui.
     *
     * Ogni sottoclasse concreta (Trainer, Nutrizionista) implementa la
     * propria versione di getDashboard() con i KPI specifici del ruolo.
     */
    // getDashboard() rimane pure virtual (ereditato da Utente, non implementato qui)

    // ── Gestione clienti assegnati ─────────────────────────────────────────

    /**
     * @brief Restituisce la lista degli id dei clienti assegnati.
     *
     * Restituisce const& per zero copie. Il chiamante non può modificare
     * la lista interna direttamente.
     *
     * Per ottenere gli oggetti Cliente completi dal Service layer:
     *   auto ids = trainer.getClientiAssegnatiIds();
     *   auto clienti = clienteService.findByIds(ids);
     *
     * @return Vettore degli id dei clienti assegnati a questo professionista.
     */
    const std::vector<int>& getClientiAssegnatiIds() const noexcept;

    /**
     * @brief Restituisce il numero di clienti assegnati.
     *
     * Usato dalla Service layer per verificare il limite massimo clienti
     * prima di aggiungerne uno nuovo (regola di business).
     *
     * @return Numero di clienti attualmente assegnati.
     */
    int getNumeroClientiAssegnati() const noexcept;

    /**
     * @brief Verifica se un cliente è già assegnato a questo professionista.
     *
     * Usato da AssegnazioneService per evitare duplicati prima di inserire
     * una nuova assegnazione nel DB.
     *
     * Complessità: O(n) sul numero di clienti assegnati. Accettabile per
     * le dimensioni tipiche di una palestra (< 100 clienti per professionista).
     * Per dataset grandi si userebbe direttamente una query SQL con WHERE.
     *
     * @param idCliente  Id del cliente da cercare.
     * @return true se idCliente è già nella lista.
     */
    bool hasClienteAssegnato(int idCliente) const noexcept;

    /**
     * @brief Aggiunge un cliente alla lista degli assegnati.
     *
     * CHIAMATO DAL DAO durante il caricamento dal DB, oppure dalla Service
     * layer dopo aver creato un'assegnazione. Non persiste nulla nel DB:
     * la persistenza è responsabilità del DAO (AssegnazioneDAO).
     *
     * Idempotente: se il cliente è già presente non aggiunge duplicati.
     *
     * @param idCliente  Id del cliente da aggiungere.
     */
    void aggiungiClienteAssegnato(int idCliente);

    /**
     * @brief Rimuove un cliente dalla lista degli assegnati.
     *
     * Chiamato dalla Service layer quando un'assegnazione viene terminata.
     * Non persiste nulla nel DB: la rimozione del record spetta al DAO.
     *
     * No-op silenzioso se il cliente non è presente (evita eccezioni
     * per condizioni di gara durante sincronizzazione).
     *
     * @param idCliente  Id del cliente da rimuovere.
     */
    void rimuoviClienteAssegnato(int idCliente) noexcept;

    /**
     * @brief Sostituisce l'intera lista dei clienti assegnati.
     *
     * Usato esclusivamente dal DAO durante il caricamento (hydration)
     * dell'oggetto dal DB. Permette di impostare lo stato iniziale
     * senza chiamare aggiungiClienteAssegnato() n volte.
     *
     * @param ids  Vettore degli id clienti letti dal DB.
     */
    void setClientiAssegnati(std::vector<int> ids);

protected:
    // ── Attributi protetti ─────────────────────────────────────────────────

    /**
     * @brief Lista degli id dei clienti assegnati a questo professionista.
     *
     * Perché protected e non private?
     *   Trainer e Nutrizionista potrebbero necessitare di accesso diretto
     *   ottimizzato in alcuni contesti (es. serializzazione DTO nei Mapper).
     *   Esponiamo l'attributo al livello della gerarchia ma non all'esterno.
     *
     *   Alternativa scartata: tenerlo private e forzare l'uso di getter.
     *   Il getter getClientiAssegnatiIds() è sufficiente per l'accesso
     *   dall'esterno della gerarchia; protected permette l'accesso diretto
     *   alle sottoclassi senza overhead di chiamata a funzione nei loop.
     *
     * Convenzione:
     *   Non modificare clientiAssegnatiIds_ direttamente nelle sottoclassi.
     *   Usare sempre i metodi aggiungi/rimuovi/set definiti in questa classe.
     */
    std::vector<int> clientiAssegnatiIds_;
};

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * Classe:          Professionista (abstract)
 * Eredita da:      Utente (abstract)
 * Namespace:       pforce
 *
 * Metodi pure virtual (da implementare nelle sottoclassi):
 *   - getSpecializzazione() : string          [NUOVO — Professionista]
 *   - getDashboard()        : DashboardData   [ereditato da Utente]
 *
 * Metodi pubblici concreti (implementati in Professionista.cpp):
 *   - getClientiAssegnatiIds()      → const vector<int>&, noexcept
 *   - getNumeroClientiAssegnati()   → int, noexcept
 *   - hasClienteAssegnato(id)       → bool, noexcept
 *   - aggiungiClienteAssegnato(id)  → void  (idempotente)
 *   - rimuoviClienteAssegnato(id)   → void, noexcept (no-op se assente)
 *   - setClientiAssegnati(vector)   → void  (uso esclusivo DAO)
 *
 * Attributi protetti:
 *   - clientiAssegnatiIds_ : vector<int>
 *
 * Posizione OOP Review v2.0:
 *   Implementa il miglioramento M-03 — elimina la duplicazione tra
 *   Trainer e Nutrizionista introducendo la classe intermedia.
 *
 * File successivo: models/Professionista.cpp
 * ────────────────────────────────────────────────────────────────────────────
 */
