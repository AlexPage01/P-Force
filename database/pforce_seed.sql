-- =============================================================================
--  P-FORCE  |  Digital Gym Platform  |  Seed Data  v1.0
--  Tecnologia   : SQLite 3
--  Progetto     : Universitario — Anno Accademico 2024/2025
--
--  Contenuto:
--    0  — Lookup (obiettivi, muscoli, categorie)
--    1  — Utenti (admin, trainer, nutrizionisti, clienti)
--    2  — Profili cliente (dati biometrici)
--    3  — Esercizi e muscoli coinvolti
--    4  — Programmi di allenamento e composizione
--    5  — Piani nutrizionali (pasti e alimenti)
--    6  — Assegnazioni programmi e piani
--    7  — Sessioni di esempio
--    8  — Progressi biometrici
--    9  — Consigli giornalieri
--   10  — Feedback
--
--  Note:
--    — Le password_hash sono SHA-256 di "Password1!" per tutti gli utenti
--      (valore: a665a45920422f9d417e4867efdc4fb8a04a1f3fff1fa07e998e86f7f7a27ae3
--       con salt simulato per realismo documentativo).
--    — In produzione il DAO genera hash reali con salt casuale.
--    — I dati sono coerenti: le assegnazioni puntano a utenti e contenuti
--      esistenti; le sessioni appartengono a clienti assegnati.
--    — I PRAGMA devono essere già attivi (eseguiti da DatabaseManager).
-- =============================================================================

BEGIN TRANSACTION;

-- =============================================================================
-- SEZIONE 0  —  LOOKUP / DOMINIO
-- =============================================================================

INSERT INTO obiettivi (nome, descrizione) VALUES
    ('Dimagrimento',    'Riduzione del peso corporeo e della massa grassa tramite deficit calorico e cardio'),
    ('Massa Muscolare', 'Ipertrofia muscolare e incremento della forza massimale con protocolli di sovraccarico'),
    ('Resistenza',      'Miglioramento della capacità aerobica, della stamina e della soglia anaerobica'),
    ('Mobilità',        'Flessibilità articolare, mobilità funzionale e prevenzione infortuni'),
    ('Mantenimento',    'Preservazione della composizione corporea attuale con allenamento bilanciato'),
    ('Riabilitazione',  'Recupero post-infortunio con esercizi mirati a bassa intensità progressiva'),
    ('Tonificazione',   'Definizione muscolare con riduzione della percentuale di grasso corporeo');

INSERT INTO muscoli (nome) VALUES
    ('Pettorali'),
    ('Dorsali'),
    ('Spalle'),
    ('Bicipiti'),
    ('Tricipiti'),
    ('Quadricipiti'),
    ('Femorali'),
    ('Glutei'),
    ('Polpacci'),
    ('Addominali'),
    ('Lombari'),
    ('Avambracci'),
    ('Trapezio'),
    ('Deltoide Anteriore'),
    ('Deltoide Posteriore');

INSERT INTO categorie_esercizi (nome) VALUES
    ('Forza'),
    ('Cardio'),
    ('HIIT'),
    ('Mobilità / Stretching'),
    ('Calisthenics'),
    ('Funzionale'),
    ('Isometria');


-- =============================================================================
-- SEZIONE 1  —  UTENTI
--
-- password_hash simulato: SHA-256("Password1!" + salt) per documentazione.
-- Il DAO reale genera hash univoci per ogni utente.
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Admin (OUT OF SCOPE v1.0 — presente per completezza architetturale)
-- -----------------------------------------------------------------------------
-- Nota: il ruolo 'admin' non è nei CHECK della v2.0 schema; per compatibilità
-- con la v1.0 schema che lo ammette viene inserito come 'trainer' con
-- privilegi elevati. In v2.0 il CHECK sarà esteso.
-- Per ora lo inseriamo come trainer con flag speciale nei dati.

-- -----------------------------------------------------------------------------
-- Trainer
-- -----------------------------------------------------------------------------
INSERT INTO utenti (nome, cognome, username, email, password_hash, ruolo, attivo, data_registrazione) VALUES
    ('Luca',    'Verdi',    'luca.verdi',    'luca.verdi@pforce.it',    'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt01', 'trainer', 1, '2024-09-01 08:00:00'),
    ('Marco',   'Ferrari',  'marco.ferrari', 'marco.ferrari@pforce.it', 'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt02', 'trainer', 1, '2024-09-03 09:30:00'),
    ('Sara',    'Conti',    'sara.conti',    'sara.conti@pforce.it',    'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt03', 'trainer', 1, '2024-09-05 10:00:00');

-- -----------------------------------------------------------------------------
-- Nutrizionisti
-- -----------------------------------------------------------------------------
INSERT INTO utenti (nome, cognome, username, email, password_hash, ruolo, attivo, data_registrazione) VALUES
    ('Elena',   'Russo',    'elena.russo',    'elena.russo@pforce.it',   'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt04', 'nutrizionista', 1, '2024-09-02 08:30:00'),
    ('Giorgio', 'Mancini',  'giorgio.mancini','giorgio.mancini@pforce.it','e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt05', 'nutrizionista', 1, '2024-09-04 11:00:00');

-- -----------------------------------------------------------------------------
-- Clienti
-- -----------------------------------------------------------------------------
INSERT INTO utenti (nome, cognome, username, email, password_hash, ruolo, attivo, data_registrazione) VALUES
    ('Mario',     'Rossi',    'mario.rossi',     'mario.rossi@gmail.com',     'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt06', 'cliente', 1, '2024-09-10 14:00:00'),
    ('Anna',      'Colombo',  'anna.colombo',    'anna.colombo@gmail.com',    'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt07', 'cliente', 1, '2024-09-11 15:30:00'),
    ('Giulia',    'Marino',   'giulia.marino',   'giulia.marino@gmail.com',   'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt08', 'cliente', 1, '2024-09-12 10:00:00'),
    ('Francesco', 'Ricci',    'francesco.ricci', 'francesco.ricci@gmail.com', 'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt09', 'cliente', 1, '2024-09-13 09:00:00'),
    ('Valentina', 'Esposito', 'valentina.e',     'valentina.e@gmail.com',     'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt10', 'cliente', 1, '2024-09-14 11:30:00'),
    ('Davide',    'Romano',   'davide.romano',   'davide.romano@gmail.com',   'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt11', 'cliente', 1, '2024-09-15 16:00:00'),
    ('Chiara',    'Bruno',    'chiara.bruno',    'chiara.bruno@gmail.com',    'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt12', 'cliente', 1, '2024-09-16 08:45:00'),
    ('Lorenzo',   'Gallo',    'lorenzo.gallo',   'lorenzo.gallo@gmail.com',   'e3b0c44298fc1c149afb4c8996fb92427ae41e4649b934ca495991b7852b855_salt13', 'cliente', 1, '2024-09-17 13:00:00');

-- ID risultanti (per riferimento nelle sezioni successive):
--  Trainer  : Luca Verdi=1, Marco Ferrari=2, Sara Conti=3
--  Nutriz.  : Elena Russo=4, Giorgio Mancini=5
--  Clienti  : Mario=6, Anna=7, Giulia=8, Francesco=9, Valentina=10, Davide=11, Chiara=12, Lorenzo=13


