/**
 * @file    Trainer.h
 * @brief   Classe concreta per il professionista del fitness nella piattaforma P-Force.
 *
 * ─── RUOLO ARCHITETTURALE ────────────────────────────────────────────────────
 *
 * Trainer è la sottoclasse concreta di Professionista che modella il
 * personal trainer: crea e gestisce programmi di allenamento, amministra
 * la libreria esercizi globale e monitora l'aderenza dei clienti assegnati.
 *
 * ─── GERARCHIA ───────────────────────────────────────────────────────────────
 *
 *   Utente (abstract)
 *     └── Professionista (abstract)
 *           └── Trainer (final)    ← questo file
 *
 * ─── INTERFACCIA IMPLEMENTATA: IProgrammaManager (M-02 v2.0) ────────────────
 *
 * In v1.0 Trainer implementava IContentCreator generica — violazione LSP:
 * Trainer e Nutrizionista erano "intercambiabili" tramite IContentCreator*
 * ma restituivano oggetti completamente diversi.
 *
 * In v2.0 Trainer implementa IProgrammaManager (dichiarata in questo file):
 *   - Tipi di ritorno concreti: ProgrammaAllenamento, AssegnazioneProgramma
 *   - Nessun cast necessario nel Controller
 *   - Il polimorfismo è reale e verificabile a compile-time
 *   - Nutrizionista implementa IPianoNutrizionaleManager (interfaccia diversa)
 *   → LSP rispettato: Trainer e Nutrizionista non sono più "intercambiabili"
 *     dove non lo devono essere.
 *
 * ─── DESIGN CHOICE: programmi come vector<int> (id) ─────────────────────────
 *
 * Analogamente ai clienti in Professionista, i programmi creati dal Trainer
 * sono memorizzati come vector<int> di id nel modello OOP.
 * La ragione è la stessa: evitare dipendenze circolari e ownership ambigua.
 * La Service layer carica i ProgrammaAllenamento completi tramite DAO.
 *
 * ─── POSIZIONE NEL PROGETTO ──────────────────────────────────────────────────
 *
 * models/Trainer.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include "Professionista.h"

#include <string>
#include <vector>
#include <optional>

namespace pforce {

// =============================================================================
// SEZIONE 1 — INTERFACCIA IProgrammaManager (M-02 OOP Review v2.0)
//
// Dichiarata in questo header perché Trainer ne è l'unico implementore.
// In un progetto con più tipi di "creatori di programmi" andrebbe
// in models/interfaces/IProgrammaManager.h separato.
//
// PRINCIPIO ISP (Interface Segregation):
//   L'interfaccia espone SOLO le operazioni sui programmi di allenamento.
//   Nessuna operazione sui piani nutrizionali, nessuna generica creaContenuto().
//   Il Controller che usa Trainer tramite IProgrammaManager& non vede
//   nulla che non sia legato ai programmi.
// =============================================================================

/**
 * @brief Contratto per la gestione dei programmi di allenamento.
 *
 * Sostituisce IContentCreator generica (eliminata in v2.0, M-02).
 * Implementata esclusivamente da Trainer.
 *
 * Le firme dei metodi usano tipi concreti (non void* o Object generico):
 * il compilatore verifica la correttezza a compile-time, non a runtime.
 */
class IProgrammaManager {
public:
    virtual ~IProgrammaManager() = default;

    /**
     * @brief Crea un nuovo programma di allenamento nella libreria del Trainer.
     *
     * Non persiste nel DB: la persistenza è responsabilità del DAO
     * (ProgrammaDAO::insert) chiamato dalla Service layer dopo questo metodo.
     * Restituisce l'id del programma creato (0 se transient).
     *
     * @param titolo      Titolo del programma (es. "Massa Invernale 12 Settimane").
     * @param idObiettivo FK sulla tabella obiettivi (es. 1=Massa, 2=Dimagrimento).
     * @param livello     "principiante" | "intermedio" | "avanzato".
     * @param descrizione Descrizione estesa (opzionale).
     * @param isPublic    true = visibile nel catalogo pubblico ai Clienti.
     * @return            Id del nuovo programma (assegnato dal DB dopo INSERT).
     *                    Questo metodo restituisce 0 — l'id reale lo imposta il DAO.
     */
    virtual int creaProgramma(const std::string& titolo,
                              int                idObiettivo,
                              const std::string& livello,
                              const std::string& descrizione = {},
                              bool               isPublic    = false) = 0;

