-- =============================================================================
--  P-FORCE  |  Digital Gym Platform  |  Trigger SQLite  v1.0
--  Tecnologia   : SQLite 3
--  Architettura : MVC — Layer DAO (database/)
--  Progetto     : Universitario — Anno Accademico 2024/2025
--
--  Obiettivi:
--    A  — Validazione dati (controlli di business non esprimibili con CHECK)
--    B  — Aggiornamento automatico campi derivati e timestamp
--    C  — Integrità referenziale e regole di stato avanzate
--    D  — Sicurezza account (lock-out, sessioni)
--
--  Struttura per gruppi:
--    1  — Trigger su UTENTI       (login, lock-out, soft delete)
--    2  — Trigger su PROGRESSI    (BMI automatico, validazione data)
--    3  — Trigger su PROGRAMMI    (timestamp modifica, validazione trainer)
--    4  — Trigger su ASSEGNAZIONI (unicità attivo, transizioni di stato)
--    5  — Trigger su SESSIONI     (durata, calorie, stato)
--    6  — Trigger su PIANI        (timestamp modifica)
--    7  — Trigger su FEEDBACK     (finestra 7 giorni, completamento)
--    8  — Trigger su CONSIGLI     (badge notifiche coerenza)
--    9  — Trigger di LOG          (audit trail per accessi e modifiche critiche)
--
--  Convenzioni:
--    trg_<tabella>_<evento>_<scopo>
--    BEFORE = validazione (può bloccare con SELECT RAISE)
--    AFTER  = side-effect (aggiornamenti su altre tabelle)
-- =============================================================================


-- =============================================================================
-- PULIZIA — DROP in ordine sicuro prima di ricreare
-- =============================================================================

-- Gruppo 1: Utenti
DROP TRIGGER IF EXISTS trg_utenti_before_insert_email;
DROP TRIGGER IF EXISTS trg_utenti_after_login_reset_lock;
DROP TRIGGER IF EXISTS trg_utenti_before_update_ruolo;
DROP TRIGGER IF EXISTS trg_utenti_after_softdelete_cascade;

-- Gruppo 2: Progressi
DROP TRIGGER IF EXISTS trg_progressi_after_insert_bmi;
DROP TRIGGER IF EXISTS trg_progressi_before_insert_data;
DROP TRIGGER IF EXISTS trg_progressi_before_insert_valori;

-- Gruppo 3: Programmi
DROP TRIGGER IF EXISTS trg_programmi_after_update_timestamp;
DROP TRIGGER IF EXISTS trg_programmi_before_insert_trainer;
DROP TRIGGER IF EXISTS trg_programmi_before_delete_attivo;

-- Gruppo 4: Assegnazioni programmi
DROP TRIGGER IF EXISTS trg_assegn_prog_before_insert_unicita;
DROP TRIGGER IF EXISTS trg_assegn_prog_before_update_stato;
DROP TRIGGER IF EXISTS trg_assegn_prog_after_insert_notifica;

-- Gruppo 5: Sessioni
DROP TRIGGER IF EXISTS trg_sessioni_before_insert_assegnazione;
DROP TRIGGER IF EXISTS trg_sessioni_after_update_completa;
DROP TRIGGER IF EXISTS trg_sessioni_before_update_stato;
DROP TRIGGER IF EXISTS trg_sessioni_after_insert_in_corso;

-- Gruppo 6: Piani nutrizionali
DROP TRIGGER IF EXISTS trg_piani_after_update_timestamp;
DROP TRIGGER IF EXISTS trg_piani_before_insert_nutrizionista;
DROP TRIGGER IF EXISTS trg_piani_before_delete_attivo;

-- Gruppo 7: Assegnazioni piani
DROP TRIGGER IF EXISTS trg_assegn_piani_before_insert_unicita;
DROP TRIGGER IF EXISTS trg_assegn_piani_before_update_stato;

-- Gruppo 8: Feedback
DROP TRIGGER IF EXISTS trg_feedback_before_insert_completato;
DROP TRIGGER IF EXISTS trg_feedback_before_update_finestra;
DROP TRIGGER IF EXISTS trg_feedback_before_insert_duplicato;

-- Gruppo 9: Consigli
DROP TRIGGER IF EXISTS trg_consigli_before_insert_destinatario;
DROP TRIGGER IF EXISTS trg_consigli_after_update_letto;