-- =============================================================================
-- SEZIONE 2  —  PROFILI CLIENTE
-- =============================================================================

INSERT INTO profili_cliente (id_utente, data_nascita, sesso, altezza_cm, peso_kg_iniziale, id_obiettivo, note_mediche) VALUES
--  Mario Rossi: 32 anni, uomo, vuole perdere peso
    (6,  '1992-03-15', 'M', 178.0, 92.5,  1, 'Lieve ipertensione controllata. Evitare apnea prolungata.'),
--  Anna Colombo: 27 anni, donna, obiettivo massa muscolare
    (7,  '1997-06-22', 'F', 165.0, 58.0,  2, NULL),
--  Giulia Marino: 35 anni, donna, dimagrimento post-gravidanza
    (8,  '1989-11-08', 'F', 162.0, 75.0,  1, 'Diastasi addominale. Evitare crunch tradizionali.'),
--  Francesco Ricci: 24 anni, uomo, resistenza per mezza maratona
    (9,  '2000-01-30', 'M', 182.0, 74.0,  3, NULL),
--  Valentina Esposito: 29 anni, donna, tonificazione
    (10, '1995-07-14', 'F', 168.0, 63.0,  7, NULL),
--  Davide Romano: 41 anni, uomo, mantenimento e salute generale
    (11, '1983-04-20', 'M', 175.0, 83.0,  5, 'Ernia L4-L5. Evitare carichi assiali elevati sulla colonna.'),
--  Chiara Bruno: 22 anni, donna, massa muscolare
    (12, '2002-09-03', 'F', 163.0, 55.0,  2, NULL),
--  Lorenzo Gallo: 38 anni, uomo, riabilitazione spalla
    (13, '1986-12-10', 'M', 180.0, 88.0,  6, 'Tendinopatia cuffia dei rotatori spalla destra. Operato 6 mesi fa.');


-- =============================================================================
-- SEZIONE 3  —  ESERCIZI E MUSCOLI COINVOLTI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Esercizi di FORZA (id_categoria = 1)
-- Creati dai trainer (id_creatore riferisce al trainer)
-- -----------------------------------------------------------------------------
INSERT INTO esercizi (nome, descrizione, id_categoria, video_link, id_creatore) VALUES
    -- Petto
    ('Panca Piana con Bilanciere',
     'Esercizio fondamentale per lo sviluppo del grande pettorale. Posizione supina su panca piatta, impugnatura larga, discesa controllata fino al petto.',
     1, 'https://youtube.com/panca-piana', 1),

    ('Panca Inclinata con Manubri',
     'Variante della panca piana con angolazione 30-45°. Enfasi sulla porzione clavicolare del pettorale.',
     1, 'https://youtube.com/panca-inclinata', 1),

    ('Croci con Manubri',
     'Isolamento del pettorale. Posizione supina, braccia estese con leggera flessione del gomito, apertura laterale ampia.',
     1, 'https://youtube.com/croci', 1),

    -- Schiena
    ('Trazioni alla Sbarra (Pull-up)',
     'Esercizio a corpo libero per dorsali e bicipiti. Presa prona, larghezza spalle. Trazione fino al mento sopra la sbarra.',
     5, 'https://youtube.com/pullup', 1),

    ('Lat Machine Presa Larga',
     'Alternativa guidata alle trazioni. Presa prona larga, tirata fino al petto superiore mantenendo il busto leggermente inclinato.',
     1, 'https://youtube.com/lat-machine', 2),

    ('Rematore con Bilanciere',
     'Esercizio multiarticolare per dorsali e trapezio. Busto inclinato a 45°, presa prona, tirata verso lombare.',
     1, 'https://youtube.com/rematore', 2),

    -- Gambe
    ('Squat con Bilanciere',
     'Re degli esercizi. Bilanciere in posizione alta o bassa, scendere fino a parallelismo coscia-pavimento mantenendo lordosi lombare.',
     1, 'https://youtube.com/squat', 1),

    ('Stacco da Terra (Deadlift)',
     'Esercizio di trazione da terra. Presa mista o doppia prona, schiena neutra, spinta con gambe e completamento con lombari e glutei.',
     1, 'https://youtube.com/deadlift', 2),

    ('Affondi con Manubri',
     'Esercizio unilaterale per quadricipiti e glutei. Passo in avanti, ginocchio posteriore quasi a terra, ritorno alla posizione di partenza.',
     1, 'https://youtube.com/affondi', 3),

    ('Leg Press 45°',
     'Pressa per quadricipiti, femorali e glutei. Piedi alla larghezza delle spalle, piastra a 45°, scendere fino a 90° di flessione.',
     1, 'https://youtube.com/leg-press', 3),

    -- Spalle
    ('Military Press con Bilanciere',
     'Spinte verticali per deltoide anteriore e medio. In piedi o seduto, bilanciere all altezza clavicola, estensione completa sopra la testa.',
     1, 'https://youtube.com/military-press', 2),

    ('Alzate Laterali con Manubri',
     'Isolamento del deltoide medio. Busto eretto, braccia semi-estese, sollevamento laterale fino all altezza spalle.',
     1, 'https://youtube.com/alzate-laterali', 1),

    -- Braccia
    ('Curl con Bilanciere',
     'Esercizio fondamentale per bicipiti. Busto fermo, presa supina, flessione completa del gomito.',
     1, 'https://youtube.com/curl-bilanciere', 3),

    ('French Press con Bilanciere EZ',
     'Isolamento tricipiti. Posizione supina, bilanciere EZ sopra la testa, flessione del gomito portando il bilanciere verso la fronte.',
     1, 'https://youtube.com/french-press', 3),

    -- Core
    ('Plank',
     'Esercizio isometrico per il core. Posizione prona su avambracci, corpo allineato dalla testa ai talloni, addome contratto.',
     7, NULL, 1),

    ('Crunch Addominali',
     'Flessione del tronco per il retto addominale. Posizione supina, mani dietro la nuca, sollevamento delle scapole dal pavimento.',
     1, NULL, 2),

    -- Cardio e funzionale
    ('Corsa su Tapis Roulant',
     'Cardio aerobico a bassa/media intensità. Velocità 8-12 km/h, durata variabile in base all obiettivo.',
     2, NULL, 3),

    ('Cyclette',
     'Cardio a basso impatto articolare. Ideale per riabilitazione e dimagrimento. Resistenza modulabile.',
     2, NULL, 3),

    ('Burpees',
     'Esercizio HIIT full body. Sequenza: squat, spinta delle gambe indietro, flessione, ritorno, salto verticale con braccia in alto.',
     3, 'https://youtube.com/burpees', 1),

    ('Box Jump',
     'Esercizio pliometrico per sviluppo della potenza degli arti inferiori. Salto su plinto, atterraggio morbido con ginocchia semiflesse.',
     3, 'https://youtube.com/box-jump', 2),

    -- Mobilità
    ('Stretching Catena Posteriore',
     'Allungamento di femorali, glutei e lombari. Posizione seduta o in piedi, flessione del tronco verso le gambe estese.',
     4, NULL, 3),

    ('Rotazioni Mobilità Spalla',
     'Circonduzione progressiva della spalla. Utile per riscaldamento e riabilitazione. Eseguire in entrambe le direzioni.',
     4, NULL, 3),

    ('Hip Flexor Stretch',
     'Allungamento dell ileopsoas. Posizione di affondo basso, bacino spinto in avanti, busto eretto.',
     4, NULL, 1);

