-- =============================================================================
--  P-FORCE  |  Digital Gym Platform  |  Database Schema  v1.0
--  Tecnologia  : SQLite 3
--  Architettura: MVC — Layer DAO (database/)
--  Standard    : 3NF  |  RBAC tri-livello
--  Data        : 2024/2025
-- =============================================================================

PRAGMA foreign_keys = ON;
PRAGMA journal_mode  = WAL;
PRAGMA synchronous   = NORMAL;

-- -----------------------------------------------------------------------------
-- SEZIONE 0  –  PULIZIA (drop in ordine inverso per rispettare le FK)
-- -----------------------------------------------------------------------------
DROP TABLE IF EXISTS feedback;
DROP TABLE IF EXISTS sessione_esercizi;
DROP TABLE IF EXISTS sessioni;
DROP TABLE IF EXISTS assegnazioni_piani;
DROP TABLE IF EXISTS assegnazioni_programmi;
DROP TABLE IF EXISTS consiglio_giornaliero;
DROP TABLE IF EXISTS pasto_alimenti;
DROP TABLE IF EXISTS alimenti;
DROP TABLE IF EXISTS pasti;
DROP TABLE IF EXISTS piani_nutrizionali;
DROP TABLE IF EXISTS programma_esercizi;
DROP TABLE IF EXISTS esercizi;
DROP TABLE IF EXISTS programmi_allenamento;
DROP TABLE IF EXISTS progressi;
DROP TABLE IF EXISTS profili_cliente;
DROP TABLE IF EXISTS utenti;
DROP TABLE IF EXISTS muscoli;
DROP TABLE IF EXISTS obiettivi;
DROP TABLE IF EXISTS categorie_esercizi;

-- =============================================================================
-- SEZIONE 1  –  LOOKUP / DOMINIO
-- Motivazione: separare i valori di dominio in tabelle proprie evita
-- CHECK constraint ridondanti e consente estensioni senza migrazioni.
-- =============================================================================

-- Obiettivi fitness (Dimagrimento, Massa Muscolare, Resistenza, …)
CREATE TABLE obiettivi (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    nome        TEXT    NOT NULL UNIQUE,            -- etichetta leggibile
    descrizione TEXT
);

-- Gruppi muscolari (Pettorali, Dorsali, Quadricipiti, …)
CREATE TABLE muscoli (
    id   INTEGER PRIMARY KEY AUTOINCREMENT,
    nome TEXT    NOT NULL UNIQUE
);

-- Categorie esercizio (Forza, Cardio, Mobilità, HIIT, …)
CREATE TABLE categorie_esercizi (
    id   INTEGER PRIMARY KEY AUTOINCREMENT,
    nome TEXT    NOT NULL UNIQUE
);

-- =============================================================================
-- SEZIONE 2  –  UTENTI  (entità centrale, pattern Single-Table Inheritance)
-- Motivazione: un'unica tabella "utenti" con colonna "ruolo" permette
-- autenticazione unificata; i dati specifici per ruolo sono in tabelle
-- satellite (profili_cliente) o dedotti dall'FK sul contenuto creato.
-- =============================================================================

CREATE TABLE utenti (
    id                INTEGER PRIMARY KEY AUTOINCREMENT,
    nome              TEXT    NOT NULL,
    cognome           TEXT    NOT NULL,
    email             TEXT    NOT NULL UNIQUE,
    password_hash     TEXT    NOT NULL,              -- bcrypt / SHA-256 salted
    ruolo             TEXT    NOT NULL
                          CHECK (ruolo IN ('cliente','trainer','nutrizionista')),
    attivo            INTEGER NOT NULL DEFAULT 1     -- 0 = account disabilitato
                          CHECK (attivo IN (0,1)),
    data_registrazione TEXT   NOT NULL
                          DEFAULT (datetime('now')),
    ultimo_accesso    TEXT                           -- aggiornato ad ogni login
);