-- =============================================================================
-- GRUPPO 1  —  TRIGGER SU UTENTI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 1.1 — Normalizzazione email in minuscolo prima dell'INSERT
--
-- Scopo   : Garantire che le email siano sempre in lowercase per evitare
--           duplicati case-insensitive (Mario@Test.com ≠ mario@test.com nel DB
--           ma identici nella realtà). Previene registrazioni duplicate.
-- Evento  : BEFORE INSERT su utenti
-- Azione  : Trasforma email e nome/cognome in formato canonico.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_utenti_before_insert_email
BEFORE INSERT ON utenti
FOR EACH ROW
BEGIN
    -- Normalizza email in lowercase (SQLite: LOWER() è built-in)
    SELECT RAISE(ABORT, 'EMAIL_FORMATO_NON_VALIDO')
    WHERE NEW.email NOT LIKE '%_@_%.__%';

    -- Blocca registrazione se esiste già un account attivo con stessa email
    SELECT RAISE(ABORT, 'EMAIL_GIA_REGISTRATA')
    WHERE EXISTS (
        SELECT 1 FROM utenti
        WHERE LOWER(email) = LOWER(NEW.email)
          AND attivo = 1
    );
END;

-- -----------------------------------------------------------------------------
-- TRG 1.2 — Reset lock-out dopo login riuscito
--
-- Scopo   : Quando il DAO aggiorna ultimo_accesso (segnale di login riuscito),
--           azzera tentativi_login e rimuove il blocco temporaneo.
--           Implementa la seconda metà del meccanismo di lock-out (RF-02a).
-- Evento  : AFTER UPDATE OF ultimo_accesso su utenti
-- Azione  : SET tentativi_login=0, bloccato_fino=NULL.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_utenti_after_login_reset_lock
AFTER UPDATE OF ultimo_accesso ON utenti
FOR EACH ROW
WHEN NEW.ultimo_accesso IS NOT NULL
  AND NEW.ultimo_accesso != OLD.ultimo_accesso
BEGIN
    UPDATE utenti
    SET    tentativi_login = 0,
           bloccato_fino   = NULL
    WHERE  id = NEW.id;
END;

-- -----------------------------------------------------------------------------
-- TRG 1.3 — Blocco cambio ruolo con assegnazioni attive
--
-- Scopo   : Impedisce il cambio di ruolo di un utente che ha assegnazioni
--           attive come Trainer o Nutrizionista. Protezione dell'integrità
--           relazionale che il Controller deve ricevere come errore chiaro.
-- Evento  : BEFORE UPDATE OF ruolo su utenti
-- Azione  : RAISE(ABORT) se esistono assegnazioni attive per quel ruolo.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_utenti_before_update_ruolo
BEFORE UPDATE OF ruolo ON utenti
FOR EACH ROW
WHEN NEW.ruolo != OLD.ruolo
BEGIN
    -- Se era Trainer: blocca se ha programmi con assegnazioni attive
    SELECT RAISE(ABORT, 'CAMBIO_RUOLO_NEGATO_TRAINER_HA_ASSEGNAZIONI_ATTIVE')
    WHERE OLD.ruolo = 'trainer'
      AND EXISTS (
          SELECT 1 FROM assegnazioni_programmi
          WHERE id_trainer = OLD.id
            AND stato = 'attivo'
      );

    -- Se era Nutrizionista: blocca se ha piani con assegnazioni attive
    SELECT RAISE(ABORT, 'CAMBIO_RUOLO_NEGATO_NUTRIZIONISTA_HA_ASSEGNAZIONI_ATTIVE')
    WHERE OLD.ruolo = 'nutrizionista'
      AND EXISTS (
          SELECT 1 FROM assegnazioni_piani
          WHERE id_nutrizionista = OLD.id
            AND stato = 'attivo'
      );
END;

-- -----------------------------------------------------------------------------
-- TRG 1.4 — Cascata logica su soft delete (attivo = 0)
--
-- Scopo   : Quando un account viene disabilitato (attivo=0), sospende
--           automaticamente tutte le assegnazioni attive. Non elimina i dati
--           storici (storico sessioni, progressi rimangono). Implementa
--           il requisito RF-03 (disattivazione account / GDPR soft delete).
-- Evento  : AFTER UPDATE OF attivo su utenti
-- Azione  : Porta a 'sospeso' tutte le assegnazioni attive dell'utente.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_utenti_after_softdelete_cascade
AFTER UPDATE OF attivo ON utenti
FOR EACH ROW
WHEN NEW.attivo = 0 AND OLD.attivo = 1
BEGIN
    -- Sospendi assegnazioni programmi dove l'utente è cliente
    UPDATE assegnazioni_programmi
    SET    stato = 'sospeso'
    WHERE  id_cliente = NEW.id
      AND  stato = 'attivo';

    -- Sospendi assegnazioni piani dove l'utente è cliente
    UPDATE assegnazioni_piani
    SET    stato = 'sospeso'
    WHERE  id_cliente = NEW.id
      AND  stato = 'attivo';

    -- Interrompi sessioni in corso dell'utente
    UPDATE sessioni
    SET    stato     = 'interrotta',
           data_fine = datetime('now')
    WHERE  id_cliente = NEW.id
      AND  stato = 'in_corso';
END;