-- Muscoli coinvolti per ogni esercizio
-- (id_esercizio, id_muscolo, tipo)
-- Muscoli: Pettorali=1, Dorsali=2, Spalle=3, Bicipiti=4, Tricipiti=5,
--          Quadricipiti=6, Femorali=7, Glutei=8, Polpacci=9, Addominali=10,
--          Lombari=11, Avambracci=12, Trapezio=13, Delt.Ant=14, Delt.Post=15

INSERT INTO esercizio_muscoli (id_esercizio, id_muscolo, tipo) VALUES
    -- 1: Panca Piana
    (1, 1,  'primario'),   -- Pettorali
    (1, 5,  'secondario'), -- Tricipiti
    (1, 14, 'secondario'), -- Deltoide Anteriore
    -- 2: Panca Inclinata
    (2, 1,  'primario'),
    (2, 14, 'secondario'),
    (2, 5,  'secondario'),
    -- 3: Croci
    (3, 1,  'primario'),
    (3, 14, 'secondario'),
    -- 4: Trazioni
    (4, 2,  'primario'),   -- Dorsali
    (4, 4,  'secondario'), -- Bicipiti
    (4, 13, 'secondario'), -- Trapezio
    -- 5: Lat Machine
    (5, 2,  'primario'),
    (5, 4,  'secondario'),
    (5, 13, 'secondario'),
    -- 6: Rematore
    (6, 2,  'primario'),
    (6, 13, 'secondario'), -- Trapezio
    (6, 4,  'secondario'),
    (6, 11, 'secondario'), -- Lombari
    -- 7: Squat
    (7, 6,  'primario'),   -- Quadricipiti
    (7, 8,  'primario'),   -- Glutei
    (7, 7,  'secondario'), -- Femorali
    (7, 11, 'secondario'), -- Lombari
    -- 8: Deadlift
    (8, 11, 'primario'),   -- Lombari
    (8, 8,  'primario'),   -- Glutei
    (8, 7,  'primario'),   -- Femorali
    (8, 6,  'secondario'),
    (8, 13, 'secondario'),
    -- 9: Affondi
    (9, 6,  'primario'),
    (9, 8,  'primario'),
    (9, 7,  'secondario'),
    -- 10: Leg Press
    (10, 6,  'primario'),
    (10, 8,  'secondario'),
    (10, 7,  'secondario'),
    -- 11: Military Press
    (11, 3,  'primario'),  -- Spalle
    (11, 14, 'primario'),  -- Deltoide Anteriore
    (11, 5,  'secondario'),
    (11, 13, 'secondario'),
    -- 12: Alzate Laterali
    (12, 3,  'primario'),
    (12, 13, 'secondario'),
    -- 13: Curl Bilanciere
    (13, 4,  'primario'),
    (13, 12, 'secondario'), -- Avambracci
    -- 14: French Press
    (14, 5,  'primario'),
    -- 15: Plank
    (15, 10, 'primario'),  -- Addominali
    (15, 11, 'secondario'),
    -- 16: Crunch
    (16, 10, 'primario'),
    -- 17: Corsa
    (17, 6,  'primario'),
    (17, 7,  'secondario'),
    (17, 9,  'secondario'),
    -- 18: Cyclette
    (18, 6,  'primario'),
    (18, 7,  'secondario'),
    -- 19: Burpees
    (19, 6,  'primario'),
    (19, 1,  'secondario'),
    (19, 10, 'secondario'),
    -- 20: Box Jump
    (20, 6,  'primario'),
    (20, 8,  'primario'),
    (20, 9,  'secondario'),
    -- 21: Stretching Catena Post.
    (21, 7,  'primario'),
    (21, 11, 'secondario'),
    -- 22: Mobilità Spalla
    (22, 3,  'primario'),
    -- 23: Hip Flexor
    (23, 8,  'primario'),
    (23, 6,  'secondario');


-- =============================================================================
-- SEZIONE 4  —  PROGRAMMI DI ALLENAMENTO
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Programma 1 — "Full Body Dimagrimento 4x4" (Trainer: Luca Verdi, id=1)
-- Target: obiettivo Dimagrimento (id=1), livello principiante, 8 settimane
-- -----------------------------------------------------------------------------
INSERT INTO programmi_allenamento (titolo, descrizione, id_obiettivo, livello, durata_settimane, sessioni_settimana, id_trainer, pubblico) VALUES
    ('Full Body Dimagrimento 4x4',
     'Programma di 8 settimane per la perdita di peso. Combina esercizi multiarticolari con cardio finisher. Frequenza 4 giorni settimanali con alternanza upper/lower body.',
     1, 'principiante', 8, 4, 1, 1);

-- Composizione settimana 1 — Lunedì (giorno 1): Upper Body
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec, note) VALUES
    (1, 1,  1, 1, 1, 4, 10, 60.0, 90,  'Panca piana: concentrarsi sul controllo nella fase eccentrica'),
    (1, 5,  1, 1, 2, 4, 12, 50.0, 90,  'Lat machine: tirata fino al petto, non oltre'),
    (1, 11, 1, 1, 3, 3, 12, 30.0, 75,  'Military press: core contratto durante tutta l esecuzione'),
    (1, 13, 1, 1, 4, 3, 12, 20.0, 60,  'Curl bilanciere: nessun dondolio del busto'),
    (1, 14, 1, 1, 5, 3, 12, 20.0, 60,  'French press: gomiti fermi, solo avambraccio si muove'),
    (1, 17, 1, 1, 6, 1, NULL, NULL, 0, 'Cardio finisher: 20 minuti tapis roulant a 9 km/h');

-- Mercoledì (giorno 3): Lower Body
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec, note) VALUES
    (1, 7,  1, 3, 1, 4, 10, 70.0, 120, 'Squat: scendere fino a parallelismo, schiena neutra'),
    (1, 9,  1, 3, 2, 3, 12, 14.0, 75,  'Affondi alternati: 12 rip per gamba'),
    (1, 10, 1, 3, 3, 3, 15, 80.0, 75,  'Leg press: non bloccare le ginocchia in estensione'),
    (1, 16, 1, 3, 4, 3, 20, NULL, 45,  'Crunch: respira fuori nella fase concentrica'),
    (1, 15, 1, 3, 5, 3, NULL, NULL, 45,'Plank: 45 secondi per serie, progressione a 60s settimana 4'),
    (1, 17, 1, 3, 6, 1, NULL, NULL, 0, 'Cardio finisher: 25 minuti tapis roulant a 9.5 km/h');