    /**
     * @brief Modifica i metadati di un programma esistente.
     *
     * @param idProgramma  PK del programma da modificare.
     * @param nuovoTitolo  Nuovo titolo (vuoto = non modificare).
     * @param nuovoLivello Nuovo livello (vuoto = non modificare).
     * @param nuovaDesc    Nuova descrizione (vuoto = non modificare).
     * @return true se la modifica è stata accettata, false se idProgramma
     *         non appartiene a questo Trainer.
     */
    virtual bool modificaProgramma(int                idProgramma,
                                   const std::string& nuovoTitolo  = {},
                                   const std::string& nuovoLivello = {},
                                   const std::string& nuovaDesc    = {}) = 0;

    /**
     * @brief Rimuove un programma dalla libreria del Trainer.
     *
     * PRE-CONDIZIONE: il programma non deve avere assegnazioni attive.
     * La verifica è responsabilità della Service layer prima di chiamare
     * questo metodo. Se eseguita, lancia BusinessRuleException.
     *
     * @param idProgramma  PK del programma da eliminare.
     * @return true se la rimozione è riuscita, false se idProgramma
     *         non appartiene a questo Trainer.
     */
    virtual bool eliminaProgramma(int idProgramma) = 0;

    /**
     * @brief Assegna un programma a un cliente.
     *
     * Crea concettualmente un'AssegnazioneProgramma.
     * La persistenza dell'assegnazione nel DB (tabella assegnazioni_programmi)
     * è responsabilità della Service layer dopo questa chiamata.
     *
     * @param idCliente   PK del Cliente da assegnare.
     * @param idProgramma PK del programma da assegnare.
     * @param dataInizio  Data inizio in formato ISO 8601 "YYYY-MM-DD".
     * @param note        Note opzionali sull'assegnazione.
     * @return            true se l'assegnazione è valida (cliente è tra i
     *                    clienti assegnati al Trainer), false altrimenti.
     */
    virtual bool assegnaProgramma(int                idCliente,
                                  int                idProgramma,
                                  const std::string& dataInizio,
                                  const std::string& note = {}) = 0;
};

// =============================================================================
// SEZIONE 2 — STRUCT AderenzaReport
//
// Struttura dati leggera per il report di aderenza di un singolo cliente.
// Restituita da getAderenzaCliente() per la visualizzazione nel pannello
// "I miei Clienti" della sidebar del Trainer.
// =============================================================================

/**
 * @brief Report di aderenza di un Cliente per il pannello del Trainer.
 *
 * Aggregato da:
 *   - Vista DB v_aderenza_settimanale (aderenza settimana corrente)
 *   - COUNT sessioni completate (storico)
 *   - Ultimo accesso dal campo ultimo_accesso in utenti
 */
struct AderenzaReport {
    int         idCliente;              ///< PK del cliente.
    std::string nomeCliente;            ///< Nome completo per visualizzazione.
    double      aderenzaSettimanale;    ///< % aderenza settimana corrente (0–100).
    double      aderenzaStorica;        ///< % aderenza media tutta la storia.
    int         sessioniTotali;         ///< Totale sessioni completate con questo Trainer.
    int         sessioniSettimana;      ///< Sessioni completate nella settimana corrente.
    std::string ultimoAccesso;          ///< ISO 8601 datetime dell'ultimo login.
    std::optional<int> idProgrammaAttivo; ///< PK programma assegnato attualmente.
};

// =============================================================================
// SEZIONE 3 — CLASSE Trainer
// =============================================================================

/**
 * @brief Personal trainer della piattaforma P-Force.
 *
 * Eredita da Professionista (gestione clienti assegnati) e implementa
 * IProgrammaManager (gestione CRUD programmi di allenamento).
 *
 * Classe CONCRETA: implementa getDashboard() e getSpecializzazione()
 * ereditati come pure virtual da Professionista/Utente.
 * Classe FINAL: non derivabile ulteriormente.
 */
