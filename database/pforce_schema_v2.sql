-- =============================================================================
--  P-FORCE  |  Digital Gym Platform  |  Database Schema  v2.0
--  Tecnologia   : SQLite 3
--  Architettura : MVC — Layer DAO (database/)
--  Standard     : 3NF / BCNF  |  RBAC tri-livello
--  Progetto     : Universitario — Anno Accademico 2024/2025
--
--  Struttura per sezioni:
--    0  — Configurazione PRAGMA
--    1  — (rimossa, vedi nota CORREZIONE sotto)
--    2  — Tabelle di lookup / dominio
--    3  — Utenti e profilo cliente
--    4  — Progressi biometrici
--    5  — Programmi di allenamento ed esercizi
--    6  — Composizione programma (N:M programma↔esercizi)
--    7  — Assegnazioni programmi (Trainer → Cliente)
--    8  — Sessioni di allenamento e dettaglio esercizi eseguiti
--    9  — Piani nutrizionali (Piano → Pasti → Alimenti)
--   10  — Consigli giornalieri e assegnazioni piani
--   11  — Feedback (programmi e piani)
--   12  — Viste materializzate (DAO layer)
--   13  — Trigger di integrità e automazione
-- =============================================================================


-- =============================================================================
-- SEZIONE 0  —  CONFIGURAZIONE PRAGMA
-- Queste istruzioni devono essere eseguite a ogni connessione nel costruttore
-- di DatabaseManager prima di qualsiasi operazione sul database.
-- =============================================================================

PRAGMA foreign_keys  = ON;          -- Abilita vincoli di chiave esterna (disabilitati di default in SQLite)
PRAGMA journal_mode  = WAL;         -- Write-Ahead Logging: letture concorrenti durante scrittura
PRAGMA synchronous   = NORMAL;      -- Bilanciamento performance / durabilità
PRAGMA cache_size    = -8000;       -- Cache 8 MB (valore negativo = KB)
PRAGMA temp_store    = MEMORY;      -- Tabelle temporanee in RAM


-- =============================================================================
-- SEZIONE 1  —  (rimossa)
--
-- CORREZIONE: questa sezione conteneva un blocco di DROP TABLE/DROP VIEW
-- IF EXISTS su TUTTE le tabelle (inclusa 'utenti'), eseguito prima dei
-- CREATE TABLE IF NOT EXISTS sottostanti. Il commento originale li
-- descriveva come necessari per rendere lo script "idempotente (eseguibile
-- più volte senza errori)" — ma DatabaseManager::loadSchema() esegue
-- l'INTERO file ad OGNI avvio del server (main.cpp, non solo alla prima
-- creazione del DB): il risultato reale era che ogni riavvio cancellava e
-- ricreava vuote tutte le tabelle, compresi tutti gli account registrati.
-- "Idempotente" (nessun errore se rieseguito) è stato confuso con "non
-- distruttivo" (nessuna perdita di dati se rieseguito) — sono proprietà
-- diverse. I soli CREATE TABLE/VIEW IF NOT EXISTS sottostanti sono davvero
-- entrambe le cose: alla prima esecuzione creano lo schema, alle successive
-- non fanno nulla se le tabelle esistono già (e creano solo le eventuali
-- tabelle nuove aggiunte in una versione successiva dello schema, come
-- profili_professionista — vedi nota lì). Per azzerare il DB in fase di
-- sviluppo/demo, cancellare manualmente il file pforce.sqlite: verrà
-- ricreato da zero al prossimo avvio.
-- =============================================================================


-- =============================================================================
-- SEZIONE 2  —  TABELLE DI LOOKUP / DOMINIO
--
-- Motivazione: separare i valori di dominio in tabelle proprie elimina
-- CHECK constraint ridondanti sparsi nello schema, consente di aggiungere
-- nuovi valori senza migrazioni (INSERT anziché ALTER TABLE + rideploy),
-- e rende la UI popolabile dinamicamente da query semplici.
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Obiettivi fitness associabili al profilo cliente e ai programmi
-- Esempi: Dimagrimento, Massa Muscolare, Resistenza, Mobilità …
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS obiettivi (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    nome        TEXT    NOT NULL UNIQUE
                    CHECK (LENGTH(nome) BETWEEN 2 AND 80),
    descrizione TEXT    CHECK (LENGTH(descrizione) <= 500)
);

-- -----------------------------------------------------------------------------
-- Gruppi muscolari (usati nella libreria esercizi)
-- Esempi: Pettorali, Dorsali, Quadricipiti …
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS muscoli (
    id   INTEGER PRIMARY KEY AUTOINCREMENT,
    nome TEXT    NOT NULL UNIQUE
                    CHECK (LENGTH(nome) BETWEEN 2 AND 60)
);

-- -----------------------------------------------------------------------------
-- Categorie esercizio
-- Esempi: Forza, Cardio, HIIT, Mobilità, Calisthenics …
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS categorie_esercizi (
    id   INTEGER PRIMARY KEY AUTOINCREMENT,
    nome TEXT    NOT NULL UNIQUE
                    CHECK (LENGTH(nome) BETWEEN 2 AND 60)
);


-- =============================================================================
-- SEZIONE 3  —  UTENTI
--
-- Pattern Single-Table Inheritance (STI): un'unica tabella "utenti" con
-- colonna "ruolo" per l'autenticazione unificata.
-- I dati specifici del Cliente (biometrici) sono in una tabella satellite
-- separata (profili_cliente) per rispettare la 3NF:
--   altezza, sesso, data_nascita dipendono dall'entità Cliente,
--   non dal concetto generico di Utente.
-- =============================================================================