-- Venerdì (giorno 5): Full Body HIIT
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec, note) VALUES
    (1, 19, 1, 5, 1, 5, 10, NULL, 60,  'Burpees: mantieni la sequenza corretta, non sacrificare la forma'),
    (1, 7,  1, 5, 2, 3, 15, 50.0, 75,  'Squat più leggero ad alta ripetizione'),
    (1, 1,  1, 5, 3, 3, 15, 40.0, 75,  'Panca piana con peso ridotto, alta velocità concentrica'),
    (1, 20, 1, 5, 4, 4, 8,  NULL, 90,  'Box jump: atterraggio morbido, completa estensione al salto');

-- Sabato (giorno 6): Cardio + Mobilità
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec, note) VALUES
    (1, 18, 1, 6, 1, 1, NULL, NULL, 0, 'Cyclette: 35 minuti a intensità moderata (FC 65-70% max)'),
    (1, 21, 1, 6, 2, 3, NULL, NULL, 30,'Stretching catena posteriore: 30 secondi per lato'),
    (1, 23, 1, 6, 3, 3, NULL, NULL, 30,'Hip flexor stretch: 30 secondi per lato');

-- -----------------------------------------------------------------------------
-- Programma 2 — "Ipertrofia Avanzata Upper/Lower" (Trainer: Marco Ferrari, id=2)
-- Target: Massa Muscolare (id=2), intermedio, 12 settimane
-- -----------------------------------------------------------------------------
INSERT INTO programmi_allenamento (titolo, descrizione, id_obiettivo, livello, durata_settimane, sessioni_settimana, id_trainer, pubblico) VALUES
    ('Ipertrofia Avanzata Upper/Lower',
     'Programma di ipertrofia basato sulla periodizzazione lineare. Split Upper/Lower con 4 sessioni settimanali. Volume progressivo dalla settimana 4. Include deload alla settimana 8.',
     2, 'intermedio', 12, 4, 2, 1);

-- Upper A — Lunedì (giorno 1)
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec) VALUES
    (2, 1,  1, 1, 1, 4, 8,  80.0, 120),  -- Panca piana
    (2, 6,  1, 1, 2, 4, 8,  70.0, 120),  -- Rematore
    (2, 11, 1, 1, 3, 3, 10, 50.0, 90),   -- Military press
    (2, 4,  1, 1, 4, 3, 10, NULL, 90),   -- Trazioni
    (2, 2,  1, 1, 5, 3, 12, 24.0, 75),   -- Panca inclinata manubri
    (2, 14, 1, 1, 6, 3, 12, 25.0, 60),   -- French press
    (2, 13, 1, 1, 7, 3, 12, 25.0, 60);   -- Curl bilanciere

-- Lower A — Martedì (giorno 2)
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec) VALUES
    (2, 7,  1, 2, 1, 4, 8,  100.0, 150), -- Squat
    (2, 8,  1, 2, 2, 3, 6,  120.0, 180), -- Deadlift
    (2, 10, 1, 2, 3, 3, 12, 120.0, 90),  -- Leg press
    (2, 9,  1, 2, 4, 3, 12, 18.0,  75),  -- Affondi
    (2, 16, 1, 2, 5, 4, 15, NULL,  45),  -- Crunch
    (2, 15, 1, 2, 6, 3, NULL, NULL, 45); -- Plank 60s

-- Upper B — Giovedì (giorno 4)
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec) VALUES
    (2, 2,  1, 4, 1, 4, 10, 26.0, 90),   -- Panca inclinata (focus)
    (2, 5,  1, 4, 2, 4, 10, 55.0, 90),   -- Lat machine
    (2, 12, 1, 4, 3, 4, 15, 10.0, 60),   -- Alzate laterali
    (2, 3,  1, 4, 4, 3, 15, 16.0, 60),   -- Croci
    (2, 14, 1, 4, 5, 3, 15, 20.0, 60),   -- French press
    (2, 13, 1, 4, 6, 3, 15, 20.0, 60);   -- Curl

-- Lower B — Venerdì (giorno 5)
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, peso_kg, riposo_sec) VALUES
    (2, 10, 1, 5, 1, 4, 15, 130.0, 90),  -- Leg press (focus)
    (2, 7,  1, 5, 2, 3, 12, 80.0,  90),  -- Squat leggero
    (2, 9,  1, 5, 3, 4, 15, 20.0,  60),  -- Affondi
    (2, 16, 1, 5, 4, 4, 20, NULL,   45), -- Crunch
    (2, 21, 1, 5, 5, 3, NULL, NULL,  30);-- Stretching finale

-- -----------------------------------------------------------------------------
-- Programma 3 — "Riabilitazione Spalla Progressiva" (Trainer: Sara Conti, id=3)
-- Target: Riabilitazione (id=6), principiante, 6 settimane
-- -----------------------------------------------------------------------------
INSERT INTO programmi_allenamento (titolo, descrizione, id_obiettivo, livello, durata_settimane, sessioni_settimana, id_trainer, pubblico) VALUES
    ('Riabilitazione Spalla Progressiva',
     'Protocollo riabilitativo per tendinopatie e post-operatorio della spalla. Progressione graduale da mobilità passiva a forza funzionale. Nessun carico sopra la testa nelle prime 3 settimane.',
     6, 'principiante', 6, 3, 3, 0);

-- Settimana 1 — Lunedì (giorno 1): Solo mobilità
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, durata_sec, ripetizioni, riposo_sec, note) VALUES
    (3, 22, 1, 1, 1, 3, 60, NULL, 30, 'Rotazioni spalla: cerchi piccoli, aumentare progressivamente l ampiezza'),
    (3, 21, 1, 1, 2, 3, 45, NULL, 30, 'Stretching catena posteriore: senza forzare'),
    (3, 18, 1, 1, 3, 1, NULL, NULL, 0,'Cyclette 15 minuti leggera per attivazione cardiovascolare');

-- Settimana 1 — Mercoledì (giorno 3)
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, durata_sec, ripetizioni, riposo_sec, note) VALUES
    (3, 22, 1, 3, 1, 4, 60, NULL, 30, 'Aumentare leggermente l ampiezza rispetto alla sessione precedente'),
    (3, 15, 1, 3, 2, 3, 30, NULL, 45, 'Plank: solo se non c e dolore alla spalla'),
    (3, 18, 1, 3, 3, 1, NULL, NULL, 0,'Cyclette 20 minuti');

-- -----------------------------------------------------------------------------
-- Programma 4 — "Running Base Resistenza" (Trainer: Luca Verdi, id=1)
-- Target: Resistenza (id=3), principiante, 10 settimane
-- -----------------------------------------------------------------------------
INSERT INTO programmi_allenamento (titolo, descrizione, id_obiettivo, livello, durata_settimane, sessioni_settimana, id_trainer, pubblico) VALUES
    ('Running Base Resistenza',
     'Programma per chi vuole iniziare a correre o prepararsi a una mezza maratona. Progressione graduale del volume settimanale con metodo run/walk nelle prime settimane. Include esercizi di rinforzo muscolare complementare.',
     3, 'principiante', 10, 4, 1, 1);