-- Indice su email: ricerca frequente durante autenticazione
CREATE UNIQUE INDEX idx_utenti_email ON utenti(email);
-- Indice su ruolo: query di listing per pannello amministrativo
CREATE INDEX idx_utenti_ruolo ON utenti(ruolo);

-- =============================================================================
-- SEZIONE 3  –  PROFILO CLIENTE  (estensione 1:1 per dati specifici)
-- Motivazione: separare i dati biometrici del cliente dalla tabella utenti
-- rispetta la 3NF (attributi non transitivamente dipendenti da ruolo)
-- e facilita la privacy: si può cancellare il profilo senza toccare l'account.
-- =============================================================================

CREATE TABLE profili_cliente (
    id_utente       INTEGER PRIMARY KEY
                        REFERENCES utenti(id) ON DELETE CASCADE,
    data_nascita    TEXT,                            -- ISO 8601: YYYY-MM-DD
    sesso           TEXT    CHECK (sesso IN ('M','F','altro')),
    altezza_cm      REAL    CHECK (altezza_cm > 0),
    peso_kg_iniziale REAL   CHECK (peso_kg_iniziale > 0),
    id_obiettivo    INTEGER REFERENCES obiettivi(id) ON DELETE SET NULL,
    note_mediche    TEXT,
    data_creazione  TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- =============================================================================
-- SEZIONE 4  –  PROGRESSI  (serie temporale per il cliente)
-- Motivazione: modellata come tabella separata (non colonna in profili_cliente)
-- per supportare misurazioni ripetute nel tempo → storico e grafici.
-- =============================================================================

CREATE TABLE progressi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_utente       INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    data_misura     TEXT    NOT NULL DEFAULT (date('now')),
    peso_kg         REAL    CHECK (peso_kg > 0),
    bmi             REAL    CHECK (bmi > 0),
    massa_grassa_pct REAL   CHECK (massa_grassa_pct BETWEEN 0 AND 100),
    massa_magra_kg  REAL    CHECK (massa_magra_kg > 0),
    note            TEXT
);

CREATE INDEX idx_progressi_utente_data ON progressi(id_utente, data_misura DESC);

-- =============================================================================
-- SEZIONE 5  –  PROGRAMMI DI ALLENAMENTO
-- =============================================================================

CREATE TABLE programmi_allenamento (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    titolo          TEXT    NOT NULL,
    descrizione     TEXT,
    id_obiettivo    INTEGER REFERENCES obiettivi(id) ON DELETE SET NULL,
    livello         TEXT    NOT NULL
                        CHECK (livello IN ('principiante','intermedio','avanzato')),
    durata_settimane INTEGER CHECK (durata_settimane > 0),
    sessioni_settimana INTEGER CHECK (sessioni_settimana > 0),
    id_trainer      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE RESTRICT,
    pubblico        INTEGER NOT NULL DEFAULT 0        -- 0=privato, 1=catalogo pubblico
                        CHECK (pubblico IN (0,1)),
    data_creazione  TEXT    NOT NULL DEFAULT (datetime('now')),
    data_modifica   TEXT
);

CREATE INDEX idx_programmi_trainer    ON programmi_allenamento(id_trainer);
CREATE INDEX idx_programmi_obiettivo  ON programmi_allenamento(id_obiettivo);

-- =============================================================================
-- SEZIONE 6  –  ESERCIZI  (libreria globale)
-- =============================================================================

CREATE TABLE esercizi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    nome            TEXT    NOT NULL UNIQUE,
    descrizione     TEXT,
    id_categoria    INTEGER REFERENCES categorie_esercizi(id) ON DELETE SET NULL,
    video_link      TEXT,
    immagine_url    TEXT,
    id_creatore     INTEGER REFERENCES utenti(id) ON DELETE SET NULL,
    data_creazione  TEXT    NOT NULL DEFAULT (datetime('now'))
);