CREATE TABLE IF NOT EXISTS utenti (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    nome                TEXT    NOT NULL CHECK (LENGTH(nome) BETWEEN 1 AND 100),
    cognome             TEXT    NOT NULL CHECK (LENGTH(cognome) BETWEEN 1 AND 100),
    -- AGGIUNTA: username referenziato pervasivamente da AuthController,
    -- SessionManager, UserController (verifica unicità, login, DTO di
    -- risposta) e dal form di registrazione (gui/register.html), ma la
    -- colonna mancava dallo schema originale. Trovato eseguendo il server
    -- HTTP end-to-end: POST /api/auth/registra falliva con
    -- "no such column: username" (SessionManager.cpp interroga
    -- "SELECT ... WHERE LOWER(username) = LOWER(?)"). Vincoli coerenti con
    -- Validator::validateUsername (3-30 caratteri, già implementato).
    username            TEXT    NOT NULL UNIQUE
                                    CHECK (LENGTH(username) BETWEEN 3 AND 30),
    email               TEXT    NOT NULL UNIQUE
                                    CHECK (
                                        LENGTH(email) BETWEEN 5 AND 255 AND
                                        email LIKE '%_@_%.__%'           -- validazione minima formato email
                                    ),
    password_hash       TEXT    NOT NULL CHECK (LENGTH(password_hash) >= 32), -- SHA-256 salted (64 hex) o bcrypt (60 char)
    ruolo               TEXT    NOT NULL
                                    CHECK (ruolo IN ('cliente', 'trainer', 'nutrizionista')),
    attivo              INTEGER NOT NULL DEFAULT 1
                                    CHECK (attivo IN (0, 1)),             -- 0 = account disabilitato (soft delete)
    data_registrazione  TEXT    NOT NULL DEFAULT (datetime('now')),
    ultimo_accesso      TEXT,                                             -- aggiornato dal DAO ad ogni login
    tentativi_login     INTEGER NOT NULL DEFAULT 0
                                    CHECK (tentativi_login >= 0),         -- usato per il lock-out (>5 → blocco 15 min)
    bloccato_fino       TEXT                                              -- datetime ISO 8601; NULL = non bloccato
);

-- Indice su email: lookup O(log n) durante autenticazione (chiamata ad ogni login)
CREATE UNIQUE INDEX IF NOT EXISTS idx_utenti_email ON utenti(email);
CREATE UNIQUE INDEX IF NOT EXISTS idx_utenti_username ON utenti(username);

-- Indice su ruolo: listing filtrato per pannello Admin / assegnazioni
CREATE INDEX IF NOT EXISTS idx_utenti_ruolo ON utenti(ruolo);