class Trainer final : public Professionista, public IProgrammaManager {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale.
     *
     * Delega l'inizializzazione anagrafica a Professionista (che a sua
     * volta delega a Utente). La lista dei programmi e dei clienti assegnati
     * viene popolata successivamente dal DAO tramite i setter dedicati.
     *
     * @param id           PK dal database.
     * @param nome         Nome del trainer.
     * @param cognome      Cognome del trainer.
     * @param email        Email univoca.
     * @param passwordHash Hash bcrypt della password.
     * @param attivo       Flag account attivo.
     * @param specializ.   Specializzazione descrittiva (es. "Bodybuilding",
     *                     "Functional Training"). Default: "Personal Trainer".
     */
    Trainer(int         id,
            std::string nome,
            std::string cognome,
            std::string email,
            std::string passwordHash,
            bool        attivo          = true,
            std::string specializzazione = "Personal Trainer");

    ~Trainer() override = default;

    // ── Override pure virtual da Professionista/Utente ────────────────────

    /**
     * @brief Restituisce la specializzazione professionale del Trainer.
     *
     * Usato dalla View per il badge di ruolo nella UI ("Personal Trainer",
     * "Coach Functional", ecc.) senza ricorrere a dynamic_cast.
     *
     * @return Stringa specializzazione impostata al costruttore.
     */
    std::string getSpecializzazione() const override;

    /**
     * @brief Restituisce i KPI della dashboard del Trainer.
     *
     * Campi valorizzati in extraJson:
     *   {
     *     "clientiAttivi":       8,
     *     "sessioniSettimana":   23,
     *     "aderenzaMedia":       76.5,
     *     "programmiCreati":     5,
     *     "programmiPubblici":   3
     *   }
     *
     * @return DashboardData con ruoloLabel="Trainer" e KPI in extraJson.
     */
    DashboardData getDashboard() const override;

    // ── Implementazione IProgrammaManager ─────────────────────────────────

    /**
     * @brief Crea un nuovo programma di allenamento.
     *
     * Aggiunge l'id del nuovo programma alla lista programmiIds_.
     * La persistenza effettiva avviene nella Service layer tramite DAO.
     *
     * {@inheritDoc IProgrammaManager::creaProgramma}
     */
    int creaProgramma(const std::string& titolo,
                      int                idObiettivo,
                      const std::string& livello,
                      const std::string& descrizione = {},
                      bool               isPublic    = false) override;

    /**
     * @brief Modifica un programma esistente nella libreria.
     *
     * Verifica che idProgramma appartenga a questo Trainer (sia in
     * programmiIds_) prima di accettare la modifica.
     *
     * {@inheritDoc IProgrammaManager::modificaProgramma}
     */
    bool modificaProgramma(int                idProgramma,
                           const std::string& nuovoTitolo  = {},
                           const std::string& nuovoLivello = {},
                           const std::string& nuovaDesc    = {}) override;

    /**
     * @brief Elimina un programma dalla libreria del Trainer.
     *
     * Verifica ownership e rimuove l'id da programmiIds_.
     * NON verifica assegnazioni attive: responsabilità del Service layer.
     *
     * {@inheritDoc IProgrammaManager::eliminaProgramma}
     */
    bool eliminaProgramma(int idProgramma) override;

    /**
     * @brief Assegna un programma a un cliente assegnato.
     *
     * Verifica che il cliente sia in clientiAssegnatiIds_ (ereditato da
     * Professionista) e che il programma sia in programmiIds_.
     *
     * {@inheritDoc IProgrammaManager::assegnaProgramma}
     */
    bool assegnaProgramma(int                idCliente,
                          int                idProgramma,
                          const std::string& dataInizio,
                          const std::string& note = {}) override;

    // ── Gestione libreria programmi ────────────────────────────────────────

    /**
     * @brief Restituisce la lista degli id dei programmi creati dal Trainer.
     *
     * @return const ref al vettore degli id programmi.
     */
    const std::vector<int>& getProgrammiIds() const noexcept;

    /**
     * @brief Restituisce il numero di programmi creati.
     * @return Conteggio programmi nella libreria del Trainer.
     */
    int getNumeroProgrammi() const noexcept;

    /**
     * @brief Verifica se il Trainer è proprietario di un programma.
     *
     * @param idProgramma PK del programma da verificare.
     * @return true se idProgramma è in programmiIds_.
     */
    bool haProgramma(int idProgramma) const noexcept;

    /**
     * @brief Aggiunge l'id di un programma alla libreria.
     *
     * Chiamato dal DAO durante il caricamento (hydration) oppure dalla
     * Service layer dopo la persistenza di un nuovo programma.
     * Idempotente: no duplicati.
     *
     * @param idProgramma PK del programma da aggiungere.
     */
    void aggiungiProgramma(int idProgramma);

    /**
     * @brief Rimuove l'id di un programma dalla libreria.
     *
     * Chiamato dalla Service layer dopo l'eliminazione fisica dal DB.
     * No-op se il programma non è presente.
     *
     * @param idProgramma PK del programma da rimuovere.
     */
    void rimuoviProgramma(int idProgramma) noexcept;

    /**
     * @brief Sostituisce l'intera lista dei programmi.
     *
     * Uso esclusivo del DAO durante il caricamento iniziale.
     *
     * @param ids Vettore degli id programmi letti dal DB.
     */
    void setProgrammiIds(std::vector<int> ids);

    // ── Monitoring dei clienti ─────────────────────────────────────────────

    /**
     * @brief Restituisce il report di aderenza per un cliente specifico.
     *
     * Nella versione del modello OOP questo metodo restituisce un report
     * con i campi pre-valorizzati dalla Service layer (che ha eseguito
     * le query necessarie). Trainer non accede direttamente al DB.
     *
     * USO TIPICO (Service layer):
     *   auto report = trainerService.getAderenzaCliente(trainer, idCliente);
     *   // Internamente: trainer.setAderenzaReports(reports)
     *   //               poi trainer.getAderenzaCliente(idCliente)
     *
     * @param idCliente PK del cliente di cui recuperare il report.
     * @return AderenzaReport con i dati di aderenza, o nullopt se il
     *         cliente non è assegnato a questo Trainer o i dati non sono
     *         stati caricati.
     */
    std::optional<AderenzaReport> getAderenzaCliente(int idCliente) const;

    /**
     * @brief Imposta la cache dei report di aderenza.
     *
     * Chiamato dalla Service layer dopo aver eseguito le query di aderenza
     * per tutti i clienti del Trainer. Popola la cache interna che viene
     * restituita da getAderenzaCliente().
     *
     * @param reports Vettore dei report per tutti i clienti assegnati.
     */
    void setAderenzaReports(std::vector<AderenzaReport> reports);

    // ── Statistiche aggregate per la dashboard ─────────────────────────────

    /**
     * @brief Imposta il numero di sessioni della settimana corrente.
     *
     * Valore calcolato dalla Service layer tramite vista DB.
     * Usato da getDashboard() per il KPI "sessioni settimana".
     *
     * @param n Numero di sessioni completate dai clienti questa settimana.
     */
    void setSessioniSettimana(int n) noexcept;

    /**
     * @brief Imposta l'aderenza media di tutti i clienti.
     *
     * @param pct Percentuale media (0.0–100.0).
     */
    void setAderenzaMedia(double pct) noexcept;

    /**
     * @brief Imposta il numero di programmi pubblici nel catalogo.
     *
     * @param n Numero di programmi con is_public = 1.
     */
    void setProgrammiPubblici(int n) noexcept;

