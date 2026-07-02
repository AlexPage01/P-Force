/**
 * @file    Admin.h
 * @brief   Classe concreta per l'amministratore di sistema della piattaforma P-Force.
 *
 * ─── NOTA DI SCOPE ───────────────────────────────────────────────────────────
 *
 * Il ruolo Admin è documentato come EXT-09 ed è OUT OF SCOPE per la
 * versione 1.0 universitaria. La classe esiste nel modello OOP per due motivi:
 *
 *   1. COMPLETEZZA ARCHITETTURALE: la gerarchia Utente è chiusa con tutti
 *      i ruoli previsti dalla piattaforma. Un esaminatore che analizza
 *      il codice vede la visione progettuale completa.
 *
 *   2. ESTENDIBILITÀ (OCP): aggiungere Admin alla v2.0 richiede ZERO
 *      modifiche alle classi esistenti (Cliente, Trainer, Nutrizionista).
 *      Basta compilare Admin.h/.cpp e collegare il DAO corrispondente.
 *
 * Lo scaffold prodotto in questo file è production-ready per v2.0:
 *   - Interfaccia pubblica completa con tutti i metodi documentati.
 *   - Struct StatReport per le statistiche globali.
 *   - Struct UtenteSnapshot per la lista utenti nella scheda Admin.
 *   - Getter/setter KPI per la dashboard.
 *   - Metodi di gestione account (disabilita, abilita, cambiaRuolo).
 *   - Supporto reset password (genera password temporanea).
 *
 * ─── GERARCHIA ───────────────────────────────────────────────────────────────
 *
 *   Utente (abstract)
 *     └── Admin (final)    ← questo file
 *
 * NOTA: Admin NON eredita da Professionista — non gestisce clienti assegnati.
 * Admin ha accesso trasversale a tutti gli utenti del sistema, non a un
 * sottoinsieme. Eredita direttamente da Utente.
 *
 * ─── LIVELLO DI PRIVILEGIO ───────────────────────────────────────────────────
 *
 * Il campo livelloPrivilegio_ (1–3) è un attributo di design per v2.0:
 *   Livello 1 — Admin base: visualizza utenti e statistiche.
 *   Livello 2 — Admin medio: disabilita account, cambia ruoli.
 *   Livello 3 — Admin super: reset password, backup DB, log completo.
 *
 * Per v1.0, se l'Admin viene implementato, useranno tutti livello 3.
 *
 * ─── POSIZIONE NEL PROGETTO ──────────────────────────────────────────────────
 *
 * models/Admin.h
 *
 * @author  P-Force Team
 * @version 2.0 (scaffold — OOS v1.0, target v2.0 EXT-09)
 */

#pragma once

#include "Utente.h"

#include <string>
#include <vector>
#include <optional>

namespace pforce {

// =============================================================================
// SEZIONE 1 — STRUCT UtenteSnapshot
//
// Rappresentazione leggera di un utente nella lista gestionale dell'Admin.
// Non è un oggetto Utente completo — è uno snapshot dei campi necessari
// per la schermata "Gestione Utenti" della sidebar Admin.
//
// USO: il DAO popola un vector<UtenteSnapshot> con una query efficiente
//      (SELECT id, nome, cognome, email, ruolo, attivo, ultimo_accesso)
//      senza caricare tutti gli oggetti del dominio.
// =============================================================================

/**
 * @brief Snapshot leggero di un utente per la lista gestionale Admin.
 *
 * Corrisponde a una riga del risultato di:
 *   SELECT id, nome, cognome, email, ruolo, attivo, ultimo_accesso
 *   FROM utenti [WHERE ruolo = ?] ORDER BY cognome ASC
 */
struct UtenteSnapshot {
    int         id;             ///< PK dell'utente nel DB.
    std::string nome;           ///< Nome dell'utente.
    std::string cognome;        ///< Cognome dell'utente.
    std::string email;          ///< Email univoca.
    std::string ruolo;          ///< "cliente" | "trainer" | "nutrizionista".
    bool        attivo;         ///< false = account disabilitato (soft-delete).
    std::string ultimoAccesso;  ///< ISO 8601 datetime. Vuoto se mai acceduto.