-- -----------------------------------------------------------------------------
-- Profilo biometrico del Cliente (relazione 1:1 con utenti)
--
-- Separato da utenti per due ragioni:
--   1) 3NF: gli attributi biometrici dipendono dal ruolo 'cliente',
--      non dall'entità generica Utente → dipendenza transitiva risolta.
--   2) Privacy: il profilo può essere cancellato separatamente dall'account
--      (diritto all'oblio, GDPR Art. 17) tramite semplice DELETE su questa tabella.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS profili_cliente (
    id_utente           INTEGER PRIMARY KEY
                            REFERENCES utenti(id) ON DELETE CASCADE,
    -- CORREZIONE: il CHECK originale confrontava data_nascita con date('now'),
    -- ma SQLite vieta funzioni non deterministiche nei CHECK constraint
    -- ("non-deterministic use of date() in a CHECK constraint" — verificato
    -- eseguendo il seed reale). Il CHECK qui valida solo il formato; il
    -- vincolo "non futura" è spostato nel trigger
    -- trg_profili_cliente_before_data_nascita_futura (pforce_triggers.sql),
    -- stesso pattern già usato per PROGRESSI_DATA_FUTURA_NON_AMMESSA.
    data_nascita        TEXT    CHECK (
                                    data_nascita IS NULL OR
                                    data_nascita GLOB '????-??-??'
                                ),                                        -- ISO 8601 YYYY-MM-DD
    sesso               TEXT    CHECK (sesso IN ('M', 'F', 'altro') OR sesso IS NULL),
    altezza_cm          REAL    CHECK (altezza_cm IS NULL OR altezza_cm BETWEEN 50 AND 300),
    peso_kg_iniziale    REAL    CHECK (peso_kg_iniziale IS NULL OR peso_kg_iniziale BETWEEN 10 AND 500),
    id_obiettivo        INTEGER REFERENCES obiettivi(id) ON DELETE SET NULL,
    note_mediche        TEXT    CHECK (note_mediche IS NULL OR LENGTH(note_mediche) <= 2000),
    data_creazione      TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- -----------------------------------------------------------------------------
-- AGGIUNTA: profilo professionista (Trainer / Nutrizionista), relazione 1:1
-- con utenti — mancava del tutto in questo schema pur essendo referenziata
-- da AuthController::inserisciProfiloRuolo() (creata al momento della
-- registrazione, INSERT INTO profili_professionista) e da UserController::
-- profiloProfessionista()/modificaProfiloProfessionista() (SELECT/UPSERT).
-- Senza questa tabella ogni registrazione con ruolo 'trainer' o
-- 'nutrizionista' falliva con "no such table: profili_professionista",
-- un errore SQLite generico (non un vincolo) rientrato nel catch-all di
-- DatabaseManager::throwMappedException → "Errore durante l'elaborazione
-- dei dati." mostrato in UI, indistinguibile a schermo da un errore
-- qualunque.
--
-- Stessa ragione di separazione di profili_cliente (3NF: attributi che
-- dipendono dal ruolo 'trainer'/'nutrizionista', non dall'utente generico).
-- Trainer e Nutrizionista condividono questa tabella (Single Table
-- Inheritance sul campo utenti.ruolo), coerente con il commento già
-- presente in AuthController.cpp SEZIONE 9.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS profili_professionista (
    id_utente           INTEGER PRIMARY KEY
                            REFERENCES utenti(id) ON DELETE CASCADE,
    specializzazione    TEXT    CHECK (specializzazione IS NULL OR LENGTH(specializzazione) <= 200),
    bio                 TEXT    CHECK (bio IS NULL OR LENGTH(bio) <= 2000),
    -- Solo >= 0: stesso (unico) vincolo già validato lato Controller in
    -- UserController::modificaProfiloProfessionista, per non introdurre nel
    -- DB un limite più stretto di quello atteso dall'applicazione.
    tariffa_oraria      REAL    CHECK (tariffa_oraria IS NULL OR tariffa_oraria >= 0),
    sito_web            TEXT    CHECK (sito_web IS NULL OR LENGTH(sito_web) <= 300),
    data_creazione      TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- -----------------------------------------------------------------------------
-- Token di recupero password ("password dimenticata").
--
-- AGGIUNTA: il link "Dimenticata?" in gui/login.html puntava a
-- gui/recovery.html (mai creato) e non esisteva alcuna infrastruttura
-- backend (nessuna tabella, nessun metodo Controller). Il progetto non ha
-- un server SMTP configurato, quindi il flusso "invio email" è simulato:
-- il link di reset viene restituito direttamente nella risposta HTTP della
-- richiesta (vedi AuthController::richiediResetPassword / endpoint
-- POST /api/auth/password-reset/richiedi in src/main.cpp) invece di essere
-- spedito via email reale — stessa logica applicativa di un flusso vero
-- (token con scadenza, monouso), solo senza il layer di invio.
--
-- Un utente può avere più token nel tempo (richieste ripetute); i vecchi
-- token non utilizzati vengono invalidati (utilizzato = 1) ogni volta che
-- se ne genera uno nuovo, per evitare che restino più link validi in parallelo.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS password_reset_tokens (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    id_utente           INTEGER NOT NULL
                            REFERENCES utenti(id) ON DELETE CASCADE,
    token               TEXT    NOT NULL UNIQUE
                                    CHECK (LENGTH(token) = 64),           -- 32 byte casuali, esadecimale
    data_creazione      TEXT    NOT NULL DEFAULT (datetime('now')),
    data_scadenza       TEXT    NOT NULL,                                -- datetime('now', '+30 minutes') alla creazione
    utilizzato          INTEGER NOT NULL DEFAULT 0
                                    CHECK (utilizzato IN (0, 1))
);

CREATE UNIQUE INDEX IF NOT EXISTS idx_password_reset_tokens_token
    ON password_reset_tokens(token);
CREATE INDEX IF NOT EXISTS idx_password_reset_tokens_utente
    ON password_reset_tokens(id_utente, utilizzato);


-- =============================================================================
-- SEZIONE 4  —  PROGRESSI BIOMETRICI
--
-- Modellata come serie temporale separata (non colonna in profili_cliente)
-- per supportare misurazioni multiple nel tempo → storico e grafici.
-- Il BMI viene calcolato automaticamente dal trigger trg_calcola_bmi.
-- =============================================================================

CREATE TABLE IF NOT EXISTS progressi (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    id_utente           INTEGER NOT NULL
                            REFERENCES utenti(id) ON DELETE CASCADE,
    data_misura         TEXT    NOT NULL DEFAULT (date('now'))
                                    CHECK (data_misura GLOB '????-??-??'),
    peso_kg             REAL    CHECK (peso_kg IS NULL OR peso_kg BETWEEN 10 AND 500),
    bmi                 REAL    CHECK (bmi IS NULL OR bmi BETWEEN 5 AND 100),  -- calcolato dal trigger
    massa_grassa_pct    REAL    CHECK (massa_grassa_pct IS NULL OR massa_grassa_pct BETWEEN 0 AND 100),
    massa_magra_kg      REAL    CHECK (massa_magra_kg IS NULL OR massa_magra_kg BETWEEN 0 AND 400),
    note                TEXT    CHECK (note IS NULL OR LENGTH(note) <= 500),
    UNIQUE (id_utente, data_misura)                                       -- una sola misurazione per giorno per utente
);

CREATE INDEX IF NOT EXISTS idx_progressi_utente_data
    ON progressi(id_utente, data_misura DESC);


-- =============================================================================
-- SEZIONE 5  —  PROGRAMMI DI ALLENAMENTO ED ESERCIZI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Programmi di allenamento creati dai Trainer
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS programmi_allenamento (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    titolo              TEXT    NOT NULL CHECK (LENGTH(titolo) BETWEEN 3 AND 200),
    descrizione         TEXT    CHECK (descrizione IS NULL OR LENGTH(descrizione) <= 2000),
    id_obiettivo        INTEGER REFERENCES obiettivi(id) ON DELETE SET NULL,
    livello             TEXT    NOT NULL
                                    CHECK (livello IN ('principiante', 'intermedio', 'avanzato')),
    durata_settimane    INTEGER CHECK (durata_settimane IS NULL OR durata_settimane BETWEEN 1 AND 104),
    sessioni_settimana  INTEGER CHECK (sessioni_settimana IS NULL OR sessioni_settimana BETWEEN 1 AND 14),
    id_trainer          INTEGER NOT NULL
                                    REFERENCES utenti(id) ON DELETE RESTRICT,  -- un programma non perde l'autore
    pubblico            INTEGER NOT NULL DEFAULT 0
                                    CHECK (pubblico IN (0, 1)),                -- 0 = privato, 1 = catalogo pubblico
    data_creazione      TEXT    NOT NULL DEFAULT (datetime('now')),
    data_modifica       TEXT                                              -- aggiornato dal trigger trg_programma_modifica
);

CREATE INDEX IF NOT EXISTS idx_programmi_trainer    ON programmi_allenamento(id_trainer);
CREATE INDEX IF NOT EXISTS idx_programmi_livello    ON programmi_allenamento(livello);
CREATE INDEX IF NOT EXISTS idx_programmi_obiettivo  ON programmi_allenamento(id_obiettivo);
CREATE INDEX IF NOT EXISTS idx_programmi_pubblico   ON programmi_allenamento(pubblico)
    WHERE pubblico = 1;                                                   -- indice parziale: solo programmi pubblici

-- -----------------------------------------------------------------------------
-- Libreria globale di esercizi
-- Condivisa tra tutti i Trainer; il campo id_creatore traccia l'ownership
-- per applicare la policy "solo il creatore può modificare/eliminare".
-- ON DELETE RESTRICT su id_creatore: se il trainer viene disabilitato,
-- gli esercizi rimangono accessibili (la libreria è patrimonio comune).
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS esercizi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    nome            TEXT    NOT NULL UNIQUE
                                CHECK (LENGTH(nome) BETWEEN 2 AND 200),
    descrizione     TEXT    CHECK (descrizione IS NULL OR LENGTH(descrizione) <= 2000),
    id_categoria    INTEGER REFERENCES categorie_esercizi(id) ON DELETE SET NULL,
    video_link      TEXT    CHECK (video_link IS NULL OR LENGTH(video_link) <= 500),
    immagine_url    TEXT    CHECK (immagine_url IS NULL OR LENGTH(immagine_url) <= 500),
    id_creatore     INTEGER REFERENCES utenti(id) ON DELETE SET NULL,     -- SET NULL: esercizio rimane se trainer eliminato
    data_creazione  TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE INDEX IF NOT EXISTS idx_esercizi_categoria ON esercizi(id_categoria);
CREATE INDEX IF NOT EXISTS idx_esercizi_creatore  ON esercizi(id_creatore);

-- -----------------------------------------------------------------------------
-- Tabella ponte N:M  esercizi ↔ muscoli
-- Attributo "tipo" distingue muscolo primario (principale) da secondario
-- (sinergico / stabilizzatore), utile per la UI e per query di ricerca.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS esercizio_muscoli (
    id_esercizio    INTEGER NOT NULL REFERENCES esercizi(id) ON DELETE CASCADE,
    id_muscolo      INTEGER NOT NULL REFERENCES muscoli(id)  ON DELETE CASCADE,
    tipo            TEXT    NOT NULL DEFAULT 'primario'
                                CHECK (tipo IN ('primario', 'secondario')),
    PRIMARY KEY (id_esercizio, id_muscolo)
);


-- =============================================================================
-- SEZIONE 6  —  COMPOSIZIONE PROGRAMMA
--
-- Tabella ponte N:M programma↔esercizi con attributi propri (serie, rip,
-- giorno, ordine). Ogni riga rappresenta un esercizio pianificato in un
-- giorno specifico di una settimana del programma.
--
-- Normalizzazione: gli attributi (serie, ripetizioni, giorno) dipendono
-- dalla tupla (id_programma, id_esercizio, settimana, giorno, ordine)
-- nella sua interezza → 2NF e 3NF rispettate.
-- =============================================================================

CREATE TABLE IF NOT EXISTS programma_esercizi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_programma    INTEGER NOT NULL
                        REFERENCES programmi_allenamento(id) ON DELETE CASCADE,
    id_esercizio    INTEGER NOT NULL
                        REFERENCES esercizi(id) ON DELETE RESTRICT,       -- blocca eliminazione esercizi in uso
    settimana       INTEGER NOT NULL DEFAULT 1
                        CHECK (settimana >= 1),
    giorno          INTEGER NOT NULL
                        CHECK (giorno BETWEEN 1 AND 7),                   -- 1=Lunedì … 7=Domenica
    ordine          INTEGER NOT NULL DEFAULT 1
                        CHECK (ordine >= 1),                              -- ordine dell'esercizio nel giorno
    serie           INTEGER NOT NULL
                        CHECK (serie BETWEEN 1 AND 20),
    ripetizioni     INTEGER CHECK (ripetizioni IS NULL OR ripetizioni BETWEEN 1 AND 200),  -- NULL = AMRAP o a tempo
    durata_sec      INTEGER CHECK (durata_sec IS NULL OR durata_sec > 0),                  -- NULL se a ripetizioni
    peso_kg         REAL    CHECK (peso_kg IS NULL OR peso_kg >= 0),                       -- suggerimento facoltativo
    riposo_sec      INTEGER NOT NULL DEFAULT 60
                        CHECK (riposo_sec >= 0),
    note            TEXT    CHECK (note IS NULL OR LENGTH(note) <= 500),
    -- Vincolo di unicità: un solo slot (programma, settimana, giorno, ordine)
    UNIQUE (id_programma, settimana, giorno, ordine)
);

CREATE INDEX IF NOT EXISTS idx_pe_programma ON programma_esercizi(id_programma);


-- =============================================================================
-- SEZIONE 7  —  ASSEGNAZIONI PROGRAMMI  (Trainer → Cliente)
--
-- Relazione ternaria Trainer–Programma–Cliente con stato e date.
-- Il vincolo di unicità (id_programma, id_cliente, data_inizio) impedisce
-- assegnazioni duplicate dello stesso programma allo stesso cliente
-- nella stessa data di inizio.
-- Il vincolo di business "max 1 programma attivo" è verificato a livello
-- di Controller (C++): lo schema supporta stati multipli ma il Controller
-- blocca una nuova assegnazione 'attivo' se ne esiste già una.
-- =============================================================================

CREATE TABLE IF NOT EXISTS assegnazioni_programmi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_programma    INTEGER NOT NULL
                        REFERENCES programmi_allenamento(id) ON DELETE CASCADE,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_trainer      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE RESTRICT,         -- il trainer assegnante non può sparire
    data_inizio     TEXT    NOT NULL DEFAULT (date('now'))
                                CHECK (data_inizio GLOB '????-??-??'),
    data_fine       TEXT    CHECK (
                                data_fine IS NULL OR
                                (data_fine GLOB '????-??-??' AND data_fine >= data_inizio)
                            ),
    stato           TEXT    NOT NULL DEFAULT 'attivo'
                                CHECK (stato IN ('attivo', 'completato', 'sospeso', 'annullato')),
    note            TEXT    CHECK (note IS NULL OR LENGTH(note) <= 500),
    UNIQUE (id_programma, id_cliente, data_inizio)
);

CREATE INDEX IF NOT EXISTS idx_ap_cliente ON assegnazioni_programmi(id_cliente, stato);
CREATE INDEX IF NOT EXISTS idx_ap_trainer ON assegnazioni_programmi(id_trainer);
CREATE INDEX IF NOT EXISTS idx_ap_stato   ON assegnazioni_programmi(stato)
    WHERE stato = 'attivo';                                               -- indice parziale: query frequenti su attivi


-- =============================================================================
-- SEZIONE 8  —  SESSIONI DI ALLENAMENTO
--
-- Una sessione è l'istanza concreta di un allenamento eseguito dal Cliente.
-- Può essere legata a un'assegnazione (FK nullable) oppure essere "libera"
-- (es. allenamento spontaneo fuori da un programma assegnato).
-- =============================================================================

CREATE TABLE IF NOT EXISTS sessioni (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_assegnazione INTEGER
                        REFERENCES assegnazioni_programmi(id) ON DELETE SET NULL,  -- SET NULL: sessione storica preservata
    data_inizio     TEXT    NOT NULL DEFAULT (datetime('now'))
                                CHECK (data_inizio GLOB '????-??-?? ??:??:??'),
    data_fine       TEXT    CHECK (
                                data_fine IS NULL OR
                                (data_fine GLOB '????-??-?? ??:??:??' AND data_fine >= data_inizio)
                            ),
    durata_sec      INTEGER CHECK (durata_sec IS NULL OR durata_sec >= 0),
    calorie_stimate REAL    CHECK (calorie_stimate IS NULL OR calorie_stimate >= 0),
    stato           TEXT    NOT NULL DEFAULT 'in_corso'
                                CHECK (stato IN ('in_corso', 'completata', 'interrotta')),
    note_cliente    TEXT    CHECK (note_cliente IS NULL OR LENGTH(note_cliente) <= 1000)
);

CREATE INDEX IF NOT EXISTS idx_sessioni_cliente ON sessioni(id_cliente, data_inizio DESC);
CREATE INDEX IF NOT EXISTS idx_sessioni_stato   ON sessioni(stato);

-- -----------------------------------------------------------------------------
-- Dettaglio esercizi eseguiti in sessione
--
-- Uno "snapshot" dei valori reali misurati dal Cliente durante la sessione.
-- Non collegato direttamente a programma_esercizi perché i valori reali
-- possono divergere dal piano (es. peso diverso, meno serie per affaticamento).
-- ON DELETE RESTRICT su id_esercizio: uno snapshot storico non deve sparire
-- se l'esercizio viene rimosso dalla libreria.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS sessione_esercizi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_sessione     INTEGER NOT NULL
                        REFERENCES sessioni(id) ON DELETE CASCADE,
    id_esercizio    INTEGER NOT NULL
                        REFERENCES esercizi(id) ON DELETE RESTRICT,
    ordine          INTEGER NOT NULL DEFAULT 1
                        CHECK (ordine >= 1),
    serie_eseguite  INTEGER NOT NULL DEFAULT 0
                        CHECK (serie_eseguite >= 0),
    ripetizioni_eff TEXT    CHECK (ripetizioni_eff IS NULL OR LENGTH(ripetizioni_eff) <= 200),  -- es. "10,9,8" CSV
    peso_kg_eff     REAL    CHECK (peso_kg_eff IS NULL OR peso_kg_eff >= 0),
    durata_eff_sec  INTEGER CHECK (durata_eff_sec IS NULL OR durata_eff_sec >= 0),
    completato      INTEGER NOT NULL DEFAULT 0
                        CHECK (completato IN (0, 1))
);