-- Tabella ponte N:M  esercizi ↔ muscoli  (un esercizio lavora più muscoli)
CREATE TABLE esercizio_muscoli (
    id_esercizio    INTEGER NOT NULL REFERENCES esercizi(id) ON DELETE CASCADE,
    id_muscolo      INTEGER NOT NULL REFERENCES muscoli(id)  ON DELETE CASCADE,
    tipo            TEXT    NOT NULL DEFAULT 'primario'
                        CHECK (tipo IN ('primario','secondario')),
    PRIMARY KEY (id_esercizio, id_muscolo)
);

-- =============================================================================
-- SEZIONE 7  –  PROGRAMMA ↔ ESERCIZI  (composizione del programma)
-- Motivazione: relazione N:M con attributi propri (serie, rip, ordine)
-- → tabella associativa con dati aggiuntivi, normalizzata in 3NF.
-- =============================================================================

CREATE TABLE programma_esercizi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_programma    INTEGER NOT NULL
                        REFERENCES programmi_allenamento(id) ON DELETE CASCADE,
    id_esercizio    INTEGER NOT NULL
                        REFERENCES esercizi(id) ON DELETE RESTRICT,
    settimana       INTEGER NOT NULL DEFAULT 1 CHECK (settimana > 0),
    giorno          INTEGER NOT NULL CHECK (giorno BETWEEN 1 AND 7),
    ordine          INTEGER NOT NULL DEFAULT 1 CHECK (ordine > 0),
    serie           INTEGER NOT NULL CHECK (serie > 0),
    ripetizioni     INTEGER,                          -- NULL = AMRAP / a tempo
    durata_sec      INTEGER,                          -- NULL se a rip
    peso_kg         REAL,                             -- suggerimento, facoltativo
    riposo_sec      INTEGER DEFAULT 60,
    note            TEXT,
    UNIQUE (id_programma, settimana, giorno, ordine)
);

CREATE INDEX idx_pe_programma ON programma_esercizi(id_programma);

-- =============================================================================
-- SEZIONE 8  –  ASSEGNAZIONE PROGRAMMI  (Trainer → Cliente)
-- Motivazione: relazione ternaria Trainer–Programma–Cliente con stato e date.
-- =============================================================================

CREATE TABLE assegnazioni_programmi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_programma    INTEGER NOT NULL
                        REFERENCES programmi_allenamento(id) ON DELETE CASCADE,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_trainer      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE RESTRICT,
    data_inizio     TEXT    NOT NULL DEFAULT (date('now')),
    data_fine       TEXT,
    stato           TEXT    NOT NULL DEFAULT 'attivo'
                        CHECK (stato IN ('attivo','completato','sospeso','annullato')),
    note            TEXT,
    UNIQUE (id_programma, id_cliente, data_inizio)
);

CREATE INDEX idx_ap_cliente ON assegnazioni_programmi(id_cliente);
CREATE INDEX idx_ap_trainer ON assegnazioni_programmi(id_trainer);

-- =============================================================================
-- SEZIONE 9  –  SESSIONI DI ALLENAMENTO  (storico esecuzioni)
-- =============================================================================

CREATE TABLE sessioni (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_assegnazione INTEGER
                        REFERENCES assegnazioni_programmi(id) ON DELETE SET NULL,
    data_inizio     TEXT    NOT NULL DEFAULT (datetime('now')),
    data_fine       TEXT,
    durata_sec      INTEGER CHECK (durata_sec >= 0),
    calorie_stimate REAL    CHECK (calorie_stimate >= 0),
    stato           TEXT    NOT NULL DEFAULT 'in_corso'
                        CHECK (stato IN ('in_corso','completata','interrotta')),
    note_cliente    TEXT
);

CREATE INDEX idx_sessioni_cliente ON sessioni(id_cliente, data_inizio DESC);