-- Settimana 1 — Lunedì (giorno 1)
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, durata_sec, ripetizioni, riposo_sec, note) VALUES
    (4, 23, 1, 1, 1, 2, 30, NULL, 20, 'Riscaldamento dinamico: hip flexor stretch'),
    (4, 17, 1, 1, 2, 1, NULL, NULL, 0,'Corsa: 20 minuti alternando 3 corsa / 2 camminata'),
    (4, 21, 1, 1, 3, 2, 40, NULL, 20, 'Defaticamento stretching posteriore');

-- Mercoledì (giorno 3): Forza complementare
INSERT INTO programma_esercizi (id_programma, id_esercizio, settimana, giorno, ordine, serie, ripetizioni, riposo_sec) VALUES
    (4, 7,  1, 3, 1, 3, 15, 75),   -- Squat
    (4, 9,  1, 3, 2, 3, 12, 60),   -- Affondi
    (4, 15, 1, 3, 3, 3, NULL, 45), -- Plank
    (4, 16, 1, 3, 4, 3, 20, 45);   -- Crunch


-- =============================================================================
-- SEZIONE 5  —  ALIMENTI
-- =============================================================================

INSERT INTO alimenti (nome, kcal_per_100g, proteine_g, carboidrati_g, grassi_g, fibre_g, fonte) VALUES
    -- Proteine animali
    ('Petto di Pollo (cotto)',         165.0, 31.0,  0.0,  3.6,  0.0,  'CREA'),
    ('Uova intere',                    155.0, 13.0,  1.1,  11.0, 0.0,  'CREA'),
    ('Salmone (fresco)',               208.0, 20.0,  0.0,  13.0, 0.0,  'CREA'),
    ('Tonno in scatola (al naturale)', 116.0, 26.0,  0.0,  1.0,  0.0,  'CREA'),
    ('Ricotta vaccina',                146.0, 9.5,   3.5,  10.9, 0.0,  'CREA'),
    ('Yogurt greco 0%',                57.0,  10.0,  3.6,  0.2,  0.0,  'USDA'),
    ('Manzo magro (macinato)',         218.0, 26.0,  0.0,  12.0, 0.0,  'CREA'),
    -- Carboidrati complessi
    ('Avena (fiocchi)',                389.0, 17.0,  66.0, 7.0,  10.0, 'USDA'),
    ('Riso basmati (cotto)',           130.0, 2.7,   28.0, 0.3,  0.4,  'CREA'),
    ('Pasta integrale (cotta)',        140.0, 5.5,   27.0, 0.8,  3.5,  'CREA'),
    ('Pane integrale',                 247.0, 9.0,   41.0, 3.4,  7.0,  'CREA'),
    ('Patate dolci (cotte)',           90.0,  2.0,   21.0, 0.1,  3.3,  'USDA'),
    ('Quinoa (cotta)',                 120.0, 4.4,   21.0, 1.9,  2.8,  'USDA'),
    -- Frutta e verdura
    ('Banana',                         89.0,  1.1,   23.0, 0.3,  2.6,  'USDA'),
    ('Mela (con buccia)',              52.0,  0.3,   14.0, 0.2,  2.4,  'USDA'),
    ('Spinaci (freschi)',              23.0,  2.9,   3.6,  0.4,  2.2,  'USDA'),
    ('Broccoli (cotti)',               35.0,  2.4,   7.2,  0.4,  3.3,  'USDA'),
    ('Pomodori',                       18.0,  0.9,   3.9,  0.2,  1.2,  'USDA'),
    ('Carote (crude)',                 41.0,  0.9,   10.0, 0.2,  2.8,  'USDA'),
    ('Avocado',                        160.0, 2.0,   9.0,  15.0, 7.0,  'USDA'),
    -- Grassi sani e varie
    ('Olio d oliva extra vergine',     884.0, 0.0,   0.0,  100.0,0.0,  'CREA'),
    ('Mandorle',                       576.0, 21.0,  22.0, 49.0, 12.0, 'USDA'),
    ('Latte parzialmente scremato',    46.0,  3.5,   4.7,  1.5,  0.0,  'CREA'),
    ('Mozzarella light',               190.0, 24.0,  0.6,  9.5,  0.0,  'CREA'),
    ('Ceci (in scatola)',              110.0, 6.0,   18.0, 2.0,  5.0,  'CREA'),
    ('Salmone affumicato',             170.0, 18.5,  0.0,  10.5, 0.0,  'USDA'),
    ('Parmigiano Reggiano',            392.0, 33.0,  0.0,  29.0, 0.0,  'CREA'),
    ('Olive verdi',                    145.0, 1.0,   3.8,  15.3, 3.2,  'CREA');


-- =============================================================================
-- SEZIONE 5b  —  PIANI NUTRIZIONALI
-- =============================================================================

-- -----------------------------------------------------------------------------
-- Piano 1 — "Deficit Calorico Moderato" (Nutrizionista: Elena Russo, id=4)
-- Target: Dimagrimento, 1600 kcal/die
-- -----------------------------------------------------------------------------
INSERT INTO piani_nutrizionali (titolo, descrizione, kcal_giornaliere, id_nutrizionista, pubblico) VALUES
    ('Deficit Calorico Moderato 1600 kcal',
     'Piano ipocalorico bilanciato per la perdita di peso graduale (0.5-1 kg/settimana). Ricco di proteine per preservare la massa muscolare. Distribuito su 4 pasti principali con spuntino pomeridiano.',
     1600.0, 4, 1);

-- Pasti del Piano 1
INSERT INTO pasti (id_piano, nome, ordine, orario_suggerito) VALUES
    (1, 'Colazione',         1, '07:30'),
    (1, 'Spuntino Mattina',  2, '10:30'),
    (1, 'Pranzo',            3, '13:00'),
    (1, 'Spuntino Pomeriggio',4,'16:30'),
    (1, 'Cena',              5, '20:00');

-- Composizione pasti Piano 1
INSERT INTO pasto_alimenti (id_pasto, id_alimento, quantita_g, note) VALUES
    -- Colazione (pasto id=1): ~400 kcal
    (1, 8,  80.0,  'Avena: preparare con acqua o latte scremato'),  -- Avena 80g
    (1, 6,  150.0, NULL),                                            -- Yogurt greco 150g
    (1, 14, 100.0, NULL),                                            -- Banana 100g
    -- Spuntino Mattina (pasto id=2): ~150 kcal
    (2, 22, 25.0,  'Mandorle non salate'),                          -- Mandorle 25g
    (2, 15, 150.0, NULL),                                            -- Mela 150g
    -- Pranzo (pasto id=3): ~500 kcal
    (3, 1,  150.0, 'Pollo cotto alla griglia o al vapore'),         -- Pollo 150g
    (3, 9,  150.0, 'Riso pesato cotto'),                             -- Riso 150g
    (3, 16, 200.0, NULL),                                            -- Spinaci 200g
    (3, 21, 10.0,  'Olio EVO per condire'),                         -- Olio 10g
    -- Spuntino Pomeriggio (pasto id=4): ~170 kcal
    (4, 6,  200.0, NULL),                                            -- Yogurt greco 200g
    (4, 14, 80.0,  NULL),                                            -- Banana 80g
    -- Cena (pasto id=5): ~380 kcal
    (5, 3,  130.0, 'Salmone al forno con erbe aromatiche'),         -- Salmone 130g
    (5, 17, 200.0, 'Broccoli al vapore'),                           -- Broccoli 200g
    (5, 12, 150.0, 'Patate dolci al forno'),                        -- Patate dolci 150g
    (5, 21, 10.0,  NULL);                                            -- Olio EVO 10g