CREATE INDEX IF NOT EXISTS idx_se_sessione ON sessione_esercizi(id_sessione);


-- =============================================================================
-- SEZIONE 9  —  PIANI NUTRIZIONALI
--
-- Struttura gerarchica in 3 livelli: Piano → Pasti → Alimenti.
-- La libreria alimenti è una tabella autonoma riusabile tra piani diversi
-- (normalizzazione 3NF: kcal_per_100g è proprietà intrinseca dell'alimento,
-- non del pasto che lo contiene).
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Libreria globale di alimenti con macronutrienti per 100g
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS alimenti (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    nome            TEXT    NOT NULL UNIQUE
                                CHECK (LENGTH(nome) BETWEEN 2 AND 200),
    kcal_per_100g   REAL    NOT NULL
                                CHECK (kcal_per_100g >= 0 AND kcal_per_100g <= 1000),
    proteine_g      REAL    CHECK (proteine_g IS NULL OR (proteine_g >= 0 AND proteine_g <= 100)),
    carboidrati_g   REAL    CHECK (carboidrati_g IS NULL OR (carboidrati_g >= 0 AND carboidrati_g <= 100)),
    grassi_g        REAL    CHECK (grassi_g IS NULL OR (grassi_g >= 0 AND grassi_g <= 100)),
    fibre_g         REAL    CHECK (fibre_g IS NULL OR (fibre_g >= 0 AND fibre_g <= 100)),
    fonte           TEXT    CHECK (fonte IS NULL OR LENGTH(fonte) <= 100)  -- es. "USDA", "manuale", "CREA"
);

