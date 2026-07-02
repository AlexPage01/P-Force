// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : services/ProgressController.h
//  Ruolo    : Controller MVC per la gestione dei progressi biometrici.
//             Espone:
//               — registraProgresso : INSERT nuova misurazione (serie storica,
//                                     mai UPDATE — coerente con l'immutabilità
//                                     di ProgressRecord)
//               — storicoProgressi  : READ della serie temporale di un Cliente
//               — ultimoProgresso   : READ dell'ultima misurazione registrata
//               — eliminaProgresso  : DELETE (Admin only, correzione errori)
//
//  AGGIUNTA: questo Controller era citato nel Piano di Test
//  (P-Force_Piano_di_Test_v1_0.docx) ma non è mai stato implementato nel
//  codebase originale — nessun file ProgressController.h/.cpp esisteva.
//  Segue esattamente lo stesso pattern architetturale a 5 livelli di difesa
//  di FeedbackController/WorkoutController (auth → RBAC → validazione →
//  existence check → transazione atomica) per restare coerente col resto
//  del progetto.
//
//  Architettura : MVC — Controller Layer (services/)
//  Standard     : C++17
//  Dipendenze   : DatabaseManager.h, SessionManager.h, ProgressRecord.h (Model),
//                 AppException.h, Logger.h, Validator.h
//
//  Tabella interessata (pforce_schema_v2.sql — Sezione 4):
//    progressi → id, id_utente, data_misura, peso_kg, bmi (calcolato da
//                trigger), massa_grassa_pct, massa_magra_kg, note
//    UNIQUE(id_utente, data_misura) → una sola misurazione al giorno
//
//  Dati aggregati (da sessioni, non in progressi — vedi ProgressRecord.h):
//    allenamenti_completati = COUNT(sessioni) WHERE stato='completata'
//    durata_totale_sec      = SUM(durata_sec) WHERE stato='completata'
//    Calcolati dal Controller al momento dell'INSERT (snapshot alla data
//    della misurazione), seguendo lo stesso "post-INSERT refetch pattern"
//    già usato altrove nel progetto per i campi calcolati dal trigger DB.
//
//  Trigger DB mappati in utils/AppException.cpp (lookup table di
//  makeConstraintException, allineata a pforce_triggers.sql TRG 2.x):
//    PROGRESSI_DATA_FUTURA_NON_AMMESSA, PROGRESSI_DATA_TROPPO_VECCHIA,
//    PROGRESSI_MASSA_MAGRA_SUPERA_PESO
//  Il duplicato giornaliero (UNIQUE(id_utente, data_misura)) non ha un
//  trigger RAISE dedicato: è intercettato a monte in registraProgresso()
//  con un pre-check EXISTS (vedi DuplicateEntryException più sotto).
//
//  RBAC:
//    — Cliente        : registra e legge SOLO i propri progressi
//    — Trainer         : legge i progressi dei clienti con un'assegnazione
//                        programma attiva/completata verso di lui
//    — Nutrizionista   : legge i progressi dei clienti con un'assegnazione
//                        piano attiva/completata verso di lui
//    — Admin           : accesso completo, unico ruolo che può eliminare
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include "../database/DatabaseManager.h"
#include "../models/ProgressRecord.h"
#include "../services/SessionManager.h"
#include "../utils/AppException.h"
#include "../utils/Logger.h"
#include "../utils/Validator.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pforce {

// =============================================================================
// SEZIONE 1 — DTO: RegistraProgressoInput
//
// Dati inviati dalla View quando il Cliente registra una nuova misurazione.
// Solo peso_kg è obbligatorio (coerente col CHECK dello schema); gli altri
// campi biometrici sono opzionali. allenamenti_completati/durata_totale_sec
// NON fanno parte dell'input: sono calcolati dal Controller stesso tramite
// aggregazione su sessioni, non dalla View.
// =============================================================================

struct RegistraProgressoInput {
    int                    idCliente;       ///< FK → utenti.id (Cliente proprietario)
    double                 pesoKg;          ///< Peso rilevato in kg (obbligatorio)
    std::optional<double>  massaGrassaPct;  ///< % massa grassa (opzionale)
    std::optional<double>  massaMagraKg;    ///< Massa magra in kg (opzionale)
    std::optional<std::string> note;        ///< Note libere (max 500 char, vedi schema)
};

// =============================================================================
// SEZIONE 2 — CLASSE ProgressController
// =============================================================================

class ProgressController {
public:
    /**
     * @brief Costruisce il Controller iniettando il DAO condiviso.
     * @param db  Riferimento al DatabaseManager applicativo (lifetime gestito
     *            dal chiamante, tipicamente l'app root).
     */
    explicit ProgressController(DatabaseManager& db);

    // =========================================================================
    // OPERAZIONI PRINCIPALI
    // =========================================================================

