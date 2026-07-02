/**
 * @file    Nutrizionista.h
 * @brief   Classe concreta per il nutrizionista della piattaforma P-Force.
 *
 * ─── RUOLO ARCHITETTURALE ────────────────────────────────────────────────────
 *
 * Nutrizionista è la sottoclasse concreta di Professionista che modella
 * l'esperto di nutrizione: crea piani alimentari strutturati, invia consigli
 * giornalieri personalizzati e monitora l'aderenza dei clienti assegnati.
 *
 * ─── GERARCHIA ───────────────────────────────────────────────────────────────
 *
 *   Utente (abstract)
 *     └── Professionista (abstract)
 *           └── Nutrizionista (final)    ← questo file
 *
 * ─── INTERFACCIA IMPLEMENTATA: IPianoNutrizionaleManager (M-02 v2.0) ─────────
 *
 * Simmetrica a IProgrammaManager in Trainer.h. Entrambe sostituiscono
 * l'obsoleta IContentCreator generica (eliminata in v2.0).
 *
 * Il vantaggio concreto (LSP rispettato):
 *   - IProgrammaManager*   → garantisce operazioni su ProgrammaAllenamento
 *   - IPianoNutrizionaleManager* → garantisce operazioni su PianoNutrizionale
 *   - Nessuna possibilità di confondere Trainer e Nutrizionista tramite
 *     un puntatore a interfaccia comune troppo generica.
 *
 * ─── M-09: aggiungiPasto RIMOSSO da Nutrizionista ───────────────────────────
 *
 * In v1.0 Nutrizionista aveva aggiungiPasto() e aggiungiAlimentoPasto()
 * direttamente. Questo violava il principio "Tell Don't Ask":
 *
 *   PRIMA (v1.0 — violazione):
 *     nutrizionista.aggiungiPasto(pianoId, nome, ordine)
 *     → Nutrizionista chiedeva i dati al piano, li modificava, li rimetteva
 *       → Feature Envy: Nutrizionista faceva il lavoro di PianoNutrizionale
 *
 *   DOPO (v2.0 — M-09 applicato):
 *     piano.aggiungiPasto(nome, ordine)
 *     → PianoNutrizionale gestisce la propria struttura
 *     → Nutrizionista è orchestratore, non esecutore
 *
 * Nutrizionista NON ha metodi aggiungiPasto/aggiungiAlimentoPasto.
 * La Service layer chiama piano.aggiungiPasto() direttamente.
 *
 * ─── ConsiglioGiornaliero ────────────────────────────────────────────────────
 *
 * Il ConsiglioGiornaliero è una struct leggera definita in questo header
 * (forward declaration nell'header, definizione nel .cpp) che rappresenta
 * il messaggio/consiglio inviato dal Nutrizionista a un Cliente specifico.
 * Corrisponde alla tabella consiglio_giornaliero nel DB.
 *
 * ─── POSIZIONE NEL PROGETTO ──────────────────────────────────────────────────
 *
 * models/Nutrizionista.h
 *
 * @author  P-Force Team
 * @version 2.0
 */

#pragma once

#include "Professionista.h"
#include "Trainer.h"          // riusa AderenzaReport (definita in Trainer.h)

#include <string>
#include <vector>
#include <optional>

namespace pforce {

// =============================================================================
// SEZIONE 1 — STRUCT ConsiglioGiornaliero
//
// Rappresenta un consiglio nutrizionale personalizzato inviato dal
// Nutrizionista a uno specifico Cliente. Corrisponde alla tabella
// consiglio_giornaliero nel database.
//
// DESIGN CHOICE: struct (non class) perché è un semplice aggregato dati.
// Non ha invarianti da proteggere — tutti i campi sono public per accesso
// diretto. Il DAO la costruisce per valore e la inserisce/legge dal DB.
// =============================================================================

/**
 * @brief Consiglio nutrizionale inviato dal Nutrizionista a un Cliente.
 *
 * Corrisponde alla tabella consiglio_giornaliero:
 *   id, id_nutrizionista, id_cliente, titolo, testo,
 *   categoria, data_invio, letto
 */
struct ConsiglioGiornaliero {
    int         id              = 0;    ///< PK nel DB (0 = transient).
    int         idNutrizionista = 0;    ///< FK su utenti (nutrizionista mittente).
    int         idCliente       = 0;    ///< FK su utenti (cliente destinatario).
    std::string titolo;                 ///< Titolo breve del consiglio.
    std::string testo;                  ///< Corpo del consiglio (testo libero).
    std::string categoria;              ///< Categoria: "idratazione","macro","timing",...
    std::string dataInvio;              ///< ISO 8601 datetime (impostato dal DB).
    bool        letto           = false;///< true se il cliente ha aperto il consiglio.