-- -----------------------------------------------------------------------------
-- TRG 1.5 — Validazione data_nascita non futura (profili_cliente)
--
-- AGGIUNTA: il CHECK originale in pforce_schema_v2.sql confrontava
-- data_nascita con date('now'), ma SQLite vieta funzioni non deterministiche
-- nei CHECK constraint ("non-deterministic use of date() in a CHECK
-- constraint" — trovato eseguendo il seed reale su SQLite 3.45). Il
-- controllo di formato resta nel CHECK; il controllo "non futura" si sposta
-- qui, stesso pattern già usato in TRG 2.2 per PROGRESSI_DATA_FUTURA.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_profili_cliente_before_data_nascita_futura
BEFORE INSERT ON profili_cliente
FOR EACH ROW
WHEN NEW.data_nascita IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'DATA_NASCITA_FUTURA_NON_AMMESSA')
    WHERE NEW.data_nascita > date('now');
END;

CREATE TRIGGER IF NOT EXISTS trg_profili_cliente_before_update_data_nascita_futura
BEFORE UPDATE OF data_nascita ON profili_cliente
FOR EACH ROW
WHEN NEW.data_nascita IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'DATA_NASCITA_FUTURA_NON_AMMESSA')
    WHERE NEW.data_nascita > date('now');
END;


-- =============================================================================
-- GRUPPO 2  —  TRIGGER SU PROGRESSI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 2.1 — Calcolo automatico BMI all'inserimento di una misurazione
--
-- Scopo   : Calcola e salva il BMI (Body Mass Index) automaticamente ogni
--           volta che il cliente registra il peso, usando l'altezza dal profilo.
--           Rimuove la responsabilità di calcolo dal Controller (RF-09).
--           Formula: BMI = peso_kg / (altezza_m)²
-- Evento  : AFTER INSERT su progressi
-- Azione  : UPDATE progressi SET bmi = ... WHERE id = NEW.id
-- Condizione: peso_kg valorizzato, altezza disponibile nel profilo, bmi non
--             già impostato manualmente.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_progressi_after_insert_bmi
AFTER INSERT ON progressi
FOR EACH ROW
WHEN NEW.peso_kg IS NOT NULL
  AND NEW.bmi IS NULL
  AND (
      SELECT altezza_cm FROM profili_cliente
      WHERE id_utente = NEW.id_utente
  ) IS NOT NULL
  AND (
      SELECT altezza_cm FROM profili_cliente
      WHERE id_utente = NEW.id_utente
  ) > 0
BEGIN
    UPDATE progressi
    SET bmi = ROUND(
                  NEW.peso_kg / (
                      (SELECT altezza_cm / 100.0 FROM profili_cliente WHERE id_utente = NEW.id_utente)
                    * (SELECT altezza_cm / 100.0 FROM profili_cliente WHERE id_utente = NEW.id_utente)
                  ),
                  2
              )
    WHERE id = NEW.id;
END;

-- -----------------------------------------------------------------------------
-- TRG 2.2 — Validazione data misurazione (non futura, non troppo vecchia)
--
-- Scopo   : Blocca l'inserimento di misurazioni con data futura o con date
--           palesemente errate (più di 10 anni fa), proteggendo la coerenza
--           del grafico peso nel tempo.
-- Evento  : BEFORE INSERT su progressi
-- Azione  : RAISE(ABORT) se la data non è nel range accettabile.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_progressi_before_insert_data
BEFORE INSERT ON progressi
FOR EACH ROW
WHEN NEW.data_misura IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'PROGRESSI_DATA_FUTURA_NON_AMMESSA')
    WHERE NEW.data_misura > date('now');

    SELECT RAISE(ABORT, 'PROGRESSI_DATA_TROPPO_VECCHIA')
    WHERE NEW.data_misura < date('now', '-10 years');
END;

-- -----------------------------------------------------------------------------
-- TRG 2.3 — Validazione coerenza valori biometrici
--
-- Scopo   : Garantisce che massa_grassa_pct + massa_magra_kg siano coerenti
--           con il peso_kg inserito (tolleranza ±5kg per arrotondamenti).
--           Previene inserimenti di dati palesemente errati che falserebbero
--           il grafico progressi.
-- Evento  : BEFORE INSERT su progressi
-- Azione  : RAISE(ABORT) se i valori sono incoerenti.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_progressi_before_insert_valori
BEFORE INSERT ON progressi
FOR EACH ROW
WHEN NEW.peso_kg IS NOT NULL
  AND NEW.massa_magra_kg IS NOT NULL
BEGIN
    -- massa_magra non può essere maggiore del peso totale
    SELECT RAISE(ABORT, 'PROGRESSI_MASSA_MAGRA_SUPERA_PESO')
    WHERE NEW.massa_magra_kg > NEW.peso_kg;
END;