CREATE INDEX IF NOT EXISTS idx_alimenti_nome ON alimenti(nome);

-- -----------------------------------------------------------------------------
-- Piani nutrizionali creati dai Nutrizionisti
-- ON DELETE RESTRICT su id_nutrizionista: il piano rimane quando il
-- nutrizionista viene disabilitato (storico clienti preservato).
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS piani_nutrizionali (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    titolo              TEXT    NOT NULL CHECK (LENGTH(titolo) BETWEEN 3 AND 200),
    descrizione         TEXT    CHECK (descrizione IS NULL OR LENGTH(descrizione) <= 2000),
    kcal_giornaliere    REAL    CHECK (kcal_giornaliere IS NULL OR kcal_giornaliere BETWEEN 0 AND 10000),
    id_nutrizionista    INTEGER NOT NULL
                                    REFERENCES utenti(id) ON DELETE RESTRICT,
    pubblico            INTEGER NOT NULL DEFAULT 0
                                    CHECK (pubblico IN (0, 1)),
    data_creazione      TEXT    NOT NULL DEFAULT (datetime('now')),
    data_modifica       TEXT                                              -- aggiornato dal trigger trg_piano_modifica
);

CREATE INDEX IF NOT EXISTS idx_pn_nutrizionista ON piani_nutrizionali(id_nutrizionista);
CREATE INDEX IF NOT EXISTS idx_pn_pubblico      ON piani_nutrizionali(pubblico)
    WHERE pubblico = 1;