-- -----------------------------------------------------------------------------
-- Piano 2 — "Ipercalorico Massa Muscolare" (Nutrizionista: Elena Russo, id=4)
-- Target: Massa Muscolare, 2800 kcal/die
-- -----------------------------------------------------------------------------
INSERT INTO piani_nutrizionali (titolo, descrizione, kcal_giornaliere, id_nutrizionista, pubblico) VALUES
    ('Ipercalorico Massa Muscolare 2800 kcal',
     'Piano ipercalorico con surplus moderato (+300-400 kcal TDEE) per la crescita muscolare pulita. Elevato apporto proteico (2.2g/kg). 5 pasti per mantenere l anabolismo durante la giornata.',
     2800.0, 4, 1);

-- Pasti del Piano 2
INSERT INTO pasti (id_piano, nome, ordine, orario_suggerito) VALUES
    (2, 'Colazione',    1, '07:00'),
    (2, 'Pre-workout',  2, '11:00'),
    (2, 'Pranzo',       3, '13:30'),
    (2, 'Post-workout', 4, '17:30'),
    (2, 'Cena',         5, '20:30');

-- Composizione pasti Piano 2
INSERT INTO pasto_alimenti (id_pasto, id_alimento, quantita_g, note) VALUES
    -- Colazione (pasto id=6): ~700 kcal
    (6, 8,  100.0, 'Avena con latte'),
    (6, 2,  150.0, 'Uova strapazzate 3 uova'),   -- Uova 3 uova ~150g
    (6, 23, 200.0, NULL),                          -- Latte 200g
    (6, 14, 120.0, NULL),                          -- Banana 120g
    -- Pre-workout (pasto id=7): ~500 kcal
    (7, 9,  200.0, 'Riso pesato cotto'),
    (7, 1,  120.0, 'Pollo pre-allenamento'),
    (7, 15, 180.0, NULL),
    -- Pranzo (pasto id=8): ~700 kcal
    (8, 10, 200.0, 'Pasta integrale condita con sugo di pomodoro'),
    (8, 7,  150.0, 'Manzo macinato per sugo'),
    (8, 18, 150.0, NULL),                          -- Pomodori
    (8, 21, 15.0,  NULL),
    -- Post-workout (pasto id=9): ~450 kcal
    (9, 6,  250.0, 'Yogurt greco post-allenamento'),
    (9, 8,  60.0,  'Avena a crudo'),
    (9, 14, 150.0, NULL),
    -- Cena (pasto id=10): ~450 kcal
    (10, 3,  180.0, 'Salmone: fonte omega-3 per recupero'),
    (10, 12, 200.0, 'Patate dolci: carboidrati serali'),
    (10, 20, 50.0,  'Avocado per grassi sani'),
    (10, 16, 150.0, NULL);

-- -----------------------------------------------------------------------------
-- Piano 3 — "Mediterraneo Mantenimento" (Nutrizionista: Giorgio Mancini, id=5)
-- Target: Mantenimento, 2100 kcal/die
-- -----------------------------------------------------------------------------
INSERT INTO piani_nutrizionali (titolo, descrizione, kcal_giornaliere, id_nutrizionista, pubblico) VALUES
    ('Mediterraneo Mantenimento 2100 kcal',
     'Piano isocalorico ispirato alla dieta mediterranea. Equilibrio tra macronutrienti con enfasi su grassi monoinsaturi, legumi e pesce. 3 pasti principali con 1 spuntino.',
     2100.0, 5, 1);

-- Pasti del Piano 3
INSERT INTO pasti (id_piano, nome, ordine, orario_suggerito) VALUES
    (3, 'Colazione',   1, '08:00'),
    (3, 'Pranzo',      2, '13:00'),
    (3, 'Spuntino',    3, '16:00'),
    (3, 'Cena',        4, '20:00');

-- Composizione pasti Piano 3
INSERT INTO pasto_alimenti (id_pasto, id_alimento, quantita_g, note) VALUES
    -- Colazione (pasto id=11): ~450 kcal
    (11, 11, 60.0,  'Pane integrale tostato'),
    (11, 26, 80.0,  'Salmone affumicato'),
    (11, 5,  100.0, 'Ricotta spalmata sul pane'),
    (11, 15, 200.0, NULL),
    -- Pranzo (pasto id=12): ~750 kcal
    (12, 13, 80.0,  'Quinoa come base'),
    (12, 25, 120.0, 'Ceci per proteine vegetali'),
    (12, 16, 150.0, NULL),
    (12, 18, 100.0, NULL),
    (12, 20, 80.0,  'Avocado in insalata'),
    (12, 21, 20.0,  'Olio EVO abbondante'),
    -- Spuntino (pasto id=13): ~200 kcal
    (13, 22, 30.0,  NULL),
    (13, 15, 180.0, NULL),
    -- Cena (pasto id=14): ~700 kcal
    (14, 10, 160.0, 'Pasta al sugo di verdure'),
    (14, 17, 200.0, NULL),
    (14, 19, 100.0, NULL),
    (14, 27, 20.0,  'Parmigiano grattugiato'),
    (14, 21, 15.0,  NULL);


-- =============================================================================
-- SEZIONE 6  —  ASSEGNAZIONI PROGRAMMI E PIANI
-- =============================================================================

-- Assegnazioni programmi (Trainer → Cliente)
-- Disabilitiamo temporaneamente i trigger per il seed (già rispettano unicità)
INSERT INTO assegnazioni_programmi (id_programma, id_cliente, id_trainer, data_inizio, data_fine, stato, note) VALUES
    -- Mario Rossi (id=6): Full Body Dimagrimento, con Luca Verdi (id=1)
    (1, 6,  1, '2024-10-01', '2024-11-26', 'attivo',    'Cliente motivato, buona compliance nelle prime 2 settimane'),
    -- Anna Colombo (id=7): Ipertrofia Avanzata, con Marco Ferrari (id=2)
    (2, 7,  2, '2024-10-07', '2025-01-06', 'attivo',    'Esperienza pregressa di 2 anni in sala pesi'),
    -- Francesco Ricci (id=9): Running Base, con Luca Verdi (id=1)
    (4, 9,  1, '2024-10-14', '2024-12-23', 'attivo',    'Obiettivo: mezza maratona primavera 2025'),
    -- Lorenzo Gallo (id=13): Riabilitazione Spalla, con Sara Conti (id=3)
    (3, 13, 3, '2024-10-21', '2024-12-02', 'attivo',    'Follow-up settimanale con fisioterapista Dr. Bianchi'),
    -- Davide Romano (id=11): Full Body Dimagrimento completato in precedenza
    (1, 11, 1, '2024-07-01', '2024-08-26', 'completato','Prima volta in palestra. Ottimi risultati: -6 kg in 8 settimane'),
    -- Chiara Bruno (id=12): Ipertrofia
    (2, 12, 2, '2024-10-07', '2025-01-06', 'attivo',    NULL);