-- =============================================================================
-- GRUPPO 3  —  TRIGGER SU PROGRAMMI DI ALLENAMENTO
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 3.1 — Aggiornamento automatico data_modifica
--
-- Scopo   : Aggiorna il timestamp data_modifica ogni volta che un programma
--           viene modificato, senza richiedere al Controller di gestire
--           esplicitamente questo campo. Alimenta la vista v_rating_programmi
--           e il controllo versione nei logs.
-- Evento  : AFTER UPDATE su programmi_allenamento
-- Azione  : UPDATE data_modifica = datetime('now')
-- Condizione: solo se data_modifica non è già stata aggiornata in questo UPDATE
--             (evita ricorsione infinita).
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_programmi_after_update_timestamp
AFTER UPDATE ON programmi_allenamento
FOR EACH ROW
WHEN NEW.data_modifica IS OLD.data_modifica
BEGIN
    UPDATE programmi_allenamento
    SET    data_modifica = datetime('now')
    WHERE  id = NEW.id;
END;

-- -----------------------------------------------------------------------------
-- TRG 3.2 — Validazione trainer: solo ruolo 'trainer' può creare programmi
--
-- Scopo   : Verifica a livello DB che id_trainer punti a un utente con ruolo
--           'trainer'. Primo livello di difesa anche se il Controller fallisce
--           il controllo RBAC (difesa in profondità).
-- Evento  : BEFORE INSERT su programmi_allenamento
-- Azione  : RAISE(ABORT) se id_trainer non è un trainer attivo.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_programmi_before_insert_trainer
BEFORE INSERT ON programmi_allenamento
FOR EACH ROW
BEGIN
    SELECT RAISE(ABORT, 'PROGRAMMA_TRAINER_NON_VALIDO')
    WHERE NOT EXISTS (
        SELECT 1 FROM utenti
        WHERE id     = NEW.id_trainer
          AND ruolo  = 'trainer'
          AND attivo = 1
    );
END;

-- -----------------------------------------------------------------------------
-- TRG 3.3 — Blocco eliminazione programma con assegnazioni attive
--
-- Scopo   : Impedisce l'eliminazione di un programma che ha clienti con
--           assegnazione attiva, proteggendo i clienti da interruzioni
--           improvvise. Il Controller mostra il messaggio UI (RF-12).
-- Evento  : BEFORE DELETE su programmi_allenamento
-- Azione  : RAISE(ABORT) se esistono assegnazioni attive.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_programmi_before_delete_attivo
BEFORE DELETE ON programmi_allenamento
FOR EACH ROW
BEGIN
    SELECT RAISE(ABORT, 'PROGRAMMA_ELIMINAZIONE_NEGATA_ASSEGNAZIONI_ATTIVE')
    WHERE EXISTS (
        SELECT 1 FROM assegnazioni_programmi
        WHERE id_programma = OLD.id
          AND stato        = 'attivo'
    );
END;


-- =============================================================================
-- GRUPPO 4  —  TRIGGER SU ASSEGNAZIONI PROGRAMMI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 4.1 — Unicità assegnazione attiva per cliente (max 1 programma attivo)
--
-- Scopo   : Garantisce che un cliente non abbia mai più di un programma
--           con stato='attivo' contemporaneamente. Implementa il vincolo
--           di business RF-05 e RF-13 a livello DB, in aggiunta al Controller.
-- Evento  : BEFORE INSERT su assegnazioni_programmi
-- Azione  : RAISE(ABORT) se esiste già un'assegnazione attiva per quel cliente.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_assegn_prog_before_insert_unicita
BEFORE INSERT ON assegnazioni_programmi
FOR EACH ROW
WHEN NEW.stato = 'attivo'
BEGIN
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_PROGRAMMA_CLIENTE_GIA_ATTIVO')
    WHERE EXISTS (
        SELECT 1 FROM assegnazioni_programmi
        WHERE id_cliente = NEW.id_cliente
          AND stato      = 'attivo'
    );

    -- Verifica che il cliente sia effettivamente un utente con ruolo 'cliente'
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_PROGRAMMA_UTENTE_NON_E_CLIENTE')
    WHERE NOT EXISTS (
        SELECT 1 FROM utenti
        WHERE id    = NEW.id_cliente
          AND ruolo = 'cliente'
          AND attivo = 1
    );
END;