-- Dettaglio esercizi eseguiti nella sessione (snapshot dei valori reali)
CREATE TABLE sessione_esercizi (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_sessione     INTEGER NOT NULL
                        REFERENCES sessioni(id) ON DELETE CASCADE,
    id_esercizio    INTEGER NOT NULL
                        REFERENCES esercizi(id) ON DELETE RESTRICT,
    ordine          INTEGER NOT NULL DEFAULT 1,
    serie_eseguite  INTEGER NOT NULL DEFAULT 0,
    ripetizioni_eff TEXT,                             -- es. "10,9,8" JSON-like
    peso_kg_eff     REAL,
    durata_eff_sec  INTEGER,
    completato      INTEGER NOT NULL DEFAULT 0
                        CHECK (completato IN (0,1))
);

CREATE INDEX idx_se_sessione ON sessione_esercizi(id_sessione);

-- =============================================================================
-- SEZIONE 10  –  PIANI NUTRIZIONALI
-- Struttura gerarchica: Piano → Pasti → Alimenti
-- Motivazione: normalizzazione 3NF; gli alimenti sono una libreria riusabile.
-- =============================================================================

CREATE TABLE alimenti (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    nome            TEXT    NOT NULL UNIQUE,
    kcal_per_100g   REAL    NOT NULL CHECK (kcal_per_100g >= 0),
    proteine_g      REAL    CHECK (proteine_g >= 0),
    carboidrati_g   REAL    CHECK (carboidrati_g >= 0),
    grassi_g        REAL    CHECK (grassi_g >= 0),
    fibre_g         REAL    CHECK (fibre_g >= 0),
    fonte           TEXT                              -- USDA / manuale / etc.
);

CREATE TABLE piani_nutrizionali (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    titolo          TEXT    NOT NULL,
    descrizione     TEXT,
    kcal_giornaliere REAL   CHECK (kcal_giornaliere > 0),
    id_nutrizionista INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE RESTRICT,
    pubblico        INTEGER NOT NULL DEFAULT 0
                        CHECK (pubblico IN (0,1)),
    data_creazione  TEXT    NOT NULL DEFAULT (datetime('now')),
    data_modifica   TEXT
);

CREATE INDEX idx_pn_nutrizionista ON piani_nutrizionali(id_nutrizionista);

-- I pasti di un piano (Colazione, Pranzo, Cena, Spuntino 1, …)
CREATE TABLE pasti (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_piano        INTEGER NOT NULL
                        REFERENCES piani_nutrizionali(id) ON DELETE CASCADE,
    nome            TEXT    NOT NULL,                -- "Colazione", "Pranzo" …
    ordine          INTEGER NOT NULL DEFAULT 1,
    orario_suggerito TEXT,                           -- HH:MM
    UNIQUE (id_piano, ordine)
);

-- Composizione pasto → alimento con grammatura
CREATE TABLE pasto_alimenti (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_pasto        INTEGER NOT NULL
                        REFERENCES pasti(id) ON DELETE CASCADE,
    id_alimento     INTEGER NOT NULL
                        REFERENCES alimenti(id) ON DELETE RESTRICT,
    quantita_g      REAL    NOT NULL CHECK (quantita_g > 0),
    note            TEXT
);

CREATE INDEX idx_pa_pasto ON pasto_alimenti(id_pasto);

-- =============================================================================
-- SEZIONE 11  –  CONSIGLI GIORNALIERI  (Nutrizionista → Cliente)
-- =============================================================================

CREATE TABLE consiglio_giornaliero (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_nutrizionista INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    data_consiglio  TEXT    NOT NULL DEFAULT (date('now')),
    testo           TEXT    NOT NULL,
    categoria       TEXT    CHECK (categoria IN ('idratazione','integrazione',
                             'timing','abitudini','altro')),
    letto           INTEGER NOT NULL DEFAULT 0
                        CHECK (letto IN (0,1))
);

CREATE INDEX idx_cg_cliente ON consiglio_giornaliero(id_cliente, data_consiglio DESC);

-- =============================================================================
-- SEZIONE 12  –  ASSEGNAZIONE PIANI NUTRIZIONALI
-- =============================================================================