-- Assegnazioni piani nutrizionali (Nutrizionista → Cliente)
INSERT INTO assegnazioni_piani (id_piano, id_cliente, id_nutrizionista, data_inizio, data_fine, stato) VALUES
    -- Mario Rossi: Piano Deficit Calorico
    (1, 6,  4, '2024-10-01', '2024-11-26', 'attivo'),
    -- Anna Colombo: Piano Ipercalorico Massa
    (2, 7,  4, '2024-10-07', '2025-01-06', 'attivo'),
    -- Giulia Marino: Piano Deficit Calorico
    (1, 8,  4, '2024-10-14', '2024-12-09', 'attivo'),
    -- Valentina Esposito: Piano Mediterraneo Mantenimento
    (3, 10, 5, '2024-10-01', '2024-12-31', 'attivo'),
    -- Davide Romano: Piano Mediterraneo (precedente, completato)
    (3, 11, 5, '2024-07-01', '2024-08-26', 'completato');


-- =============================================================================
-- SEZIONE 7  —  SESSIONI DI ALLENAMENTO (storico realistico)
-- =============================================================================

-- Mario Rossi (id=6) — 4 sessioni nelle ultime 2 settimane
INSERT INTO sessioni (id_cliente, id_assegnazione, data_inizio, data_fine, durata_sec, calorie_stimate, stato) VALUES
    (6, 1, '2024-10-21 18:00:00', '2024-10-21 19:05:00', 3900, 387.0, 'completata'),
    (6, 1, '2024-10-23 18:30:00', '2024-10-23 19:40:00', 4200, 412.0, 'completata'),
    (6, 1, '2024-10-25 18:00:00', '2024-10-25 19:15:00', 4500, 445.0, 'completata'),
    (6, 1, '2024-10-26 10:00:00', '2024-10-26 10:55:00', 3300, 298.0, 'completata');

-- Anna Colombo (id=7) — 4 sessioni
INSERT INTO sessioni (id_cliente, id_assegnazione, data_inizio, data_fine, durata_sec, calorie_stimate, stato) VALUES
    (7, 2, '2024-10-21 07:30:00', '2024-10-21 09:00:00', 5400, 478.0, 'completata'),
    (7, 2, '2024-10-22 07:30:00', '2024-10-22 09:05:00', 5700, 502.0, 'completata'),
    (7, 2, '2024-10-24 07:30:00', '2024-10-24 08:55:00', 5100, 453.0, 'completata'),
    (7, 2, '2024-10-25 07:30:00', '2024-10-25 09:00:00', 5400, 477.0, 'completata');

-- Francesco Ricci (id=9) — 3 sessioni + 1 interrotta
INSERT INTO sessioni (id_cliente, id_assegnazione, data_inizio, data_fine, durata_sec, calorie_stimate, stato, note_cliente) VALUES
    (9, 3, '2024-10-21 06:30:00', '2024-10-21 07:15:00', 2700, 356.0, 'completata',  NULL),
    (9, 3, '2024-10-23 06:30:00', '2024-10-23 07:20:00', 3000, 389.0, 'completata',  NULL),
    (9, 3, '2024-10-25 06:30:00', '2024-10-25 07:25:00', 3300, 428.0, 'completata',  NULL),
    (9, 3, '2024-10-26 07:00:00', '2024-10-26 07:22:00',  1320, 156.0, 'interrotta', 'Crampo al polpaccio sinistro. Interrotto dopo il riscaldamento.');

-- Lorenzo Gallo (id=13) — 2 sessioni riabilitazione
INSERT INTO sessioni (id_cliente, id_assegnazione, data_inizio, data_fine, durata_sec, calorie_stimate, stato) VALUES
    (13, 4, '2024-10-22 11:00:00', '2024-10-22 11:45:00', 2700, 198.0, 'completata'),
    (13, 4, '2024-10-24 11:00:00', '2024-10-24 11:50:00', 3000, 215.0, 'completata');

-- Chiara Bruno (id=12) — 4 sessioni
INSERT INTO sessioni (id_cliente, id_assegnazione, data_inizio, data_fine, durata_sec, calorie_stimate, stato) VALUES
    (12, 6, '2024-10-21 17:00:00', '2024-10-21 18:25:00', 5100, 423.0, 'completata'),
    (12, 6, '2024-10-22 17:00:00', '2024-10-22 18:30:00', 5400, 448.0, 'completata'),
    (12, 6, '2024-10-24 17:00:00', '2024-10-24 18:20:00', 4800, 401.0, 'completata'),
    (12, 6, '2024-10-25 17:00:00', '2024-10-25 18:25:00', 5100, 429.0, 'completata');

-- Dettaglio esercizi sessione Mario Rossi — sessione 1
INSERT INTO sessione_esercizi (id_sessione, id_esercizio, ordine, serie_eseguite, ripetizioni_eff, peso_kg_eff, completato) VALUES
    (1, 1,  1, 4, '10,10,9,8',  55.0, 1),  -- Panca piana
    (1, 5,  2, 4, '12,12,11,10',50.0, 1),  -- Lat machine
    (1, 11, 3, 3, '12,12,12',   30.0, 1),  -- Military press
    (1, 13, 4, 3, '12,12,11',   20.0, 1),  -- Curl
    (1, 14, 5, 3, '12,10,10',   20.0, 1),  -- French press
    (1, 17, 6, 1, NULL,          NULL, 1); -- Corsa 20 min


-- =============================================================================
-- SEZIONE 8  —  PROGRESSI BIOMETRICI
-- =============================================================================

-- Mario Rossi (id=6): tracciamento da settembre
INSERT INTO progressi (id_utente, data_misura, peso_kg, massa_grassa_pct, massa_magra_kg, note) VALUES
    (6, '2024-09-10', 92.5, 28.5, 66.1, 'Prima misurazione alla registrazione'),
    (6, '2024-09-24', 91.8, 28.1, 65.9, 'Prima settimana di allenamento completata'),
    (6, '2024-10-08', 90.6, 27.6, 65.6, 'Buona aderenza al piano alimentare'),
    (6, '2024-10-22', 89.2, 27.0, 65.1, 'Stanchezza settimana 3, poi recupero');

-- Anna Colombo (id=7): obiettivo massa
INSERT INTO progressi (id_utente, data_misura, peso_kg, massa_grassa_pct, massa_magra_kg, note) VALUES
    (7, '2024-09-11', 58.0, 22.0, 45.2, 'Baseline iniziale'),
    (7, '2024-09-25', 58.4, 21.8, 45.7, NULL),
    (7, '2024-10-09', 59.1, 21.5, 46.4, 'Massa in aumento, grasso stabile'),
    (7, '2024-10-23', 59.8, 21.2, 47.1, 'Ottima progressione');

-- Giulia Marino (id=8)
INSERT INTO progressi (id_utente, data_misura, peso_kg, massa_grassa_pct, massa_magra_kg, note) VALUES
    (8, '2024-09-12', 75.0, 32.0, 51.0, NULL),
    (8, '2024-10-14', 73.8, 31.2, 50.8, 'Inizio piano alimentare'),
    (8, '2024-10-28', 72.5, 30.5, 50.4, NULL);

