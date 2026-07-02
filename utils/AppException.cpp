// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/AppException.cpp
//  Ruolo    : Implementazione dei metodi non-inline della gerarchia
//             di eccezioni applicative e delle factory functions.
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//  Dipendenze   : AppException.h, <sstream>, <unordered_map>
//
//  Note implementative:
//    — fullDiagnostic() è implementato nel .cpp per tenere <sstream>
//      fuori dall'header (riduce il costo di compilazione degli includer).
//    — makeConstraintException() usa una lookup table statica (unordered_map)
//      inizializzata una sola volta: O(1) per ricerca, zero allocazioni
//      ripetute, facilmente estendibile aggiungendo righe alla mappa.
//    — I messaggi utente sono in italiano per coerenza con la UI.
//    — I messaggi tecnici (detail) sono in inglese per uniformità con
//      i log SQLite e i messaggi di sistema.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "AppException.h"

#include <sstream>
#include <unordered_map>

namespace pforce {

// =============================================================================
// SEZIONE 1 — AppException::fullDiagnostic
// =============================================================================

std::string AppException::fullDiagnostic() const {
    std::ostringstream oss;

    // Formato: "[context] userMessage — detail: ..."
    // I campi vuoti vengono omessi per non sporcare il log.

    if (!m_context.empty()) {
        oss << '[' << m_context << "] ";
    }

    oss << m_userMessage;

    if (!m_detail.empty()) {
        oss << " \u2014 detail: " << m_detail;  // — (em dash)
    }

    return oss.str();
}

// =============================================================================
// SEZIONE 2 — makeConstraintException
//
// Lookup table dei codici trigger P-Force → messaggio utente.
//
// I trigger sono definiti in pforce_triggers.sql con la convenzione:
//   RAISE(ABORT, 'PREFISSO_DESCRIZIONE')
//
// La mappa deve essere aggiornata ogni volta che viene aggiunto un nuovo
// trigger con RAISE nel file SQL. È l'unico punto del codebase C++ in cui
// i codici trigger sono mappati: Single Point of Truth.
// =============================================================================

DatabaseConstraintException makeConstraintException(std::string_view triggerCode,
                                               std::string_view context)
{
    // -------------------------------------------------------------------------
    // Lookup table: triggerCode → messaggio utente localizzato
    //
    // Struttura: { "CODICE_TRIGGER", "Messaggio mostrato all'utente" }
    // Inizializzata una sola volta (static) per l'intera durata del processo.
    // -------------------------------------------------------------------------
    static const std::unordered_map<std::string, std::string> TRIGGER_MESSAGES = {

        // --- Utenti / Registrazione -------------------------------------------
        { "EMAIL_GIA_REGISTRATA",
          "L'indirizzo email inserito è già associato a un account esistente. "
          "Utilizzare un'email diversa o effettuare il login." },

        { "USERNAME_GIA_ESISTENTE",
          "Lo username scelto non è disponibile. Provare con un nome diverso." },

        { "CAMBIO_RUOLO_NON_CONSENTITO",
          "Non è possibile modificare il ruolo di un utente già registrato." },

        { "DATA_NASCITA_FUTURA_NON_AMMESSA",
          "La data di nascita non può essere nel futuro." },

        // --- Programmi di allenamento -----------------------------------------
        { "PROGRAMMA_GIA_ATTIVO",
          "Esiste già un programma di allenamento attivo. "
          "Completare o archiviare il programma corrente prima di crearne uno nuovo." },

        { "PROGRAMMA_NON_MODIFICABILE",
          "Il programma non può essere modificato: è già in corso o completato." },

        { "PROGRAMMA_TRAINER_NON_ASSEGNATO",
          "Il trainer selezionato non è assegnato a questo cliente." },

        // --- Assegnazioni -----------------------------------------------------
        { "ASSEGNAZIONE_PROGRAMMA_CLIENTE_GIA_ATTIVO",
          "Il cliente ha già un programma di allenamento attivo. "
          "Non è possibile assegnarne un secondo prima della chiusura del corrente." },

        { "ASSEGNAZIONE_PIANO_CLIENTE_GIA_ATTIVO",
          "Il cliente ha già un piano alimentare attivo. "
          "Non è possibile assegnarne un secondo prima della chiusura del corrente." },

        { "ASSEGN_TRAINER_MAX_CLIENTI",
          "Il trainer ha raggiunto il numero massimo di clienti gestibili simultaneamente." },

        { "ASSEGN_NUTRIZIONISTA_MAX_CLIENTI",
          "Il nutrizionista ha raggiunto il numero massimo di clienti gestibili simultaneamente." },

        // --- Sessioni di allenamento --------------------------------------------
        // Codici allineati a database/pforce_triggers.sql (Gruppo 5 — Sessioni):
        // i 3 codici precedenti (PROGRAMMA_NON_ATTIVO / DATA_FUTURA /
        // DURATA_NON_VALIDA) non corrispondevano a nessun RAISE realmente
        // emesso dai trigger — stesso pattern di bug già trovato e corretto
        // per PROGRESSI e per il duplicato giornaliero. I 4 codici seguenti
        // sono quelli effettivamente sollevati da trg_sessioni_before_insert_
        // assegnazione e trg_sessioni_before_update_stato.
        { "SESSIONE_CLIENTE_GIA_IN_CORSO",
          "Hai già una sessione di allenamento in corso. "
          "Completala o interrompila prima di avviarne una nuova." },

        { "SESSIONE_ASSEGNAZIONE_NON_APPARTIENE_AL_CLIENTE",
          "Il programma indicato non è assegnato a questo cliente." },

        { "SESSIONE_STATO_FINALE_NON_MODIFICABILE",
          "Questa sessione è già conclusa (completata o interrotta) e non può essere modificata." },

        { "SESSIONE_TRANSIZIONE_STATO_NON_VALIDA",
          "Una sessione in corso può solo essere completata o interrotta." },

        // --- Progressi --------------------------------------------------------
        // Codici allineati a database/pforce_triggers.sql (TRG 2.x, sezione
        // PROGRESSI BIOMETRICI). Il duplicato giornaliero non compare qui:
        // è un vincolo UNIQUE(id_utente, data_misura) senza trigger dedicato,
        // quindi arriva con triggerCode vuoto e non può essere mappato in
        // questa tabella — vedi il pre-check proattivo in
        // ProgressController::registraProgresso().
        { "PROGRESSI_DATA_FUTURA_NON_AMMESSA",
          "La data della misurazione non può essere nel futuro." },

        { "PROGRESSI_DATA_TROPPO_VECCHIA",
          "La data della misurazione è troppo lontana nel passato "
          "(massimo 10 anni fa)." },

        { "PROGRESSI_MASSA_MAGRA_SUPERA_PESO",
          "La massa magra inserita non può superare il peso corporeo totale." },

        // --- Piani alimentari ---------------------------------------------------
        // Codici allineati a database/pforce_triggers.sql (Gruppo 6 — Piani
        // nutrizionali, e Gruppo 7 — Assegnazioni piani): stesso pattern di bug
        // già trovato e corretto per PROGRESSI, SESSIONI e i profili cliente —
        // i 3 codici precedenti (PIANO_GIA_ATTIVO / PIANO_NON_MODIFICABILE /
        // PIANO_NUTRIZIONISTA_NON_ASSEGNATO) non corrispondevano a nessun RAISE
        // realmente emesso dai trigger.
        { "PIANO_NUTRIZIONISTA_NON_VALIDO",
          "L'utente selezionato non è un Nutrizionista attivo: impossibile "
          "creare il piano." },

        { "PIANO_ELIMINAZIONE_NEGATA_ASSEGNAZIONI_ATTIVE",
          "Questo piano alimentare ha assegnazioni attive e non può essere eliminato." },

        // Transizioni di stato assegnazione piano (trg_assegn_piani_before_update_stato):
        // stessa macchina a stati di ASSEGNAZIONE_TRANSIZIONE_STATO_NON_VALIDA
        // (vedi sezione "Sessioni di allenamento" sopra) applicata ai piani.
        { "ASSEGNAZIONE_PIANO_UTENTE_NON_E_CLIENTE",
          "L'utente indicato non è un cliente attivo: impossibile assegnargli il piano." },

        { "ASSEGN_PIANO_STATO_COMPLETATO_E_FINALE",
          "Questa assegnazione è già completata e non può essere modificata." },

        { "ASSEGN_PIANO_STATO_ANNULLATO_E_FINALE",
          "Questa assegnazione è stata annullata e non può essere modificata." },

        { "ASSEGN_PIANO_TRANSIZIONE_NON_VALIDA",
          "Transizione di stato non permessa per questa assegnazione." },

        { "ASSEGN_PIANO_RIATTIVAZIONE_NEGATA_GIA_ATTIVO",
          "Il cliente ha già un altro piano alimentare attivo: impossibile riattivare questa assegnazione." },

        // --- Feedback ---------------------------------------------------------
        { "FEEDBACK_VOTO_NON_VALIDO",
          "Il voto del feedback non è valido. "
          "Inserire un valore compreso tra 1 e 5." },

        { "FEEDBACK_GIA_PRESENTE",
          "Hai già inviato un feedback per questa sessione." },

        { "FEEDBACK_SESSIONE_NON_COMPLETATA",
          "È possibile inviare un feedback solo per sessioni completate." },

        // --- Consigli ---------------------------------------------------------
        { "CONSIGLIO_TESTO_VUOTO",
          "Il testo del consiglio non può essere vuoto." },
    };

    // -------------------------------------------------------------------------
    // Ricerca nella lookup table
    // -------------------------------------------------------------------------
    const std::string code(triggerCode);
    const std::string ctx(context);

    auto it = TRIGGER_MESSAGES.find(code);

    if (it != TRIGGER_MESSAGES.end()) {
        // Codice riconosciuto: messaggio utente specifico
        return DatabaseConstraintException(
            it->second,
            code,
            "Trigger RAISE: " + code,
            ctx
        );
    }

    // Codice sconosciuto: messaggio generico + codice tecnico nel detail
    return DatabaseConstraintException(
        "Operazione non consentita: violazione di una regola di sistema. "
        "Contattare il supporto se il problema persiste.",
        code,
        "Trigger non mappato: " + code,
        ctx
    );
}

// =============================================================================
// SEZIONE 3 — makeValidationException
// =============================================================================

FieldValidationException makeValidationException(ValidationErrorCode code,
                                                  std::string         message,
                                                  std::string         fieldName,
                                                  std::string         context)
{
    return FieldValidationException(
        code,
        std::move(message),
        std::move(fieldName),
        std::move(context)
    );
}

// =============================================================================
// SEZIONE 4 — makeAuthorizationException / makeAuthenticationException /
//             makeAppException
//
// AGGIUNTA: le tre factory sotto erano usate da tutti e 5 i Controller ma
// mai implementate. Riusano le classi già esistenti nella gerarchia invece
// di introdurne di nuove.
// =============================================================================

AuthenticationException makeAuthorizationException(std::string message, std::string context)
{
    // AuthErrorCode::Unauthorized: ruolo insufficiente o operazione su
    // risorsa non propria. Il messaggio è già formattato dal Controller
    // chiamante, quindi non usiamo UnauthorizedException (che genera un
    // messaggio fisso a partire dal solo nome del ruolo richiesto).
    return AuthenticationException(
        AuthErrorCode::Unauthorized,
        std::move(message),
        {},
        std::move(context)
    );
}

AuthenticationException makeAuthenticationException(std::string message, std::string context)
{
    // AuthErrorCode::SessionNotFound: nessuna sessione attiva. Distinto da
    // Unauthorized (sessione presente ma permessi insufficienti) e da
    // SessionExpired (sessione presente ma scaduta).
    return AuthenticationException(
        AuthErrorCode::SessionNotFound,
        std::move(message),
        {},
        std::move(context)
    );
}

AppException makeAppException(std::string message, std::string detail, std::string context)
{
    // Fallback generico per errori (tipicamente trigger RAISE) che il
    // Controller non vuole incasellare in un ramo tipizzato specifico.
    return AppException(
        std::move(message),
        std::move(detail),
        std::move(context)
    );
}

} // namespace pforce