-- -----------------------------------------------------------------------------
-- Pasti di un piano (es. Colazione, Pranzo, Cena, Spuntino)
-- Ordine e orario_suggerito permettono alla UI di presentarli in sequenza.
-- UNIQUE (id_piano, ordine): non possono esistere due pasti con lo stesso
-- numero d'ordine nello stesso piano.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS pasti (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    id_piano            INTEGER NOT NULL
                            REFERENCES piani_nutrizionali(id) ON DELETE CASCADE,
    nome                TEXT    NOT NULL CHECK (LENGTH(nome) BETWEEN 1 AND 100),
    ordine              INTEGER NOT NULL DEFAULT 1
                                    CHECK (ordine >= 1),
    orario_suggerito    TEXT    CHECK (orario_suggerito IS NULL OR orario_suggerito GLOB '??:??'),  -- HH:MM
    UNIQUE (id_piano, ordine)
);

CREATE INDEX IF NOT EXISTS idx_pasti_piano ON pasti(id_piano);

-- -----------------------------------------------------------------------------
-- Composizione pasto → alimenti con grammatura specifica
-- quantita_g è la grammatura effettiva dell'alimento nel pasto;
-- le kcal per quel pasto si calcolano come:
--   kcal = alimenti.kcal_per_100g * pasto_alimenti.quantita_g / 100
-- (calcolo a runtime nel DAO, non in colonna calcolata per mantenere
--  la 3NF: le kcal dipendono da alimento + quantità, non da pasto_alimenti solo)
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS pasto_alimenti (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    id_pasto    INTEGER NOT NULL REFERENCES pasti(id)     ON DELETE CASCADE,
    id_alimento INTEGER NOT NULL REFERENCES alimenti(id)  ON DELETE RESTRICT,  -- storico preservato
    quantita_g  REAL    NOT NULL CHECK (quantita_g > 0 AND quantita_g <= 5000),
    note        TEXT    CHECK (note IS NULL OR LENGTH(note) <= 300),
    UNIQUE (id_pasto, id_alimento)                                        -- un alimento una sola volta per pasto
);

CREATE INDEX IF NOT EXISTS idx_pa_pasto ON pasto_alimenti(id_pasto);


-- =============================================================================
-- SEZIONE 10  —  CONSIGLI GIORNALIERI E ASSEGNAZIONI PIANI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Consigli nutrizionali inviati dal Nutrizionista a un Cliente
-- La colonna "letto" supporta il badge notifiche (contatore non-letti).
-- ON DELETE CASCADE su entrambe le FK: il consiglio sparisce se chi lo
-- ha inviato o ricevuto viene eliminato (dati reciprocamente legati).
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS consiglio_giornaliero (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    id_nutrizionista    INTEGER NOT NULL
                            REFERENCES utenti(id) ON DELETE CASCADE,
    id_cliente          INTEGER NOT NULL
                            REFERENCES utenti(id) ON DELETE CASCADE,
    data_consiglio      TEXT    NOT NULL DEFAULT (date('now'))
                                    CHECK (data_consiglio GLOB '????-??-??'),
    testo               TEXT    NOT NULL CHECK (LENGTH(testo) BETWEEN 1 AND 2000),
    categoria           TEXT    CHECK (categoria IN ('idratazione', 'integrazione', 'timing', 'abitudini', 'altro')
                                       OR categoria IS NULL),
    letto               INTEGER NOT NULL DEFAULT 0
                                    CHECK (letto IN (0, 1))
);

CREATE INDEX IF NOT EXISTS idx_cg_cliente
    ON consiglio_giornaliero(id_cliente, data_consiglio DESC);
CREATE INDEX IF NOT EXISTS idx_cg_non_letti
    ON consiglio_giornaliero(id_cliente, letto)
    WHERE letto = 0;                                                      -- indice parziale: badge non-letti frequente