CREATE TABLE assegnazioni_piani (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_piano        INTEGER NOT NULL
                        REFERENCES piani_nutrizionali(id) ON DELETE CASCADE,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_nutrizionista INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE RESTRICT,
    data_inizio     TEXT    NOT NULL DEFAULT (date('now')),
    data_fine       TEXT,
    stato           TEXT    NOT NULL DEFAULT 'attivo'
                        CHECK (stato IN ('attivo','completato','sospeso','annullato')),
    UNIQUE (id_piano, id_cliente, data_inizio)
);

CREATE INDEX idx_assp_cliente ON assegnazioni_piani(id_cliente);

-- =============================================================================
-- SEZIONE 13  –  FEEDBACK
-- Motivazione: separato per tipo (programma / piano) tramite nullable FK;
-- un CHECK garantisce che esattamente uno sia valorizzato.
-- =============================================================================

CREATE TABLE feedback (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    id_cliente      INTEGER NOT NULL
                        REFERENCES utenti(id) ON DELETE CASCADE,
    id_programma    INTEGER
                        REFERENCES programmi_allenamento(id) ON DELETE CASCADE,
    id_piano        INTEGER
                        REFERENCES piani_nutrizionali(id)    ON DELETE CASCADE,
    voto            INTEGER NOT NULL CHECK (voto BETWEEN 1 AND 5),
    commento        TEXT,
    data_feedback   TEXT    NOT NULL DEFAULT (datetime('now')),
    -- Vincolo: esattamente un target valorizzato
    CHECK (
        (id_programma IS NOT NULL AND id_piano IS NULL) OR
        (id_programma IS NULL     AND id_piano IS NOT NULL)
    ),
    -- Un cliente può lasciare un solo feedback per oggetto
    UNIQUE (id_cliente, id_programma),
    UNIQUE (id_cliente, id_piano)
);

CREATE INDEX idx_feedback_programma ON feedback(id_programma);
CREATE INDEX idx_feedback_piano      ON feedback(id_piano);

-- =============================================================================
-- SEZIONE 14  –  DATI INIZIALI (seed)
-- =============================================================================

-- Obiettivi fitness
INSERT INTO obiettivi (nome, descrizione) VALUES
    ('Dimagrimento',      'Riduzione del peso corporeo e della massa grassa'),
    ('Massa Muscolare',   'Ipertrofia e incremento della forza massimale'),
    ('Resistenza',        'Miglioramento della capacità aerobica e della stamina'),
    ('Mobilità',          'Flessibilità, mobilità articolare e prevenzione infortuni'),
    ('Mantenimento',      'Preservazione della composizione corporea attuale'),
    ('Riabilitazione',    'Recupero post-infortunio con esercizi mirati');

-- Gruppi muscolari principali
INSERT INTO muscoli (nome) VALUES
    ('Pettorali'), ('Dorsali'), ('Spalle'), ('Bicipiti'), ('Tricipiti'),
    ('Quadricipiti'), ('Femorali'), ('Glutei'), ('Polpacci'), ('Addominali'),
    ('Lombari'), ('Avambracci'), ('Trapezio');

-- Categorie esercizi
INSERT INTO categorie_esercizi (nome) VALUES
    ('Forza'), ('Cardio'), ('HIIT'), ('Mobilità / Stretching'),
    ('Calisthenics'), ('Funzionale'), ('Isometria');

-- =============================================================================
-- SEZIONE 15  –  VISTE UTILI  (Query Layer  /  DAO)
-- =============================================================================

-- Vista: profilo completo cliente
CREATE VIEW v_profilo_cliente AS
SELECT
    u.id,
    u.nome || ' ' || u.cognome      AS nome_completo,
    u.email,
    u.data_registrazione,
    pc.data_nascita,
    pc.sesso,
    pc.altezza_cm,
    pc.peso_kg_iniziale,
    o.nome                           AS obiettivo
FROM utenti u
JOIN profili_cliente pc ON pc.id_utente = u.id
LEFT JOIN obiettivi  o  ON o.id = pc.id_obiettivo
WHERE u.ruolo = 'cliente';