    /** @return true se il consiglio è stato già letto dal cliente. */
    bool isLetto() const noexcept { return letto; }

    /** @return true se il consiglio è stato persistito nel DB (id > 0). */
    bool isPersistito() const noexcept { return id > 0; }
};

// =============================================================================
// SEZIONE 2 — INTERFACCIA IPianoNutrizionaleManager (M-02 OOP Review v2.0)
//
// Simmetrica a IProgrammaManager: contratto specifico per la gestione
// dei piani nutrizionali. Implementata esclusivamente da Nutrizionista.
//
// PRINCIPIO ISP:
//   Il Controller che lavora con Nutrizionista tramite IPianoNutrizionaleManager*
//   vede SOLO le operazioni sui piani — zero visibilità sulle operazioni
//   di Trainer, zero possibilità di confusione tra i due professionisti.
// =============================================================================

/**
 * @brief Contratto per la gestione dei piani nutrizionali.
 *
 * Sostituisce IContentCreator generica (M-02).
 * Implementata esclusivamente da Nutrizionista.
 */
class IPianoNutrizionaleManager {
public:
    virtual ~IPianoNutrizionaleManager() = default;

    /**
     * @brief Crea un nuovo piano nutrizionale nella libreria del Nutrizionista.
     *
     * @param titolo        Titolo del piano (es. "Dieta Mediterranea 4 Settimane").
     * @param kcalGiornaliere Calorie target giornaliere (> 0).
     * @param descrizione   Descrizione estesa (opzionale).
     * @param isPublic      true = visibile nel catalogo pubblico ai Clienti.
     * @return              0 (id transient — l'id reale lo assegna il DB via DAO).
     */
    virtual int creaPiano(const std::string& titolo,
                          double             kcalGiornaliere,
                          const std::string& descrizione = {},
                          bool               isPublic    = false) = 0;

    /**
     * @brief Modifica i metadati di un piano esistente.
     *
     * @param idPiano          PK del piano da modificare.
     * @param nuovoTitolo      Nuovo titolo (vuoto = non modificare).
     * @param nuoveKcal        Nuove kcal giornaliere (0.0 = non modificare).
     * @param nuovaDesc        Nuova descrizione (vuoto = non modificare).
     * @return true se il Nutrizionista è proprietario del piano.
     */
    virtual bool modificaPiano(int                idPiano,
                               const std::string& nuovoTitolo = {},
                               double             nuoveKcal   = 0.0,
                               const std::string& nuovaDesc   = {}) = 0;

    /**
     * @brief Elimina un piano dalla libreria del Nutrizionista.
     *
     * PRE-CONDIZIONE: il piano non deve avere assegnazioni attive.
     * La verifica è responsabilità della Service layer.
     *
     * @param idPiano PK del piano da eliminare.
     * @return true se il piano è di proprietà del Nutrizionista.
     */
    virtual bool eliminaPiano(int idPiano) = 0;

    /**
     * @brief Assegna un piano a un cliente.
     *
     * @param idCliente  PK del cliente destinatario.
     * @param idPiano    PK del piano da assegnare.
     * @param dataInizio Data inizio assegnazione (ISO 8601 "YYYY-MM-DD").
     * @param note       Note opzionali sull'assegnazione.
     * @return true se il Nutrizionista possiede il piano e il cliente
     *         è tra i suoi clienti assegnati.
     */
    virtual bool assegnaPiano(int                idCliente,
                              int                idPiano,
                              const std::string& dataInizio,
                              const std::string& note = {}) = 0;
};

// =============================================================================
// SEZIONE 3 — CLASSE Nutrizionista
// =============================================================================

/**
 * @brief Esperto di nutrizione della piattaforma P-Force.
 *
 * Eredita da Professionista (gestione clienti assegnati) e implementa
 * IPianoNutrizionaleManager (CRUD piani nutrizionali).
 *
 * Aggiunge rispetto a Trainer:
 *   - Gestione piani nutrizionali (vs programmi allenamento)
 *   - inviaConsiglio(): invia ConsiglioGiornaliero a un cliente
 *   - getConsiglioInviati(): storico consigli inviati
 *
 * Classe CONCRETA (final): implementa getDashboard() e getSpecializzazione().
 */
class Nutrizionista final : public Professionista, public IPianoNutrizionaleManager {
public:
    // ── Costruttori & Destructor ───────────────────────────────────────────