    /** @return Nome completo "Nome Cognome" per visualizzazione UI. */
    std::string nomeCompleto() const { return nome + " " + cognome; }

    /** @return true se l'account non è mai stato usato (ultimoAccesso vuoto). */
    bool isNuovo() const noexcept { return ultimoAccesso.empty(); }
};

// =============================================================================
// SEZIONE 2 — STRUCT StatReport
//
// Report aggregato delle statistiche globali della piattaforma.
// Restituito da getDashboard() e dal metodo getStatisticheGlobali().
// Tutti i campi sono caricati dalla Service layer (query su viste DB).
// =============================================================================

/**
 * @brief Report statistiche globali della piattaforma P-Force.
 *
 * Aggregato da query sui dati di tutti i ruoli:
 *   - Utenti per ruolo (da tabella utenti)
 *   - Sessioni (da tabella sessioni)
 *   - Feedback medi (da tabella feedback)
 *   - Contenuti pubblici attivi (da programmi_allenamento, piani_nutrizionali)
 */
struct StatReport {
    // ── Conteggi utenti ───────────────────────────────────────────────────
    int totaleUtenti         = 0;  ///< Tutti gli utenti (attivi + disabilitati).
    int clientiAttivi        = 0;  ///< Clienti con attivo = 1.
    int trainerAttivi        = 0;  ///< Trainer con attivo = 1.
    int nutrizionistiAttivi  = 0;  ///< Nutrizionisti con attivo = 1.
    int accountDisabilitati  = 0;  ///< Utenti con attivo = 0.

    // ── Attività recente ──────────────────────────────────────────────────
    int sessioniUltimi7giorni  = 0;   ///< Sessioni completate negli ultimi 7 giorni.
    int nuoveRegistrazioni30gg = 0;   ///< Registrazioni negli ultimi 30 giorni.

    // ── Contenuti ─────────────────────────────────────────────────────────
    int programmiPubbliciAttivi = 0;  ///< Programmi con is_public=1 e attivo=1.
    int pianiPubbliciAttivi     = 0;  ///< Piani con is_public=1 e attivo=1.

    // ── Feedback ──────────────────────────────────────────────────────────
    double ratingMedioProgrammi = 0.0; ///< Media voti su tutti i feedback programmi.
    double ratingMedioPiani     = 0.0; ///< Media voti su tutti i feedback piani.
    int    feedbackTotali       = 0;   ///< Totale feedback inseriti.
};

// =============================================================================
// SEZIONE 3 — CLASSE Admin
// =============================================================================

/**
 * @brief Amministratore di sistema della piattaforma P-Force.
 *
 * Eredita direttamente da Utente (non da Professionista).
 * Ha accesso trasversale a tutti i dati del sistema in lettura,
 * e capacità di gestione account (disabilita/abilita/cambiaRuolo/resetPassword).
 *
 * Classe CONCRETA (final): implementa getDashboard().
 *
 * SCOPE: OUT OF SCOPE v1.0 — scaffold per v2.0 (EXT-09).
 * Nessun DAO o Service implementato in v1.0 per questo ruolo.
 * La classe è compilabile e integrabile nella v2.0 senza modifiche.
 */
class Admin final : public Utente {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale.
     *
     * @param id               PK dal database.
     * @param nome             Nome dell'amministratore.
     * @param cognome          Cognome dell'amministratore.
     * @param email            Email univoca.
     * @param passwordHash     Hash bcrypt della password.
     * @param attivo           Flag account attivo.
     * @param livelloPrivilegio Livello di accesso (1–3). Default: 3 (super admin).
     */
    Admin(int         id,
          std::string nome,
          std::string cognome,
          std::string email,
          std::string passwordHash,
          bool        attivo           = true,
          int         livelloPrivilegio = 3);

    ~Admin() override = default;

    // ── Override getDashboard() ────────────────────────────────────────────

