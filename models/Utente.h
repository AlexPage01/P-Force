/**
 * @file    Utente.h
 * @brief   Classe base astratta per tutti gli attori della piattaforma P-Force.
 *
 * RUOLO ARCHITETTURALE (MVC — Model layer):
 *   Utente è la radice della gerarchia OOP degli utenti.
 *   È una pure entity class: contiene SOLO dati anagrafici e il contratto
 *   getDashboard() che ogni ruolo concreto deve implementare.
 *
 * DECISIONI DI DESIGN (v2.0 — OOP Review):
 *   - Auth rimossa da Utente → delegata ad AuthService (SRP, M-01).
 *   - ruolo : RuoloEnum rimosso dal modello OOP (M-11); mantenuto solo
 *     nel DB come discriminatore STI (Single Table Inheritance).
 *   - passwordHash è protected (non private) per permettere ad AuthService
 *     di verificare le credenziali tramite metodo helper getPasswordHash().
 *   - getDashboard() è pure virtual: Utente non è istanziabile direttamente.
 *   - Destructor virtual obbligatorio: la gerarchia usa puntatori a base.
 *
 * DIPENDENZE:
 *   - Nessuna dipendenza da altri layer (il Model non conosce DAO né View).
 *   - DashboardData è una struct forward-declared qui, definita in
 *     models/DashboardData.h per evitare dipendenze circolari.
 *
 * POSIZIONE NEL PROGETTO: models/Utente.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include <string>
#include <chrono>

namespace pforce {

// ─── Forward declarations ─────────────────────────────────────────────────────

/**
 * @brief Struttura dati che ogni ruolo restituisce per la propria dashboard.
 *
 * Ognuna delle sottoclassi concrete (Cliente, Trainer, Nutrizionista, Admin)
 * riempe questa struttura con i KPI specifici del proprio ruolo.
 * Il Controller la riceve e la serializza verso la View (HTML/JS).
 *
 * Campi comuni a tutti i ruoli; i campi specifici sono ignorati se vuoti.
 */
struct DashboardData {
    std::string ruoloLabel;          ///< "Cliente", "Trainer", "Nutrizionista", "Admin"
    std::string benvenuto;           ///< "Ciao, Marco!"
    int         notificheNonLette;   ///< Badge notifiche nella sidebar

    // Estensibile per ruolo nei file .cpp derivati tramite subclassing futuro
    // oppure tramite un campo extra freeform JSON per la View.
    std::string extraJson;           ///< Payload aggiuntivo role-specific (JSON string)
};

// ─── Classe Utente ─────────────────────────────────────────────────────────────

/**
 * @brief Classe base astratta di tutti gli utenti della piattaforma.
 *
 * Non può essere istanziata direttamente (getDashboard() è pure virtual).
 * Rappresenta l'identità anagrafica e l'account base comune a tutti i ruoli.
 *
 * Gerarchia:
 *   Utente (abstract)
 *     ├── Cliente
 *     ├── Professionista (abstract)
 *     │     ├── Trainer
 *     │     └── Nutrizionista
 *     └── Admin
 */
class Utente {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale.
     *
     * Usato dal DAO quando ricostruisce un oggetto Utente dal database.
     * dataRegistrazione viene impostata automaticamente a now() se zero.
     *
     * @param id            Primary key dal database (0 = non persistito ancora).
     * @param nome          Nome dell'utente.
     * @param cognome       Cognome dell'utente.
     * @param email         Indirizzo email (univoco nel DB, colonna UNIQUE).
     * @param passwordHash  Hash bcrypt della password (non la password in chiaro).
     * @param attivo        Flag soft-delete: false = account disabilitato.
     */
    Utente(int                id,
           std::string        nome,
           std::string        cognome,
           std::string        email,
           std::string        passwordHash,
           bool               attivo = true);

    /**
     * @brief Destructor virtuale.
     *
     * OBBLIGATORIO in presenza di ereditarietà e puntatori a base.
     * Garantisce che il destructor della sottoclasse corretta venga invocato
     * quando un oggetto viene distrutto tramite Utente*.
     */
    virtual ~Utente() = default;

    // Disabilitiamo la copia per evitare slice accidentale della gerarchia.
    // Il trasferimento tramite unique_ptr<Utente> è l'idioma corretto.
    Utente(const Utente&)            = delete;
    Utente& operator=(const Utente&) = delete;

    // Move semantics abilitate: il DAO può trasferire ownership.
    Utente(Utente&&)                 = default;
    Utente& operator=(Utente&&)      = default;

    // ── Metodo virtuale puro ───────────────────────────────────────────────

    /**
     * @brief Restituisce i dati della dashboard specifica per il ruolo.
     *
     * Ogni sottoclasse concreta implementa questo metodo popolando la
     * struttura DashboardData con i KPI propri del ruolo.
     *
     * @return DashboardData struttura pronta per la serializzazione JSON
     *         verso la View HTML/JS.
     */
    virtual DashboardData getDashboard() const = 0;