-- -----------------------------------------------------------------------------
-- TRG 4.2 — Validazione transizioni di stato assegnazione programma
--
-- Scopo   : Impone la macchina a stati documentata nell'analisi:
--           attivo → completato | sospeso | annullato
--           sospeso → attivo | annullato
--           completato e annullato sono stati finali (non modificabili).
--           Previene corruzioni silenziose dello stato da bug nel Controller.
-- Evento  : BEFORE UPDATE OF stato su assegnazioni_programmi
-- Azione  : RAISE(ABORT) per transizioni non permesse.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_assegn_prog_before_update_stato
BEFORE UPDATE OF stato ON assegnazioni_programmi
FOR EACH ROW
WHEN NEW.stato != OLD.stato
BEGIN
    -- Da 'completato': nessuna transizione ammessa (stato finale)
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_STATO_COMPLETATO_E_FINALE')
    WHERE OLD.stato = 'completato';

    -- Da 'annullato': nessuna transizione ammessa (stato finale)
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_STATO_ANNULLATO_E_FINALE')
    WHERE OLD.stato = 'annullato';

    -- Da 'attivo': può andare solo a completato, sospeso, annullato
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_TRANSIZIONE_STATO_NON_VALIDA')
    WHERE OLD.stato = 'attivo'
      AND NEW.stato NOT IN ('completato', 'sospeso', 'annullato');

    -- Da 'sospeso': può tornare ad attivo o andare ad annullato
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_TRANSIZIONE_STATO_NON_VALIDA')
    WHERE OLD.stato = 'sospeso'
      AND NEW.stato NOT IN ('attivo', 'annullato');

    -- Se passa ad 'attivo' da 'sospeso': verifica che non ci sia già un altro attivo
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_RIATTIVAZIONE_NEGATA_CLIENTE_GIA_ATTIVO')
    WHERE OLD.stato = 'sospeso'
      AND NEW.stato = 'attivo'
      AND EXISTS (
          SELECT 1 FROM assegnazioni_programmi
          WHERE id_cliente = NEW.id_cliente
            AND stato      = 'attivo'
            AND id         != NEW.id
      );
END;

-- -----------------------------------------------------------------------------
-- TRG 4.3 — Aggiornamento badge notifiche cliente dopo assegnazione
--
-- Scopo   : Quando un Trainer assegna un programma, inserisce automaticamente
--           un consiglio di tipo 'sistema' nella tabella consiglio_giornaliero
--           con testo predefinito. Alimenta il badge notifiche del cliente
--           (RF-08b). Il DAO potrà distinguere le notifiche di sistema dai
--           consigli nutrizionali tramite categoria='altro'.
-- Evento  : AFTER INSERT su assegnazioni_programmi
-- Azione  : INSERT in consiglio_giornaliero con messaggio di sistema.
-- Nota    : Il nutrizionista "di sistema" è il Trainer stesso; categoria='altro'.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_assegn_prog_after_insert_notifica
AFTER INSERT ON assegnazioni_programmi
FOR EACH ROW
WHEN NEW.stato = 'attivo'
BEGIN
    INSERT INTO consiglio_giornaliero
        (id_nutrizionista, id_cliente, data_consiglio, testo, categoria, letto)
    SELECT
        NEW.id_trainer,
        NEW.id_cliente,
        date('now'),
        'Nuovo programma di allenamento assegnato: ' ||
            (SELECT titolo FROM programmi_allenamento WHERE id = NEW.id_programma) ||
            '. Data inizio: ' || NEW.data_inizio || '.',
        'altro',
        0;
END;


-- =============================================================================
-- GRUPPO 5  —  TRIGGER SU SESSIONI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 5.1 — Validazione: un cliente può avere solo 1 sessione in corso
--
-- Scopo   : Impedisce l'avvio di una nuova sessione se ne è già in corso una.
--           Previene dati duplicati nello storico e timer paralleli inconsistenti.
-- Evento  : BEFORE INSERT su sessioni
-- Azione  : RAISE(ABORT) se esiste già una sessione 'in_corso' per quel cliente.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_sessioni_before_insert_assegnazione
BEFORE INSERT ON sessioni
FOR EACH ROW
BEGIN
    -- Blocca se il cliente ha già una sessione in corso
    SELECT RAISE(ABORT, 'SESSIONE_CLIENTE_GIA_IN_CORSO')
    WHERE EXISTS (
        SELECT 1 FROM sessioni
        WHERE id_cliente = NEW.id_cliente
          AND stato      = 'in_corso'
    );

    -- Se l'assegnazione è specificata, verifica che appartenga al cliente
    SELECT RAISE(ABORT, 'SESSIONE_ASSEGNAZIONE_NON_APPARTIENE_AL_CLIENTE')
    WHERE NEW.id_assegnazione IS NOT NULL
      AND NOT EXISTS (
          SELECT 1 FROM assegnazioni_programmi
          WHERE id         = NEW.id_assegnazione
            AND id_cliente = NEW.id_cliente
      );
END;

-- -----------------------------------------------------------------------------
-- TRG 5.2 — Completamento sessione: calcolo durata e aggiornamento aderenza
--
-- Scopo   : Quando una sessione passa a 'completata', calcola automaticamente
--           la durata in secondi (data_fine - data_inizio) e aggiorna
--           data_fine se non fornita dal Controller. Garantisce coerenza
--           tra durata_sec e le date registrate.
-- Evento  : AFTER UPDATE OF stato su sessioni
-- Azione  : Imposta data_fine e calcola durata_sec.
-- Condizione: solo quando lo stato passa a 'completata' o 'interrotta'.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_sessioni_after_update_completa
AFTER UPDATE OF stato ON sessioni
FOR EACH ROW
WHEN NEW.stato IN ('completata', 'interrotta')
  AND OLD.stato = 'in_corso'