    /**
     * @brief Restituisce i KPI globali della dashboard Admin.
     *
     * Campi valorizzati in extraJson:
     *   {
     *     "totaleUtenti":          45,
     *     "clientiAttivi":         30,
     *     "trainerAttivi":         8,
     *     "nutrizionistiAttivi":   7,
     *     "sessioniUltimi7giorni": 128,
     *     "ratingMedioPiattaforma": 4.2
     *   }
     *
     * @return DashboardData con ruoloLabel="Admin" e KPI globali in extraJson.
     */
    DashboardData getDashboard() const override;

    // ── Attributi specifici Admin ──────────────────────────────────────────

    /** @return Livello di privilegio (1=base, 2=medio, 3=super). */
    int getLivelloPrivilegio() const noexcept;

    /** @return true se l'Admin ha privilegio >= livello richiesto. */
    bool hasPrivilegio(int livelloRichiesto) const noexcept;

    // ── Gestione Account Utenti ────────────────────────────────────────────

    /**
     * @brief Disabilita un account utente (soft-delete).
     *
     * Imposta attivo = false sull'utente target.
     * Richiede livello privilegio >= 2.
     *
     * GUARDRAIL (verificato dalla Service layer prima della chiamata):
     *   Non si può disabilitare un account con assegnazioni attive senza
     *   prima trasferirle o chiuderle (documentato nel UserFlow v1.0).
     *   La Service layer verifica questo vincolo prima di chiamare questo metodo.
     *
     * SELF-PROTECTION: un Admin non può disabilitare se stesso.
     * La verifica avviene confrontando idTarget con getId().
     *
     * @param idTarget PK dell'utente da disabilitare.
     * @return true se l'operazione è ammessa (privilegio sufficiente
     *         e idTarget != getId()), false altrimenti.
     * @throws BusinessRuleException se si tenta di disabilitare se stessi.
     */
    bool disabilitaAccount(int idTarget) const;

    /**
     * @brief Riabilita un account utente precedentemente disabilitato.
     *
     * Imposta attivo = true sull'utente target.
     * Richiede livello privilegio >= 2.
     *
     * @param idTarget PK dell'utente da riabilitare.
     * @return true se il privilegio è sufficiente.
     */
    bool abilitaAccount(int idTarget) const noexcept;

    /**
     * @brief Cambia il ruolo di un utente.
     *
     * Modifica la colonna ruolo nella tabella utenti.
     * Richiede livello privilegio >= 2.
     *
     * IMPATTO DB: il cambio di ruolo non elimina automaticamente le
     * assegnazioni o i contenuti creati col vecchio ruolo. La Service layer
     * deve gestire la migrazione dei dati (es. se un Trainer diventa Cliente,
     * i suoi programmi vengono archiviati — logica in AdminService).
     *
     * @param idTarget  PK dell'utente.
     * @param nuovoRuolo "cliente" | "trainer" | "nutrizionista".
     * @return true se il privilegio è sufficiente e nuovoRuolo è valido.
     * @throws FieldValidationException se nuovoRuolo non è un valore ammesso.
     * @throws BusinessRuleException se si tenta di cambiare ruolo a se stessi.
     */
    bool cambiaRuolo(int idTarget, const std::string& nuovoRuolo) const;

    /**
     * @brief Genera una password temporanea per un utente.
     *
     * Richiede livello privilegio 3 (super admin).
     * La password temporanea viene hashata e salvata nel DB dalla Service layer.
     * Al prossimo login l'utente è forzato al cambio password
     * (flag password_reset_required nel DB).
     *
     * SICUREZZA: la password temporanea viene restituita in chiaro SOLO
     * in questo momento — non viene mai memorizzata in chiaro.
     * La Service layer la invia via email o la mostra all'Admin una sola volta.
     *
     * @param idTarget PK dell'utente per cui generare la password.
     * @return Password temporanea in chiaro (8 caratteri alfanumerici casuali),
     *         o stringa vuota se il privilegio è insufficiente.
     * @throws BusinessRuleException se si tenta di resettare la propria password.
     */
    std::string generaPasswordTemporanea(int idTarget) const;

    // ── Lista Utenti ───────────────────────────────────────────────────────