-- -----------------------------------------------------------------------------
-- Assegnazioni piani nutrizionali (Nutrizionista → Cliente)
-- Stessa struttura di assegnazioni_programmi per simmetria architetturale.
-- Il vincolo "max 1 piano attivo" è verificato a livello di Controller.
-- -----------------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS assegnazioni_piani (
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    id_piano            INTEGER NOT NULL
                            REFERENCES piani_nutrizionali(id) ON DELETE CASCADE,
    id_cliente          INTEGER NOT NULL
                            REFERENCES utenti(id) ON DELETE CASCADE,
    id_nutrizionista    INTEGER NOT NULL
                            REFERENCES utenti(id) ON DELETE RESTRICT,
    data_inizio         TEXT    NOT NULL DEFAULT (date('now'))
                                    CHECK (data_inizio GLOB '????-??-??'),
    data_fine           TEXT    CHECK (
                                    data_fine IS NULL OR
                                    (data_fine GLOB '????-??-??' AND data_fine >= data_inizio)
                                ),
    stato               TEXT    NOT NULL DEFAULT 'attivo'
                                    CHECK (stato IN ('attivo', 'completato', 'sospeso', 'annullato')),
    UNIQUE (id_piano, id_cliente, data_inizio)
);

CREATE INDEX IF NOT EXISTS idx_assp_cliente ON assegnazioni_piani(id_cliente, stato);
CREATE INDEX IF NOT EXISTS idx_assp_nutriz  ON assegnazioni_piani(id_nutrizionista);


-- =============================================================================
-- SEZIONE 11  —  FEEDBACK
--
-- Un'unica tabella con due FK nullable (id_programma, id_piano).
-- Un CHECK garantisce che esattamente una delle due FK sia valorizzata
-- (Pattern "exclusive arc"): impossibile avere feedback su entrambi
-- o su nessuno.
--
-- I vincoli UNIQUE (id_cliente, id_programma) e UNIQUE (id_cliente, id_piano)
-- garantiscono un solo feedback per cliente per oggetto.
-- SQLite supporta NULL in UNIQUE: più righe con id_programma IS NULL
-- e id_piano diverso sono permesse correttamente.
-- =============================================================================

CREATE TABLE IF NOT EXISTS feedback (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_programma    INTEGER
                        REFERENCES programmi_allenamento(id) ON DELETE CASCADE,
    id_piano        INTEGER
                        REFERENCES piani_nutrizionali(id) ON DELETE CASCADE,
    voto            INTEGER NOT NULL
                        CHECK (voto BETWEEN 1 AND 5),
    commento        TEXT    CHECK (commento IS NULL OR LENGTH(commento) <= 1000),
    data_feedback   TEXT    NOT NULL DEFAULT (datetime('now')),
    -- Vincolo esclusività: esattamente un target valorizzato
    CHECK (
        (id_programma IS NOT NULL AND id_piano IS NULL) OR
        (id_programma IS NULL     AND id_piano IS NOT NULL)
    ),
    -- Un cliente lascia al massimo un feedback per programma
    UNIQUE (id_cliente, id_programma),
    -- Un cliente lascia al massimo un feedback per piano
    UNIQUE (id_cliente, id_piano)
);

CREATE INDEX IF NOT EXISTS idx_feedback_programma ON feedback(id_programma);
CREATE INDEX IF NOT EXISTS idx_feedback_piano      ON feedback(id_piano);


-- =============================================================================
-- SEZIONE 12  —  VISTE (Query Layer / DAO)
--
-- Le viste incapsulano JOIN complesse e semplificano i Controller MVC.
-- Il DAO le espone come metodi getter senza che i Controller conoscano
-- i dettagli delle tabelle sottostanti.
-- =============================================================================

-- Vista: profilo completo del Cliente (join utenti + profili_cliente + obiettivi)
-- Usata da: DAO.getProfiloCliente(id)
CREATE VIEW IF NOT EXISTS v_profilo_cliente AS
SELECT
    u.id,
    u.nome                          AS nome,
    u.cognome                       AS cognome,
    u.nome || ' ' || u.cognome      AS nome_completo,
    u.email,
    u.data_registrazione,
    u.attivo,
    pc.data_nascita,
    pc.sesso,
    pc.altezza_cm,
    pc.peso_kg_iniziale,
    pc.note_mediche,
    o.nome                          AS obiettivo
FROM utenti u
JOIN profili_cliente pc ON pc.id_utente = u.id
LEFT JOIN obiettivi  o  ON o.id = pc.id_obiettivo
WHERE u.ruolo = 'cliente';

-- Vista: ultima misurazione biometrica per cliente (subquery correlata)
-- Usata da: DAO.getUltimoProgresso(id_utente) → widget peso/BMI in dashboard
CREATE VIEW IF NOT EXISTS v_ultimo_progresso AS
SELECT p.*
FROM progressi p
WHERE p.id = (
    SELECT id FROM progressi p2
    WHERE  p2.id_utente = p.id_utente
    ORDER  BY data_misura DESC
    LIMIT  1
);

-- Vista: sessioni con statistiche aggregate (esercizi totali / completati)
-- Usata da: DAO.getSessioniCliente(id) → storico attività
CREATE VIEW IF NOT EXISTS v_sessioni_riepilogo AS
SELECT
    s.id,
    s.id_cliente,
    u.nome || ' ' || u.cognome      AS cliente,
    pa.titolo                       AS programma,
    s.data_inizio,
    s.durata_sec,
    s.calorie_stimate,
    s.stato,
    COUNT(se.id)                    AS esercizi_totali,
    SUM(se.completato)              AS esercizi_completati
FROM sessioni s
JOIN utenti u                            ON u.id  = s.id_cliente
LEFT JOIN assegnazioni_programmi ap      ON ap.id = s.id_assegnazione
LEFT JOIN programmi_allenamento  pa      ON pa.id = ap.id_programma
LEFT JOIN sessione_esercizi      se      ON se.id_sessione = s.id
GROUP BY s.id;