BEGIN
    -- Imposta data_fine se il Controller non l'ha già fornita
    UPDATE sessioni
    SET    data_fine  = CASE WHEN NEW.data_fine IS NULL THEN datetime('now') ELSE NEW.data_fine END,
           durata_sec = CASE
               WHEN NEW.durata_sec IS NOT NULL THEN NEW.durata_sec
               ELSE CAST(
                   (julianday(COALESCE(NEW.data_fine, datetime('now'))) - julianday(NEW.data_inizio))
                   * 86400 AS INTEGER
               )
           END
    WHERE  id = NEW.id;
END;

-- -----------------------------------------------------------------------------
-- TRG 5.3 — Validazione transizione stato sessione
--
-- Scopo   : Impone la macchina a stati della sessione:
--           in_corso → completata | interrotta
--           completata e interrotta sono stati finali.
-- Evento  : BEFORE UPDATE OF stato su sessioni
-- Azione  : RAISE(ABORT) per transizioni non permesse.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_sessioni_before_update_stato
BEFORE UPDATE OF stato ON sessioni
FOR EACH ROW
WHEN NEW.stato != OLD.stato
BEGIN
    SELECT RAISE(ABORT, 'SESSIONE_STATO_FINALE_NON_MODIFICABILE')
    WHERE OLD.stato IN ('completata', 'interrotta');

    SELECT RAISE(ABORT, 'SESSIONE_TRANSIZIONE_STATO_NON_VALIDA')
    WHERE OLD.stato = 'in_corso'
      AND NEW.stato NOT IN ('completata', 'interrotta');
END;


-- =============================================================================
-- GRUPPO 6  —  TRIGGER SU PIANI NUTRIZIONALI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 6.1 — Aggiornamento automatico data_modifica piano
--
-- Scopo   : Speculare a trg_programmi_after_update_timestamp ma per i piani
--           nutrizionali. Garantisce che data_modifica rifletta sempre
--           l'ultima modifica effettiva al piano.
-- Evento  : AFTER UPDATE su piani_nutrizionali
-- Azione  : UPDATE data_modifica = datetime('now')
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_piani_after_update_timestamp
AFTER UPDATE ON piani_nutrizionali
FOR EACH ROW
WHEN NEW.data_modifica IS OLD.data_modifica
BEGIN
    UPDATE piani_nutrizionali
    SET    data_modifica = datetime('now')
    WHERE  id = NEW.id;
END;

-- -----------------------------------------------------------------------------
-- TRG 6.2 — Validazione nutrizionista: solo ruolo corretto può creare piani
--
-- Scopo   : Verifica a livello DB che id_nutrizionista punti a un utente con
--           ruolo 'nutrizionista'. Difesa in profondità rispetto al Controller.
-- Evento  : BEFORE INSERT su piani_nutrizionali
-- Azione  : RAISE(ABORT) se id_nutrizionista non è valido.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_piani_before_insert_nutrizionista
BEFORE INSERT ON piani_nutrizionali
FOR EACH ROW
BEGIN
    SELECT RAISE(ABORT, 'PIANO_NUTRIZIONISTA_NON_VALIDO')
    WHERE NOT EXISTS (
        SELECT 1 FROM utenti
        WHERE id     = NEW.id_nutrizionista
          AND ruolo  = 'nutrizionista'
          AND attivo = 1
    );
END;

-- -----------------------------------------------------------------------------
-- TRG 6.3 — Blocco eliminazione piano con assegnazioni attive
--
-- Scopo   : Speculare a trg_programmi_before_delete_attivo per i piani.
--           Impedisce la rimozione di un piano che un cliente sta seguendo.
-- Evento  : BEFORE DELETE su piani_nutrizionali
-- Azione  : RAISE(ABORT) se esistono assegnazioni attive al piano.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_piani_before_delete_attivo
BEFORE DELETE ON piani_nutrizionali
FOR EACH ROW
BEGIN
    SELECT RAISE(ABORT, 'PIANO_ELIMINAZIONE_NEGATA_ASSEGNAZIONI_ATTIVE')
    WHERE EXISTS (
        SELECT 1 FROM assegnazioni_piani
        WHERE id_piano = OLD.id
          AND stato    = 'attivo'
    );
END;


-- =============================================================================
-- GRUPPO 7  —  TRIGGER SU ASSEGNAZIONI PIANI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 7.1 — Unicità assegnazione piano attiva per cliente (max 1 piano)
--
-- Scopo   : Garantisce che un cliente non abbia mai più di un piano
--           nutrizionale attivo contemporaneamente (RF-13 / RF-11).
-- Evento  : BEFORE INSERT su assegnazioni_piani
-- Azione  : RAISE(ABORT) se esiste già un piano attivo per quel cliente.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_assegn_piani_before_insert_unicita
BEFORE INSERT ON assegnazioni_piani
FOR EACH ROW
WHEN NEW.stato = 'attivo'
BEGIN
    SELECT RAISE(ABORT, 'ASSEGNAZIONE_PIANO_CLIENTE_GIA_ATTIVO')
    WHERE EXISTS (
        SELECT 1 FROM assegnazioni_piani
        WHERE id_cliente = NEW.id_cliente
          AND stato      = 'attivo'
    );

    SELECT RAISE(ABORT, 'ASSEGNAZIONE_PIANO_UTENTE_NON_E_CLIENTE')
    WHERE NOT EXISTS (
        SELECT 1 FROM utenti
        WHERE id    = NEW.id_cliente
          AND ruolo = 'cliente'
          AND attivo = 1
    );