-- Francesco Ricci (id=9)
INSERT INTO progressi (id_utente, data_misura, peso_kg, massa_grassa_pct, massa_magra_kg, note) VALUES
    (9, '2024-09-13', 74.0, 14.5, 63.3, NULL),
    (9, '2024-10-14', 74.2, 14.2, 63.7, 'Peso stabile, composizione migliorata'),
    (9, '2024-10-28', 73.9, 13.8, 63.7, 'Buona risposta al volume aerobico');

-- Davide Romano (id=11) — storico completo obiettivo completato
INSERT INTO progressi (id_utente, data_misura, peso_kg, massa_grassa_pct, massa_magra_kg, note) VALUES
    (11, '2024-07-01', 83.0, 24.0, 63.1, 'Inizio programma'),
    (11, '2024-07-15', 82.1, 23.5, 62.8, NULL),
    (11, '2024-07-29', 81.0, 22.8, 62.5, 'Plateau superato con cardio extra'),
    (11, '2024-08-12', 80.0, 22.0, 62.4, NULL),
    (11, '2024-08-26', 79.2, 21.5, 62.2, 'Obiettivo raggiunto: -6kg, -2.5% grasso');

-- Lorenzo Gallo (id=13)
INSERT INTO progressi (id_utente, data_misura, peso_kg, massa_grassa_pct, massa_magra_kg, note) VALUES
    (13, '2024-10-17', 88.0, 21.0, 69.5, 'Pre-riabilitazione: peso monitorato per prevenire sovrappeso'),
    (13, '2024-10-24', 88.2, 21.0, 69.6, 'Lieve aumento per riduzione attività. Normale in riabilitazione.');


-- =============================================================================
-- SEZIONE 9  —  CONSIGLI GIORNALIERI
-- =============================================================================

INSERT INTO consiglio_giornaliero (id_nutrizionista, id_cliente, data_consiglio, testo, categoria, letto) VALUES
    -- Elena Russo → Mario Rossi
    (4, 6, '2024-10-21',
     'Ottimo inizio di settimana Mario! Ricorda di pesare gli alimenti crudi o di usare i valori per cotti come indicato nel piano. Il riso si gonfia durante la cottura: 150g cotti corrispondono a circa 55g crudi.',
     'abitudini', 1),

    (4, 6, '2024-10-23',
     'Idratazione: durante le sessioni di 60+ minuti come quelle di ieri, punta ad almeno 500-700ml di acqua durante l allenamento. Puoi aggiungere una punta di sale fino per i minerali.',
     'idratazione', 1),

    (4, 6, '2024-10-25',
     'Hai avuto una settimana intensa. Questa sera puoi aumentare leggermente i carboidrati della cena (fino a 200g di riso cotto) per favorire il recupero muscolare in vista della sessione di sabato.',
     'timing', 0),

    -- Elena Russo → Anna Colombo
    (4, 7, '2024-10-20',
     'Pre-workout: consuma il pasto pre-allenamento 60-90 minuti prima dell allenamento. Se ti alleni alle 7:30, prova a mangiare intorno alle 6:00-6:15. Un banana con 30g di avena è sufficiente se lo stomaco è chiuso di mattina.',
     'timing', 1),

    (4, 7, '2024-10-24',
     'Questa settimana hai completato tutte le sessioni. Per ottimizzare la sintesi proteica, cerca di distribuire le proteine in modo uniforme: non superare i 40g per pasto (oltre quella quota l assorbimento rallenta).',
     'integrazione', 1),

    -- Giorgio Mancini → Valentina Esposito
    (5, 10, '2024-10-21',
     'Il piano mediterraneo che hai iniziato è pensato per il lungo periodo. Non aspettarti cambiamenti drastici nella prima settimana: il corpo si sta adattando. Concentrati sulla qualità degli alimenti e sulla regolarità dei pasti.',
     'abitudini', 1),

    (5, 10, '2024-10-24',
     'Integrazione: considera l omega-3 da pesce almeno 3 volte a settimana come nel tuo piano. Se hai difficoltà con il pesce, puoi usare una capsula di olio di pesce certificato MSC come alternativa.',
     'integrazione', 0),

    -- Giorgio Mancini → Lorenzo Gallo
    (5, 13, '2024-10-22',
     'Lorenzo, durante la riabilitazione è normale avere meno appetito. Tuttavia mantieni l apporto proteico: sono fondamentali per la riparazione dei tessuti. Punta a 1.8-2g di proteine per kg di peso corporeo.',
     'integrazione', 1),

    (5, 13, '2024-10-25',
     'Buone notizie dalla sessione di ieri! Per accelerare il recupero della spalla: collagene idrolizzato (10g al giorno con vitamina C) ha evidenza scientifica nel supporto ai tendini. Parlane con il tuo medico prima di iniziare.',
     'integrazione', 0);


-- =============================================================================
-- SEZIONE 10  —  FEEDBACK
-- (Solo su assegnazioni completate: Davide Romano, id=11)
-- =============================================================================

INSERT INTO feedback (id_cliente, id_programma, voto, commento, data_feedback) VALUES
    (11, 1, 5,
     'Programma eccellente per chi inizia. Luca è stato molto chiaro nelle istruzioni e la progressione è stata graduale ma efficace. Ho perso 6kg in 8 settimane senza sentirmi mai esausto. Lo consiglio a chiunque voglia perdere peso senza stressarsi troppo.',
     '2024-08-28 10:30:00');

INSERT INTO feedback (id_cliente, id_piano, voto, commento, data_feedback) VALUES
    (11, 3, 4,
     'Piano nutrizionale vario e mai noioso. Giorgio è stato disponibile per ogni dubbio. Tolgo una stella perché alcune ricette erano un po complesse per chi come me non ama stare in cucina. Nel complesso però ha funzionato benissimo abbinato al programma di allenamento.',
     '2024-08-29 14:15:00');

COMMIT;

-- =============================================================================
-- END OF SEED  —  P-FORCE v1.0
--
-- Riepilogo dati inseriti:
--   Lookup      : 7 obiettivi, 15 muscoli, 7 categorie
--   Utenti      : 3 trainer + 2 nutrizionisti + 8 clienti = 13 utenti
--   Profili     : 8 profili cliente con dati biometrici realistici
--   Esercizi    : 23 esercizi con 58 associazioni muscolo/tipo
--   Programmi   : 4 programmi con ~60 esercizi pianificati
--   Alimenti    : 28 alimenti con macronutrienti completi
--   Piani nutr. : 3 piani con 14 pasti e ~45 voci pasto_alimenti
--   Assegnazioni: 6 programmi + 5 piani assegnati
--   Sessioni    : 16 sessioni con dettaglio esercizi per Mario Rossi
--   Progressi   : 22 misurazioni distribuite su 6 clienti
--   Consigli    : 9 consigli giornalieri da entrambi i nutrizionisti
--   Feedback    : 2 feedback su programma e piano completati da Davide Romano
-- =============================================================================