    /**
     * @brief Registra una nuova misurazione biometrica per un Cliente.
     *
     * Difesa in profondità:
     *   L1 Validator   — peso in range plausibile, note ≤ 500 char
     *   L2 Controller  — unicità applicativa: al più una misurazione al
     *                    giorno (pre-check EXISTS, stesso pattern di
     *                    AuthController::verificaUnicita — il vincolo
     *                    UNIQUE(id_utente, data_misura) non ha un trigger
     *                    RAISE dedicato quindi non è mappabile a valle)
     *   L3 Controller  — RBAC (solo il Cliente stesso o Admin), calcolo
     *                    snapshot allenamenti/durata da sessioni
     *   L4 Trigger DB  — PROGRESSI_DATA_FUTURA_NON_AMMESSA /
     *                    _DATA_TROPPO_VECCHIA / _MASSA_MAGRA_SUPERA_PESO,
     *                    più calcolo del BMI (trg_progressi_after_insert_bmi)
     *
     * @param input  Dati della misurazione.
     * @return       ID della nuova riga in progressi.
     * @throws BusinessRuleException      Se peso non valido (L1).
     * @throws AuthenticationException    Se non autenticato o non autorizzato.
     * @throws DuplicateEntryException    Se esiste già una misurazione oggi (L2).
     * @throws DatabaseConstraintException Per altre violazioni non mappate (L4).
     */
    [[nodiscard]] int64_t registraProgresso(const RegistraProgressoInput& input);

    /**
     * @brief Restituisce la serie storica completa dei progressi di un Cliente,
     *        ordinata dal più vecchio al più recente.
     *
     * RBAC: il Cliente vede solo i propri; Trainer/Nutrizionista vedono i
     * progressi dei clienti con un'assegnazione (programma/piano) verso di
     * loro; Admin vede tutto.
     *
     * @param idCliente  FK → utenti.id del Cliente di cui recuperare lo storico.
     * @return Vettore di ProgressRecord in ordine cronologico crescente.
     * @throws EntityNotFoundException  Se idCliente non esiste o non è un Cliente.
     */
    [[nodiscard]] std::vector<ProgressRecord> storicoProgressi(int idCliente) const;

    /**
     * @brief Restituisce l'ultima misurazione registrata per un Cliente.
     *
     * Convenience method: evita alla View di richiedere l'intero storico
     * quando serve solo lo snapshot corrente (es. card riassuntiva dashboard).
     *
     * @param idCliente  FK → utenti.id.
     * @return std::nullopt se il Cliente non ha ancora nessuna misurazione.
     */
    [[nodiscard]] std::optional<ProgressRecord> ultimoProgresso(int idCliente) const;

    /**
     * @brief Elimina una misurazione (correzione errori di inserimento).
     *
     * MODIFICA: RBAC ampliato da "solo Admin" a "proprietario o Admin" — il
     * Cliente può eliminare una PROPRIA misurazione (tipicamente subito dopo
     * l'inserimento, es. errore di battitura, tramite icona cestino nella
     * View), non solo un Admin. I progressi restano comunque immutabili
     * (nessun UPDATE è mai esposto): l'unica correzione possibile è
     * cancellare e reinserire.
     *
     * @param idProgresso  PK della riga in progressi da eliminare.
     * @throws EntityNotFoundException  Se l'ID non esiste.
     * @throws AuthenticationException  Se il chiamante non è autenticato.
     * @throws AuthorizationException   Se il chiamante non è il proprietario né Admin.
     */
    void eliminaProgresso(int idProgresso);

private:
    // =========================================================================
    // METODI PRIVATI — RBAC e verifiche di esistenza
    // (stesso naming convention di FeedbackController/WorkoutController)
    // =========================================================================

    void requireAuthenticated() const;
    void requireClienteOAdmin(int idCliente, std::string_view op) const;
    void requireAdmin(std::string_view op) const;
    void requirePuoLeggereStorico(int idCliente, std::string_view op) const;
    void requireClienteEsiste(int idCliente) const;

    /**
     * @brief Verifica se il Trainer/Nutrizionista corrente ha (o ha avuto)
     *        un'assegnazione verso idCliente.
     * @return true se esiste almeno un'assegnazione programma o piano tra
     *         il professionista in sessione e idCliente.
     */
    [[nodiscard]] bool professionistaHaAssegnazioneVerso(int idProfessionista, int idCliente) const;

    /**
     * @brief Calcola lo snapshot aggregato (COUNT/SUM) da sessioni completate
     *        fino a "adesso", da allegare alla nuova misurazione.
     */
    void calcolaSnapshotSessioni(int idCliente, int& allenamentiCompletati,
                                  long long& durataTotaleSec) const;

    /** @brief Ricostruisce un ProgressRecord da una Row del DB (con JOIN aggregato). */
    [[nodiscard]] ProgressRecord rigaARecord(const Row& row) const;

    DatabaseManager& m_db;
};

} // namespace pforce