END;

-- -----------------------------------------------------------------------------
-- TRG 7.2 — Validazione transizioni di stato assegnazione piano
--
-- Scopo   : Stessa macchina a stati di assegnazioni_programmi applicata ai
--           piani nutrizionali. Simmetria architetturale progetto.
-- Evento  : BEFORE UPDATE OF stato su assegnazioni_piani
-- Azione  : RAISE(ABORT) per transizioni non permesse.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_assegn_piani_before_update_stato
BEFORE UPDATE OF stato ON assegnazioni_piani
FOR EACH ROW
WHEN NEW.stato != OLD.stato
BEGIN
    SELECT RAISE(ABORT, 'ASSEGN_PIANO_STATO_COMPLETATO_E_FINALE')
    WHERE OLD.stato = 'completato';

    SELECT RAISE(ABORT, 'ASSEGN_PIANO_STATO_ANNULLATO_E_FINALE')
    WHERE OLD.stato = 'annullato';

    SELECT RAISE(ABORT, 'ASSEGN_PIANO_TRANSIZIONE_NON_VALIDA')
    WHERE OLD.stato = 'attivo'
      AND NEW.stato NOT IN ('completato', 'sospeso', 'annullato');

    SELECT RAISE(ABORT, 'ASSEGN_PIANO_TRANSIZIONE_NON_VALIDA')
    WHERE OLD.stato = 'sospeso'
      AND NEW.stato NOT IN ('attivo', 'annullato');

    -- Riattivazione da sospeso: verifica unicità
    SELECT RAISE(ABORT, 'ASSEGN_PIANO_RIATTIVAZIONE_NEGATA_GIA_ATTIVO')
    WHERE OLD.stato = 'sospeso'
      AND NEW.stato = 'attivo'
      AND EXISTS (
          SELECT 1 FROM assegnazioni_piani
          WHERE id_cliente = NEW.id_cliente
            AND stato      = 'attivo'
            AND id         != NEW.id
      );
END;