private:
    // ── Attributi privati ─────────────────────────────────────────────────

    /** Specializzazione professionale (es. "Bodybuilding", "CrossFit"). */
    std::string specializzazione_;

    /**
     * @brief Lista degli id dei programmi creati da questo Trainer.
     *
     * Stessa logica di clientiAssegnatiIds_ in Professionista:
     * solo id per evitare dipendenze circolari con ProgrammaAllenamento.
     * La Service layer carica gli oggetti completi tramite DAO.
     */
    std::vector<int> programmiIds_;

    /** Cache dei report di aderenza, popolata dalla Service layer. */
    std::vector<AderenzaReport> aderenzaReports_;

    /** KPI per la dashboard — impostati dalla Service layer. */
    int    sessioniSettimana_  = 0;     ///< Sessioni completate dai clienti questa settimana.
    double aderenzaMedia_      = 0.0;   ///< % aderenza media di tutti i clienti.
    int    programmiPubblici_  = 0;     ///< Programmi visibili nel catalogo pubblico.
};

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * Classi definite in questo header:
 *
 *   IProgrammaManager (interfaccia pura):
 *     creaProgramma()     → int
 *     modificaProgramma() → bool
 *     eliminaProgramma()  → bool
 *     assegnaProgramma()  → bool
 *
 *   AderenzaReport (struct):
 *     idCliente, nomeCliente, aderenzaSettimanale, aderenzaStorica,
 *     sessioniTotali, sessioniSettimana, ultimoAccesso, idProgrammaAttivo
 *
 *   Trainer (final) : Professionista, IProgrammaManager:
 *
 *     Override pure virtual (2):
 *       getSpecializzazione() → string
 *       getDashboard()        → DashboardData
 *
 *     IProgrammaManager (4 override):
 *       creaProgramma(), modificaProgramma(),
 *       eliminaProgramma(), assegnaProgramma()
 *
 *     Gestione programmi (5):
 *       getProgrammiIds(), getNumeroProgrammi(), haProgramma(),
 *       aggiungiProgramma(), rimuoviProgramma(), setProgrammiIds()
 *
 *     Monitoring clienti (2):
 *       getAderenzaCliente(), setAderenzaReports()
 *
 *     KPI dashboard setters (3):
 *       setSessioniSettimana(), setAderenzaMedia(), setProgrammiPubblici()
 *
 *     Attributi privati (5):
 *       specializzazione_, programmiIds_, aderenzaReports_,
 *       sessioniSettimana_, aderenzaMedia_, programmiPubblici_
 *
 * Ereditarietà multipla: Professionista + IProgrammaManager
 *   Giustificazione: non è diamond inheritance (IProgrammaManager non
 *   deriva da niente). La MI è usata solo per aggiungere l'interfaccia
 *   contrattuale — pattern consolidato in C++ per i mixin/interfacce.
 *
 * File successivo: models/Trainer.cpp
 * ────────────────────────────────────────────────────────────────────────────
 */