-- Vista: ultima misurazione per cliente
CREATE VIEW v_ultimo_progresso AS
SELECT p.*
FROM progressi p
WHERE p.id = (
    SELECT id FROM progressi p2
    WHERE p2.id_utente = p.id_utente
    ORDER BY data_misura DESC
    LIMIT 1
);

-- Vista: sessioni con statistiche
CREATE VIEW v_sessioni_riepilogo AS
SELECT
    s.id,
    u.nome || ' ' || u.cognome  AS cliente,
    pa.titolo                   AS programma,
    s.data_inizio,
    s.durata_sec,
    s.calorie_stimate,
    s.stato,
    COUNT(se.id)                AS esercizi_totali,
    SUM(se.completato)          AS esercizi_completati
FROM sessioni s
JOIN utenti u ON u.id = s.id_cliente
LEFT JOIN assegnazioni_programmi ap ON ap.id = s.id_assegnazione
LEFT JOIN programmi_allenamento  pa ON pa.id = ap.id_programma
LEFT JOIN sessione_esercizi      se ON se.id_sessione = s.id
GROUP BY s.id;

-- Vista: aderenza settimanale per cliente (sessioni completate last 7gg)
CREATE VIEW v_aderenza_settimanale AS
SELECT
    id_cliente,
    COUNT(*)    AS sessioni_completate_7gg,
    SUM(durata_sec) / 60.0 AS minuti_totali_7gg
FROM sessioni
WHERE stato = 'completata'
  AND data_inizio >= datetime('now', '-7 days')
GROUP BY id_cliente;

-- Vista: rating medio per programma
CREATE VIEW v_rating_programmi AS
SELECT
    p.id,
    p.titolo,
    u.nome || ' ' || u.cognome AS trainer,
    COUNT(f.id)                AS num_feedback,
    ROUND(AVG(f.voto), 2)      AS voto_medio
FROM programmi_allenamento p
JOIN utenti u   ON u.id = p.id_trainer
LEFT JOIN feedback f ON f.id_programma = p.id
GROUP BY p.id;

-- =============================================================================
-- SEZIONE 16  –  TRIGGER
-- =============================================================================

-- Aggiorna data_modifica su programma al momento dell'UPDATE
CREATE TRIGGER trg_programma_modifica
AFTER UPDATE ON programmi_allenamento
FOR EACH ROW
BEGIN
    UPDATE programmi_allenamento
    SET    data_modifica = datetime('now')
    WHERE  id = NEW.id;
END;

-- Aggiorna data_modifica su piano nutrizionale
CREATE TRIGGER trg_piano_modifica
AFTER UPDATE ON piani_nutrizionali
FOR EACH ROW
BEGIN
    UPDATE piani_nutrizionali
    SET    data_modifica = datetime('now')
    WHERE  id = NEW.id;
END;

-- Aggiorna ultimo_accesso su utente
CREATE TRIGGER trg_utente_accesso
AFTER UPDATE OF ultimo_accesso ON utenti
FOR EACH ROW
WHEN NEW.ultimo_accesso IS NOT NULL
BEGIN
    SELECT 1; -- hook per il DAO; la colonna è già aggiornata dall'UPDATE
END;

-- Calcola automaticamente BMI all'inserimento di un progresso
CREATE TRIGGER trg_calcola_bmi
AFTER INSERT ON progressi
FOR EACH ROW
WHEN NEW.peso_kg IS NOT NULL AND (
    SELECT altezza_cm FROM profili_cliente WHERE id_utente = NEW.id_utente
) IS NOT NULL
BEGIN
    UPDATE progressi
    SET bmi = ROUND(
        NEW.peso_kg / (
            (SELECT altezza_cm / 100.0 FROM profili_cliente WHERE id_utente = NEW.id_utente) *
            (SELECT altezza_cm / 100.0 FROM profili_cliente WHERE id_utente = NEW.id_utente)
        ), 2)
    WHERE id = NEW.id;
END;

-- =============================================================================
-- END OF SCHEMA  –  P-FORCE v1.0
-- =============================================================================