    /**
     * @brief Costruttore principale.
     *
     * @param id           PK dal database.
     * @param nome         Nome del nutrizionista.
     * @param cognome      Cognome del nutrizionista.
     * @param email        Email univoca.
     * @param passwordHash Hash bcrypt della password.
     * @param attivo       Flag account attivo.
     * @param titoloProfessionale Titolo (es. "Biologo Nutrizionista", "Dietista").
     *                     Default: "Nutrizionista".
     */
    Nutrizionista(int         id,
                  std::string nome,
                  std::string cognome,
                  std::string email,
                  std::string passwordHash,
                  bool        attivo              = true,
                  std::string titoloProfessionale = "Nutrizionista");

    ~Nutrizionista() override = default;

    // ── Override pure virtual da Professionista/Utente ────────────────────

    /**
     * @brief Restituisce il titolo professionale del Nutrizionista.
     *
     * Usato dalla View per il badge di ruolo ("Biologo Nutrizionista",
     * "Dietista", ecc.) senza dynamic_cast.
     *
     * @return Titolo professionale impostato al costruttore.
     */
    std::string getSpecializzazione() const override;

    /**
     * @brief Restituisce i KPI della dashboard del Nutrizionista.
     *
     * Campi valorizzati in extraJson:
     *   {
     *     "clientiAttivi":      6,
     *     "pianiCreati":        4,
     *     "pianiPubblici":      2,
     *     "aderenzaMedia":     81.0,
     *     "consiglInviatiOggi": 3
     *   }
     *
     * @return DashboardData con ruoloLabel="Nutrizionista" e KPI in extraJson.
     */
    DashboardData getDashboard() const override;

    // ── Implementazione IPianoNutrizionaleManager ──────────────────────────

    /**
     * @brief Crea un nuovo piano nutrizionale.
     *
     * Valida titolo e kcal. Il modello non persiste nel DB.
     * La Service layer chiama PianoDAO::insert() dopo questa validazione.
     *
     * {@inheritDoc IPianoNutrizionaleManager::creaPiano}
     */
    int creaPiano(const std::string& titolo,
                  double             kcalGiornaliere,
                  const std::string& descrizione = {},
                  bool               isPublic    = false) override;

    /**
     * @brief Modifica un piano esistente.
     *
     * Verifica ownership (idPiano deve essere in pianiIds_).
     *
     * {@inheritDoc IPianoNutrizionaleManager::modificaPiano}
     */
    bool modificaPiano(int                idPiano,
                       const std::string& nuovoTitolo = {},
                       double             nuoveKcal   = 0.0,
                       const std::string& nuovaDesc   = {}) override;

    /**
     * @brief Elimina un piano dalla libreria del Nutrizionista.
     *
     * Verifica ownership e rimuove da pianiIds_.
     *
     * {@inheritDoc IPianoNutrizionaleManager::eliminaPiano}
     */
    bool eliminaPiano(int idPiano) override;

    /**
     * @brief Assegna un piano a un cliente assegnato.
     *
     * Verifica che il cliente sia in clientiAssegnatiIds_ e che il piano
     * sia in pianiIds_ (doppia verifica ownership).
     *
     * {@inheritDoc IPianoNutrizionaleManager::assegnaPiano}
     */
    bool assegnaPiano(int                idCliente,
                      int                idPiano,
                      const std::string& dataInizio,
                      const std::string& note = {}) override;

    // ── Gestione libreria piani ────────────────────────────────────────────