    // ── Getters ───────────────────────────────────────────────────────────

    /** @return Primary key del record nel DB. 0 se non ancora persistito. */
    int getId() const noexcept;

    /** @return Nome dell'utente. */
    const std::string& getNome() const noexcept;

    /** @return Cognome dell'utente. */
    const std::string& getCognome() const noexcept;

    /** @return Nome e cognome concatenati ("Marco Rossi"). */
    std::string getNomeCompleto() const;

    /** @return Indirizzo email. */
    const std::string& getEmail() const noexcept;

    /** @return true se l'account è attivo (non soft-deleted). */
    bool isAttivo() const noexcept;

    /**
     * @brief Restituisce l'hash della password.
     *
     * Usato ESCLUSIVAMENTE da AuthService per la verifica delle credenziali.
     * Non esporre questo dato alla View o ai Controller di presentazione.
     *
     * @return Hash bcrypt della password.
     */
    const std::string& getPasswordHash() const noexcept;

    // ── Setters (validazione delegata a Validator nella Service layer) ─────

    /**
     * @brief Aggiorna nome e cognome.
     * @param nome    Nuovo nome (non vuoto).
     * @param cognome Nuovo cognome (non vuoto).
     */
    void setNomeCompleto(const std::string& nome, const std::string& cognome);

    /**
     * @brief Aggiorna l'indirizzo email.
     *
     * La Service layer deve verificare l'unicità nel DB prima di chiamare
     * questo setter; qui non viene effettuata validazione di unicità.
     *
     * @param email Nuovo indirizzo email.
     */
    void setEmail(const std::string& email);

    /**
     * @brief Aggiorna l'hash della password.
     *
     * Chiamato da AuthService dopo il cambio password riuscito.
     * Riceve direttamente l'hash, mai la password in chiaro.
     *
     * @param nuovoHash Nuovo hash bcrypt.
     */
    void setPasswordHash(const std::string& nuovoHash);

    /**
     * @brief Imposta lo stato attivo/disabilitato dell'account.
     *
     * Usato dall'Admin (v2.0) per il soft-delete degli utenti.
     * Non cancella il record dal DB: imposta attivo = false.
     *
     * @param stato true = account abilitato, false = disabilitato.
     */
    void setAttivo(bool stato) noexcept;

    // ── Utilità ───────────────────────────────────────────────────────────

    /**
     * @brief Confronto per identità (basato su id DB).
     *
     * Due oggetti Utente con lo stesso id rappresentano lo stesso record.
     *
     * @param altro L'altro utente con cui confrontare.
     * @return true se gli id coincidono.
     */
    bool operator==(const Utente& altro) const noexcept;

protected:
    // ── Attributi (tutti privati; accessibili alle sottoclassi solo via getter) ──

    int         id_;            ///< PK dal database. 0 = transient (non ancora salvato).
    std::string nome_;          ///< Nome dell'utente.
    std::string cognome_;       ///< Cognome dell'utente.
    std::string email_;         ///< Email univoca (UNIQUE constraint nel DB).
    std::string passwordHash_;  ///< Hash bcrypt. Mai esporre la password in chiaro.
    bool        attivo_;        ///< Soft-delete flag: false = account disabilitato.
};

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * Classe:          Utente (abstract)
 * Pattern:         Base class per gerarchia OOP
 * Namespace:       pforce
 *
 * Metodi pubblici: 12
 *   - Costruttore principale (1)
 *   - Destructor virtual default (1)
 *   - getDashboard() pure virtual (1)
 *   - Getters: getId, getNome, getCognome, getNomeCompleto,
 *              getEmail, isAttivo, getPasswordHash (7)
 *   - Setters: setNomeCompleto, setEmail, setPasswordHash, setAttivo (4)
 *   - Utility: operator== (1)
 *
 * Attributi protected: 6
 *   id_, nome_, cognome_, email_, passwordHash_, attivo_
 *
 * Scelte architetturali notevoli:
 *   1. Copy disabilitata (delete) → no object slicing accidentale.
 *   2. Move abilitato (default) → compatibile con vector<unique_ptr<Utente>>.
 *   3. passwordHash_ protected (non private) ma esposto solo a AuthService
 *      tramite getter getPasswordHash() — bilanciamento incapsulamento/usabilità.
 *   4. ruolo NON presente: il tipo concreto (Cliente, Trainer...) è il ruolo.
 *   5. DashboardData forward-declared nello stesso header per semplicità;
 *      in un progetto più grande andrebbe in models/DashboardData.h.
 *
 * File successivo: models/Utente.cpp
 * ────────────────────────────────────────────────────────────────────────────
 */