-- Vista: aderenza settimanale per cliente (sessioni completate negli ultimi 7 giorni)
-- Usata da: DAO.getAderenzaSettimanale() → KPI pannello Trainer
CREATE VIEW IF NOT EXISTS v_aderenza_settimanale AS
SELECT
    id_cliente,
    COUNT(*)                        AS sessioni_completate_7gg,
    SUM(durata_sec) / 60.0          AS minuti_totali_7gg
FROM sessioni
WHERE stato       = 'completata'
  AND data_inizio >= datetime('now', '-7 days')
GROUP BY id_cliente;

-- Vista: rating medio per programma (join con feedback e trainer)
-- Usata da: DAO.getCatalogoProgrammi() → catalogo con stelle e numero recensioni
CREATE VIEW IF NOT EXISTS v_rating_programmi AS
SELECT
    p.id,
    p.titolo,
    p.livello,
    p.pubblico,
    u.nome || ' ' || u.cognome      AS trainer,
    o.nome                          AS obiettivo,
    COUNT(f.id)                     AS num_feedback,
    ROUND(AVG(f.voto), 2)           AS voto_medio
FROM programmi_allenamento p
JOIN utenti u          ON u.id = p.id_trainer
LEFT JOIN obiettivi  o ON o.id = p.id_obiettivo
LEFT JOIN feedback   f ON f.id_programma = p.id
GROUP BY p.id;

-- Vista: rating medio per piano nutrizionale
-- Usata da: DAO.getRatingPiani() → dashboard Nutrizionista
CREATE VIEW IF NOT EXISTS v_rating_piani AS
SELECT
    pn.id,
    pn.titolo,
    pn.pubblico,
    u.nome || ' ' || u.cognome      AS nutrizionista,
    COUNT(f.id)                     AS num_feedback,
    ROUND(AVG(f.voto), 2)           AS voto_medio
FROM piani_nutrizionali pn
JOIN utenti u        ON u.id = pn.id_nutrizionista
LEFT JOIN feedback f ON f.id_piano = pn.id
GROUP BY pn.id;


-- =============================================================================
-- SEZIONE 13  —  TRIGGER DI INTEGRITÀ E AUTOMAZIONE
--
-- I trigger sostituiscono logica che altrimenti richiederebbe più round-trip
-- al database dal DAO. Sono semplici, idempotenti e non producono effetti
-- collaterali a cascata multipla.
-- =============================================================================

-- Aggiorna data_modifica su programmi_allenamento dopo ogni UPDATE
CREATE TRIGGER IF NOT EXISTS trg_programma_modifica
AFTER UPDATE ON programmi_allenamento
FOR EACH ROW
WHEN NEW.data_modifica IS OLD.data_modifica   -- evita ricorsione se il campo è già aggiornato
BEGIN
    UPDATE programmi_allenamento
    SET    data_modifica = datetime('now')
    WHERE  id = NEW.id;
END;

-- Aggiorna data_modifica su piani_nutrizionali dopo ogni UPDATE
CREATE TRIGGER IF NOT EXISTS trg_piano_modifica
AFTER UPDATE ON piani_nutrizionali
FOR EACH ROW
WHEN NEW.data_modifica IS OLD.data_modifica
BEGIN
    UPDATE piani_nutrizionali
    SET    data_modifica = datetime('now')
    WHERE  id = NEW.id;
END;

-- Calcola automaticamente il BMI all'INSERT in progressi
-- Formula: BMI = peso_kg / (altezza_m)²
-- Il trigger si attiva solo se peso_kg è valorizzato E altezza_cm è presente
-- nel profilo del cliente (evita divisione per zero e calcoli su NULL).
CREATE TRIGGER IF NOT EXISTS trg_calcola_bmi
AFTER INSERT ON progressi
FOR EACH ROW
WHEN NEW.peso_kg IS NOT NULL
  AND NEW.bmi IS NULL
  AND (SELECT altezza_cm FROM profili_cliente WHERE id_utente = NEW.id_utente) IS NOT NULL
  AND (SELECT altezza_cm FROM profili_cliente WHERE id_utente = NEW.id_utente) > 0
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

-- Resetta il contatore tentativi_login e bloccato_fino dopo un login riuscito
-- (il DAO aggiorna ultimo_accesso; questo trigger aggancia quell'UPDATE)
CREATE TRIGGER IF NOT EXISTS trg_reset_lock_su_login
AFTER UPDATE OF ultimo_accesso ON utenti
FOR EACH ROW
WHEN NEW.ultimo_accesso IS NOT NULL
BEGIN
    UPDATE utenti
    SET    tentativi_login = 0,
           bloccato_fino   = NULL
    WHERE  id = NEW.id;
END;


-- =============================================================================
-- END OF SCHEMA  —  P-FORCE v2.0
--
-- Note per il DAO (DatabaseManager):
--  1. Eseguire i PRAGMA nella sezione 0 a ogni apertura di connessione.
--  2. Tutte le query devono usare sqlite3_prepare_v2 + sqlite3_bind_*
--     (mai concatenazione di stringhe → prevenzione SQL Injection).
--  3. Ogni operazione che coinvolge più tabelle deve essere wrappata in
--     BEGIN / COMMIT; in caso di errore chiamare ROLLBACK.
--  4. Le FK RESTRICT impongono che il Controller verifichi le dipendenze
--     prima di tentare la DELETE (mostrare messaggio UI appropriato).
--  5. Il BMI viene calcolato automaticamente dal trigger; il DAO non deve
--     inserire il valore bmi nella INSERT di progressi.
-- =============================================================================