    /** @return Lista degli id dei piani creati dal Nutrizionista. */
    const std::vector<int>& getPianiIds() const noexcept;

    /** @return Numero di piani nella libreria. */
    int getNumeroPiani() const noexcept;

    /**
     * @brief Verifica se il Nutrizionista è proprietario di un piano.
     * @param idPiano PK del piano.
     * @return true se idPiano è in pianiIds_.
     */
    bool haPiano(int idPiano) const noexcept;

    /**
     * @brief Aggiunge un piano alla libreria (idempotente).
     *
     * Chiamato dal DAO durante il caricamento o dalla Service layer
     * dopo la persistenza di un nuovo piano.
     *
     * @param idPiano PK del piano da aggiungere (deve essere > 0).
     * @throws BusinessRuleException se idPiano <= 0.
     */
    void aggiungiPiano(int idPiano);

    /**
     * @brief Rimuove un piano dalla libreria. No-op se non presente.
     * @param idPiano PK del piano da rimuovere.
     */
    void rimuoviPiano(int idPiano) noexcept;

    /**
     * @brief Sostituisce l'intera lista dei piani (uso esclusivo DAO).
     * @param ids Vettore degli id piani letti dal DB.
     */
    void setPianiIds(std::vector<int> ids);

    // ── ConsiglioGiornaliero ───────────────────────────────────────────────

    /**
     * @brief Prepara un ConsiglioGiornaliero per un cliente.
     *
     * NOTA M-09 (Tell Don't Ask):
     *   In v1.0 questo avrebbe scritto direttamente nel DB.
     *   In v2.0 il modello prepara la struttura dati validata.
     *   La Service layer (NutrizionistService::inviaConsiglio) chiama
     *   questo metodo per ottenere il ConsiglioGiornaliero validato,
     *   poi lo persiste tramite ConsiglioDAO::insert().
     *
     * Verifica che il cliente sia assegnato a questo Nutrizionista.
     *
     * @param idCliente  PK del cliente destinatario.
     * @param titolo     Titolo breve del consiglio (non vuoto).
     * @param testo      Corpo del consiglio (non vuoto).
     * @param categoria  Categoria: "idratazione"|"macro"|"timing"|"altro".
     * @return ConsiglioGiornaliero validato e pronto per la persistenza.
     *         L'id è 0 (transient) — sarà assegnato dal DB dopo INSERT.
     * @throws BusinessRuleException se idCliente non è tra i clienti assegnati.
     * @throws FieldValidationException se titolo o testo sono vuoti.
     * @throws FieldValidationException se categoria non è valida.
     */
    ConsiglioGiornaliero preparaConsiglio(int                idCliente,
                                          const std::string& titolo,
                                          const std::string& testo,
                                          const std::string& categoria = "altro");

    /**
     * @brief Restituisce lo storico consigli inviati (cache dal DB).
     *
     * La cache viene popolata dalla Service layer tramite
     * setConsiglioInviati(). Restituisce const ref per zero copie.
     *
     * @return Vettore dei consigli inviati da questo Nutrizionista.
     */
    const std::vector<ConsiglioGiornaliero>& getConsiglioInviati() const noexcept;

    /**
     * @brief Imposta la cache dei consigli inviati (uso Service layer).
     * @param consigli Vettore dei consigli letti dal DB.
     */
    void setConsiglioInviati(std::vector<ConsiglioGiornaliero> consigli);

    // ── Monitoring dei clienti ─────────────────────────────────────────────

    /**
     * @brief Restituisce il report di aderenza al piano per un cliente.
     *
     * Ricerca nella cache aderenzaReports_ popolata dalla Service layer.
     *
     * @param idCliente PK del cliente.
     * @return optional<AderenzaReport> con i dati, nullopt se non trovato.
     */
    std::optional<AderenzaReport> getAderenzaCliente(int idCliente) const;

    /**
     * @brief Imposta la cache dei report di aderenza.
     * @param reports Vettore dei report per tutti i clienti assegnati.
     */
    void setAderenzaReports(std::vector<AderenzaReport> reports);

    // ── KPI dashboard setters (chiamati dalla Service layer) ──────────────

    /** @brief Imposta il numero di consigli inviati oggi. */
    void setConsiglInviatiOggi(int n) noexcept;