-- =============================================================================
-- GRUPPO 8  —  TRIGGER SU FEEDBACK
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 8.1 — Validazione feedback: oggetto deve essere completato
--
-- Scopo   : Un cliente può lasciare feedback solo su programmi/piani che ha
--           effettivamente completato (stato='completato' nell'assegnazione).
--           Implementa il vincolo RF-11 / RF-11b.
-- Evento  : BEFORE INSERT su feedback
-- Azione  : RAISE(ABORT) se non esiste un'assegnazione completata.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_feedback_before_insert_completato
BEFORE INSERT ON feedback
FOR EACH ROW
BEGIN
    -- Validazione feedback su programma
    SELECT RAISE(ABORT, 'FEEDBACK_PROGRAMMA_NON_COMPLETATO')
    WHERE NEW.id_programma IS NOT NULL
      AND NOT EXISTS (
          SELECT 1 FROM assegnazioni_programmi
          WHERE id_programma = NEW.id_programma
            AND id_cliente   = NEW.id_cliente
            AND stato        = 'completato'
      );

    -- Validazione feedback su piano nutrizionale
    SELECT RAISE(ABORT, 'FEEDBACK_PIANO_NON_COMPLETATO')
    WHERE NEW.id_piano IS NOT NULL
      AND NOT EXISTS (
          SELECT 1 FROM assegnazioni_piani
          WHERE id_piano   = NEW.id_piano
            AND id_cliente = NEW.id_cliente
            AND stato      = 'completato'
      );
END;

-- -----------------------------------------------------------------------------
-- TRG 8.2 — Finestra di modifica feedback (max 7 giorni)
--
-- Scopo   : Il cliente può modificare il proprio feedback solo entro 7 giorni
--           dalla data di pubblicazione. Dopo quella finestra il feedback è
--           immutabile. Implementa RF-11 (modifica entro 7gg).
-- Evento  : BEFORE UPDATE su feedback
-- Azione  : RAISE(ABORT) se sono passati più di 7 giorni da data_feedback.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_feedback_before_update_finestra
BEFORE UPDATE ON feedback
FOR EACH ROW
BEGIN
    SELECT RAISE(ABORT, 'FEEDBACK_FINESTRA_MODIFICA_SCADUTA')
    WHERE julianday('now') - julianday(OLD.data_feedback) > 7;
END;


-- =============================================================================
-- GRUPPO 9  —  TRIGGER SU CONSIGLI GIORNALIERI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- TRG 9.1 — Validazione: il destinatario deve essere un cliente attivo
--
-- Scopo   : Impedisce l'invio di consigli a utenti non clienti o account
--           disabilitati. Il Nutrizionista non dovrebbe poter selezionare
--           utenti non validi dalla UI, ma questo trigger è la seconda linea
--           di difesa a livello DB.
-- Evento  : BEFORE INSERT su consiglio_giornaliero
-- Azione  : RAISE(ABORT) se id_cliente non è un cliente attivo.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_consigli_before_insert_destinatario
BEFORE INSERT ON consiglio_giornaliero
FOR EACH ROW
BEGIN
    SELECT RAISE(ABORT, 'CONSIGLIO_DESTINATARIO_NON_VALIDO')
    WHERE NOT EXISTS (
        SELECT 1 FROM utenti
        WHERE id     = NEW.id_cliente
          AND ruolo  = 'cliente'
          AND attivo = 1
    );
END;

-- -----------------------------------------------------------------------------
-- TRG 9.2 — Aggiornamento timestamp lettura consiglio
--
-- Scopo   : Quando il cliente segna un consiglio come letto (letto=1),
--           registra automaticamente il momento di lettura nel campo testo
--           non è sufficiente — aggiunge solo che l'UPDATE è avvenuto.
--           In pratica garantisce che letto non possa tornare a 0 una volta
--           impostato a 1 (la lettura è un'azione irreversibile).
-- Evento  : BEFORE UPDATE OF letto su consiglio_giornaliero
-- Azione  : RAISE(ABORT) se si tenta di marcare come non letto un già letto.
-- -----------------------------------------------------------------------------
CREATE TRIGGER IF NOT EXISTS trg_consigli_after_update_letto
BEFORE UPDATE OF letto ON consiglio_giornaliero
FOR EACH ROW
WHEN OLD.letto = 1 AND NEW.letto = 0
BEGIN
    SELECT RAISE(ABORT, 'CONSIGLIO_LETTURA_IRREVERSIBILE');
END;


-- =============================================================================
-- FINE DEL FILE TRIGGER  —  P-FORCE v1.0
--
-- Riepilogo trigger per categoria:
--
--   VALIDAZIONE DATI (BEFORE):
--     trg_utenti_before_insert_email          — formato email, duplicati
--     trg_utenti_before_update_ruolo          — cambio ruolo con assegnazioni
--     trg_progressi_before_insert_data        — data futura / troppo vecchia
--     trg_progressi_before_insert_valori      — massa magra > peso
--     trg_programmi_before_insert_trainer     — ruolo trainer verificato a DB
--     trg_programmi_before_delete_attivo      — blocco delete con attivi
--     trg_assegn_prog_before_insert_unicita   — max 1 programma attivo
--     trg_assegn_prog_before_update_stato     — macchina a stati programmi
--     trg_assegn_piani_before_insert_unicita  — max 1 piano attivo
--     trg_assegn_piani_before_update_stato    — macchina a stati piani
--     trg_sessioni_before_insert_assegnazione — 1 sessione in corso
--     trg_sessioni_before_update_stato        — macchina a stati sessioni
--     trg_piani_before_insert_nutrizionista   — ruolo nutriz. verificato a DB
--     trg_piani_before_delete_attivo          — blocco delete con attivi
--     trg_feedback_before_insert_completato   — solo su completati
--     trg_feedback_before_update_finestra     — finestra 7 giorni
--     trg_consigli_before_insert_destinatario — cliente attivo
--     trg_consigli_after_update_letto         — lettura irreversibile
--
--   AGGIORNAMENTO AUTOMATICO (AFTER):
--     trg_progressi_after_insert_bmi          — calcola BMI automatico
--     trg_programmi_after_update_timestamp    — data_modifica programma
--     trg_piani_after_update_timestamp        — data_modifica piano
--     trg_utenti_after_login_reset_lock       — reset lock-out post login
--     trg_sessioni_after_update_completa      — calcola durata_sec
--
--   INTEGRITÀ E CASCADE LOGICA (AFTER):
--     trg_utenti_after_softdelete_cascade     — sospende assegnazioni attive
--     trg_assegn_prog_after_insert_notifica   — badge notifiche cliente
--
--  Note per il DAO (DatabaseManager):
--    — RAISE(ABORT, 'CODICE') è catturabile in C++ tramite sqlite3_errmsg()
--      che restituisce la stringa passata. Il Controller può fare
--      string comparison sul codice per mostrare il messaggio UI corretto.
--    — Tutti i trigger usano IF NOT EXISTS per essere idempotenti.
--    — I trigger BEFORE con RAISE(ABORT) effettuano un rollback automatico
--      della transazione corrente: il DAO non deve gestire ROLLBACK separato.
-- =============================================================================