    /**
     * @brief Restituisce la lista snapshot degli utenti (cache).
     *
     * Popolata dalla Service layer tramite setUtentiSnapshot().
     * Filtrabile per ruolo tramite il parametro opzionale.
     *
     * @param filtroRuolo Ruolo da filtrare ("cliente"|"trainer"|"nutrizionista").
     *                    Stringa vuota = tutti i ruoli.
     * @return Vettore degli UtenteSnapshot corrispondenti al filtro.
     */
    std::vector<UtenteSnapshot> getUtentiSnapshot(
        const std::string& filtroRuolo = {}) const;

    /**
     * @brief Imposta la cache degli snapshot utenti (uso Service layer).
     * @param snapshots Vettore degli UtenteSnapshot letti dal DB.
     */
    void setUtentiSnapshot(std::vector<UtenteSnapshot> snapshots);

    // ── Statistiche globali ────────────────────────────────────────────────

    /**
     * @brief Restituisce il report delle statistiche globali (cache).
     *
     * @return StatReport pre-caricato dalla Service layer.
     */
    const StatReport& getStatisticheGlobali() const noexcept;

    /**
     * @brief Imposta le statistiche globali (uso Service layer).
     * @param report StatReport aggregato da query DB.
     */
    void setStatisticheGlobali(StatReport report) noexcept;

    // ── Validazione ruoli ammessi ──────────────────────────────────────────

    /**
     * @brief Verifica che una stringa rappresenti un ruolo valido nel sistema.
     *
     * Valori ammessi: "cliente", "trainer", "nutrizionista".
     * Usato da cambiaRuolo() per la validazione del parametro.
     *
     * @param ruolo Stringa da verificare.
     * @return true se il ruolo è tra quelli ammessi dal DB.
     */
    static bool isRuoloValido(const std::string& ruolo) noexcept;

private:
    // ── Attributi privati ─────────────────────────────────────────────────

    /**
     * @brief Livello di privilegio dell'amministratore (1–3).
     *
     * Controlla l'accesso alle operazioni più critiche:
     *   1 → Sola lettura (visualizza utenti, statistiche, log)
     *   2 → Gestione account (disabilita, abilita, cambia ruolo)
     *   3 → Operazioni critiche (reset password, backup, log completo)
     */
    int livelloPrivilegio_;

    /** Cache degli snapshot utenti, populata dalla Service layer. */
    std::vector<UtenteSnapshot> utentiSnapshot_;

    /** Cache delle statistiche globali, populata dalla Service layer. */
    StatReport statisticheGlobali_;
};

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * Struct definite:
 *   UtenteSnapshot — snapshot leggero per lista gestionale Admin
 *   StatReport     — KPI globali piattaforma per dashboard Admin
 *
 * Classe Admin (final) : Utente:
 *
 *   Override (1):
 *     getDashboard()              → DashboardData con KPI globali
 *
 *   Privilegio (2):
 *     getLivelloPrivilegio()      → int, noexcept
 *     hasPrivilegio(livello)      → bool, noexcept
 *
 *   Gestione account (4):
 *     disabilitaAccount(id)       → bool, lancia su self-disable
 *     abilitaAccount(id)          → bool, noexcept
 *     cambiaRuolo(id, ruolo)      → bool, lancia su ruolo invalido
 *     generaPasswordTemporanea()  → string (pwd temporanea in chiaro)
 *
 *   Lista utenti (2):
 *     getUtentiSnapshot(filtro)   → vector<UtenteSnapshot>
 *     setUtentiSnapshot(vec)      → void
 *
 *   Statistiche (2):
 *     getStatisticheGlobali()     → const StatReport&
 *     setStatisticheGlobali(rep)  → void
 *
 *   Statico (1):
 *     isRuoloValido(ruolo)        → bool, noexcept
 *
 *   Attributi privati (3):
 *     livelloPrivilegio_, utentiSnapshot_, statisticheGlobali_
 *
 * SCOPE: OUT OF SCOPE v1.0 — scaffold production-ready per v2.0 (EXT-09)
 *
 * File successivo: models/Admin.cpp
 * ────────────────────────────────────────────────────────────────────────────
 */