    /** @brief Imposta l'aderenza media ai piani di tutti i clienti. */
    void setAderenzaMedia(double pct) noexcept;

    /** @brief Imposta il numero di piani pubblici nel catalogo. */
    void setPianiPubblici(int n) noexcept;

private:
    // ── Attributi privati ─────────────────────────────────────────────────

    /** Titolo professionale (es. "Biologo Nutrizionista", "Dietista"). */
    std::string titoloProfessionale_;

    /**
     * @brief Lista degli id dei piani creati da questo Nutrizionista.
     *
     * Stessa logica di programmiIds_ in Trainer: solo id per evitare
     * dipendenze circolari con PianoNutrizionale.
     */
    std::vector<int> pianiIds_;

    /** Cache storico consigli inviati, popolata dalla Service layer. */
    std::vector<ConsiglioGiornaliero> consiglioInviati_;

    /** Cache report aderenza, popolata dalla Service layer. */
    std::vector<AderenzaReport> aderenzaReports_;

    /** KPI per la dashboard — impostati dalla Service layer. */
    int    consiglInviatiOggi_ = 0;    ///< Consigli inviati nella giornata corrente.
    double aderenzaMedia_      = 0.0;  ///< % aderenza media di tutti i clienti.
    int    pianiPubblici_      = 0;    ///< Piani visibili nel catalogo pubblico.

    // ── Categorie consigli valide (CHECK constraint nel DB) ───────────────

    /**
     * @brief Verifica che la categoria sia tra quelle ammesse dal DB.
     *
     * Le categorie sono: "idratazione", "macro", "timing", "recupero", "altro".
     * Il DB ha un CHECK constraint su questa colonna — la validazione qui
     * è difesa nel modello (defense in depth).
     *
     * @param categoria Stringa categoria da verificare.
     * @return true se la categoria è valida.
     */
    static bool isCategoriaValida(const std::string& categoria) noexcept;
};

} // namespace pforce

/*
 * ─── RIEPILOGO IMPLEMENTAZIONE ──────────────────────────────────────────────
 *
 * Classi/struct definite in questo header:
 *
 *   ConsiglioGiornaliero (struct):
 *     id, idNutrizionista, idCliente, titolo, testo,
 *     categoria, dataInvio, letto, isLetto(), isPersistito()
 *
 *   IPianoNutrizionaleManager (interfaccia pura):
 *     creaPiano()    → int
 *     modificaPiano() → bool
 *     eliminaPiano()  → bool
 *     assegnaPiano()  → bool
 *
 *   Nutrizionista (final) : Professionista, IPianoNutrizionaleManager:
 *
 *     Override pure virtual (2):
 *       getSpecializzazione() → string
 *       getDashboard()        → DashboardData
 *
 *     IPianoNutrizionaleManager (4 override):
 *       creaPiano(), modificaPiano(), eliminaPiano(), assegnaPiano()
 *
 *     Gestione piani (5):
 *       getPianiIds(), getNumeroPiani(), haPiano(),
 *       aggiungiPiano(), rimuoviPiano(), setPianiIds()
 *
 *     ConsiglioGiornaliero (3):
 *       preparaConsiglio(), getConsiglioInviati(), setConsiglioInviati()
 *
 *     Monitoring (2):
 *       getAderenzaCliente(), setAderenzaReports()
 *
 *     KPI setters (3):
 *       setConsiglInviatiOggi(), setAderenzaMedia(), setPianiPubblici()
 *
 *     Helper privato (1):
 *       isCategoriaValida() — static noexcept
 *
 *     Attributi privati (6):
 *       titoloProfessionale_, pianiIds_, consiglioInviati_,
 *       aderenzaReports_, consiglInviatiOggi_, aderenzaMedia_, pianiPubblici_
 *
 * Differenze chiave rispetto a Trainer:
 *   - pianiIds_ invece di programmiIds_
 *   - preparaConsiglio() invece di assegnaProgramma() con creazione struct
 *   - isCategoriaValida() helper statico per le categorie dei consigli
 *   - M-09 applicato: NO aggiungiPasto/aggiungiAlimentoPasto
 *
 * File successivo: models/Nutrizionista.cpp
 * ────────────────────────────────────────────────────────────────────────────
 */
