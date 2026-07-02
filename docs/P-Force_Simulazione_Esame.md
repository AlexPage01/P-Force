# P-Force — Simulazione di Discussione d'Esame

**Commissione:** Programmazione Avanzata / Ingegneria del Software
**Candidato:** AlexPage
**Progetto:** P-Force — Piattaforma digitale per palestra e nutrizione (C++17, SQLite, MVC)

Di seguito 50 domande come potrebbero essere poste da un docente in sede di discussione, con risposta modello (basata sull'effettiva implementazione del progetto) e possibili approfondimenti che la commissione potrebbe sollevare a seguire.

---

## Sezione 1 — Architettura MVC e organizzazione del progetto (Q1–Q8)

**Q1. Perché avete scelto MVC invece di un'architettura monolitica, e quanti livelli ha effettivamente il vostro sistema?**

*Risposta modello:* Il sistema non è un MVC a tre soli livelli, ma una pipeline a 8 livelli con dipendenze unidirezionali: View (HTML/CSS/JS) → Controller → Service → Model → Database (DAO) → Utils trasversali, più due livelli difensivi (Validator e trigger SQLite). Ogni livello dipende solo da quello sottostante, mai viceversa: il Model, ad esempio, non include mai `sqlite3.h`, garantendo che in futuro si possa sostituire SQLite con un altro storage senza toccare le entità di dominio.

*Approfondimento:* Come verifichereste in code review che questa regola non sia mai violata? (Risposta attesa: grep su `#include <sqlite3.h>` fuori da `DatabaseManager`, criterio RNF-04 del piano di test.)

---

**Q2. Qual è la responsabilità esatta del Controller rispetto al Service/Model in P-Force?**

*Risposta modello:* Il Controller (es. `AuthController`, `FeedbackController`) non contiene logica di dominio né esegue query dirette: orchestra le chiamate a Validator, DatabaseManager e Model seguendo un pattern difensivo a cinque livelli — autenticazione, autorizzazione RBAC, validazione input, verifica esistenza entità, transazione atomica sul DB. Il Controller traduce le richieste della View in operazioni coordinate, ma delega ogni regola di business al livello sottostante.

*Approfondimento:* Cosa succede se un Controller iniziasse a contenere `if (ruolo == "trainer")` sparsi nel codice? (Violazione SRP/OCP, da centralizzare in `SessionManager` con metodi come `isAdmin()`.)

---

**Q3. Spiegate la differenza tra Model, Service e DAO nel vostro progetto con un esempio concreto.**

*Risposta modello:* `Workout` è un Model: rappresenta l'entità di dominio con i suoi attributi e metodi di business (es. calcolo durata). `DatabaseManager` è il DAO: incapsula tutte le query parametrizzate verso SQLite. `SessionManager` è un Service trasversale: gestisce lo stato applicativo (sessione utente) e non rappresenta un'entità persistita 1:1 in una tabella. `WorkoutController` coordina i tre, senza mai eseguire SQL direttamente.

*Approfondimento:* Perché `SessionManager` è un Singleton e gli altri Controller no?

---

**Q4. Come è strutturato il sistema di build con CMake e perché tre target separati?**

*Risposta modello:* `pforce_core` è una libreria statica che contiene Model, Service, Controller e Utils — tutta la logica testabile. `pforce` è l'eseguibile finale che linka `pforce_core` e aggiunge l'entry point/GUI. `pforce_tests` linka anch'esso `pforce_core` e i framework di test, permettendo di testare la logica di dominio senza ricompilare l'intero eseguibile e senza dipendenze dalla GUI.

*Approfondimento:* Quali vantaggi dà questa separazione in termini di tempi di build incrementali?

---

**Q5. Perché la View comunica con il Controller solo tramite DTO (es. `RegistrazioneInput`) e non tramite parametri sciolti?**

*Risposta modello:* È il pattern "Introduce Parameter Object": una firma `registra(email, username, nome, cognome, password, conferma, ruolo)` con 7 parametri sarebbe fragile, soggetta a errori di ordine e difficile da estendere. Con `RegistrazioneInput`, aggiungere un campo "telefono" non cambia la firma pubblica del metodo, riducendo l'impatto sul codice client (View) e migliorando la manutenibilità.

*Approfondimento:* Quali sono gli svantaggi di un DTO troppo grande (es. "Data Clump" che diventa esso stesso una God Class)?

---

**Q6. Cos'è la "difesa in profondità" (defense-in-depth) applicata in P-Force?**

*Risposta modello:* Ogni vincolo di business critico è verificato a tre livelli indipendenti: (1) JS lato client per UX immediata, (2) Service/Controller C++ come autorità applicativa, (3) trigger e constraint SQLite come ultima linea di difesa, indipendente da eventuali bug nel C++. Esempio: l'unicità email è verificata dal Controller con una query EXISTS, ma è comunque protetta da un trigger `trg_utenti_before_insert_email` nel DB, così anche un accesso diretto al database non potrebbe violare il vincolo.

*Approfondimento:* Questo viola il principio DRY (Don't Repeat Yourself)? Come giustifichereste la ridondanza intenzionale?

---

**Q7. Come gestite la futura migrazione verso un'architettura client-server (EXT-01)?**

*Risposta modello:* I Model non conoscono il meccanismo di persistenza (RNF-05), i Controller dipendono da un'interfaccia di accesso dati astratta, e la View è già pensata come consumer di "dati" più che di SQL diretto. La migrazione prevista sostituirebbe il Controller locale con un layer REST/HTTP che espone gli stessi metodi come endpoint JSON, lasciando Model e regole di business sostanzialmente invariati.

*Approfondimento:* Quali Controller andrebbero riscritti per primi e quali resterebbero quasi identici?

---

**Q8. Perché la cartella `utils/` contiene classi come `Logger`, `Validator`, `PasswordHasher` e non logica di dominio?**

*Risposta modello:* Sono componenti trasversali (cross-cutting concerns) usati da più livelli (Controller, Service, DAO) senza appartenere a uno specifico layer MVC. Centralizzarli evita duplicazione: ad esempio ogni Controller usa lo stesso `Validator` per regole di formato, garantendo coerenza nei messaggi d'errore in tutta l'applicazione.

*Approfondimento:* `Logger` dovrebbe essere iniettato o può restare un Singleton/globale? Quali sono i trade-off per la testabilità?

---

## Sezione 2 — OOP e Design C++ (Q9–Q20)

**Q9. Descrivete la gerarchia di ereditarietà degli utenti in P-Force.**

*Risposta modello:* `Utente` è la classe base astratta con attributi comuni (id, email, nome). `Professionista` eredita da `Utente` e aggiunge concetti condivisi da chi crea contenuti per i clienti. `Trainer` e `Nutrizionista` ereditano da `Professionista` e si specializzano rispettivamente su programmi di allenamento e piani nutrizionali. `Cliente` eredita direttamente da `Utente`. `Admin` è scaffolded ma fuori scope per la v1.0 (EXT-09).

*Approfondimento:* Questa gerarchia rispetta il principio di sostituzione di Liskov? Un `Trainer` può essere usato ovunque sia atteso un `Professionista` senza comportamenti a sorpresa?

---

**Q10. Avete riscontrato problemi SOLID nella gerarchia iniziale di `Utente`? Come li avete risolti?**

*Risposta modello:* Sì — la review OOP ha rilevato che `Utente` implementava direttamente `login()`, `logout()`, `changePassword()`, violando il Dependency Inversion Principle: la classe di dominio conosceva il meccanismo di hashing e la gestione sessione. La soluzione è stata estrarre un `AuthService`/`SessionManager` dedicato, rendendo `Utente` testabile in isolamento e permettendo di cambiare algoritmo di hashing (da SHA-256 a PBKDF2) senza toccare la classe base.

*Approfondimento:* Quali altre violazioni SOLID sono state identificate nella review (es. su `Cliente` o `IContentCreator`)?

---

**Q11. La classe `Cliente` è stata segnalata come "God Class". Cosa significa e come la affrontereste?**

*Risposta modello:* `Cliente` aggregava direttamente `ProfiloCliente`, vettori di `Progresso`, `Sessione`, `AssegnazioneProgramma`, `AssegnazionePiano`, `Feedback`, comportandosi simultaneamente da entità dati, service per le sessioni e aggregatore di ogni sotto-dominio — violazione del Single Responsibility Principle. La crescita di `Cliente` ad ogni nuova feature (es. calendario, notifiche) è un sintomo di accoppiamento eccessivo. La soluzione proposta è scomporla con un pattern Facade, delegando le singole responsabilità a service dedicati.

*Approfondimento:* Quale criterio usereste per decidere quali metodi restano su `Cliente` e quali migrano altrove?

---

**Q12. Spiegate il pattern Template Method applicato ad `Assegnazione<T>`.**

*Risposta modello:* `AssegnazioneProgramma` e `AssegnazionePiano` condividevano circa il 95% della logica: la macchina a stati (attivo → completato/sospeso/annullato), il calcolo della durata, `isAttiva()`. Anziché duplicare questo codice, abbiamo introdotto `Assegnazione<T>` come classe template dove `T` è il tipo di contenuto assegnato (programma o piano); lo scheletro dell'algoritmo resta nella classe base/template, e solo il riferimento al contenuto specifico varia.

*Approfondimento:* Perché qui si è scelto un template C++ generico anziché un'interfaccia polimorfica a runtime? Quali sono i trade-off (binding a compile-time vs runtime, dimensione del binario)?

---

**Q13. Perché l'interfaccia `IContentCreator` è stata giudicata problematica (violazione ISP)?**

*Risposta modello:* `IContentCreator` esponeva un contratto unico (`creaContenuto`, `modificaContenuto`, `eliminaContenuto`, `assegnaContenuto`) per `Trainer` e `Nutrizionista`, ma i tipi restituiti/accettati (`ProgrammaAllenamento` vs `PianoNutrizionale`) sono incompatibili e non esiste un tipo base comune `Contenuto`. Il Controller, di fatto, deve comunque sapere con quale tipo concreto sta parlando per interpretare il risultato: l'interfaccia non porta reale beneficio polimorfico, violando l'Interface Segregation Principle.

*Approfondimento:* Introdurre un tipo base `Contenuto` risolverebbe il problema, o sposterebbe solo la complessità altrove?

---

**Q14. Quando preferite `std::unique_ptr` rispetto a `std::shared_ptr` nel progetto, e perché evitate i raw pointer per l'ownership?**

*Risposta modello:* `std::unique_ptr` è la scelta di default per ownership esclusiva (es. un Controller che possiede un'istanza temporanea di un Model); `std::shared_ptr` si usa solo quando più componenti devono condividere effettivamente la lifetime di un oggetto (raro nel nostro design, dato che il DB è la fonte di verità e i Model sono spesso ricostruiti on-demand dal DAO). I raw pointer si usano solo per riferimenti non proprietari (es. `DatabaseManager* m_db` in `SessionManager`, dove la lifetime è gestita dall'entry point dell'applicazione), mai per trasferire ownership.

*Approfondimento:* Cosa succederebbe se `SessionManager` possedesse il `DatabaseManager` tramite `unique_ptr` invece di un raw pointer iniettato?

---

**Q15. Cos'è `std::optional` e come lo usate nel pattern PATCH delle update?**

*Risposta modello:* Negli endpoint di aggiornamento (es. modifica profilo), ogni campo opzionale è rappresentato come `std::optional<T>`: solo i campi con valore non-null generano una clausola nello `UPDATE`. Questo evita di dover passare l'intera entità per modificare un solo attributo e distingue chiaramente "campo non fornito" da "campo impostato a valore vuoto/zero".

*Approfondimento:* Come si costruisce dinamicamente la clausola `SET` in modo sicuro evitando SQL injection, dato che i nomi di colonna non possono essere bindati come parametri?

---

**Q16. Perché le query SQL dinamiche usano `std::ostringstream` invece della concatenazione di stringhe con `+`?**

*Risposta modello:* `ostringstream` rende esplicito che si sta costruendo un testo SQL strutturato (con segnaposto `?` per ogni valore), mantenendo separati i valori (sempre bindati via API parametrizzata SQLite) dai soli identificatori di colonna/struttura della query, che sono valori fissi noti a compile-time e mai derivati da input utente. È più leggibile della concatenazione con `+` e riduce il rischio di errori di precedenza o di dimenticare un parametro.

*Approfondimento:* Cosa succederebbe se un nome di colonna dinamico provenisse da input utente (es. un parametro "ordina per")? Come lo gestireste in sicurezza?

---

**Q17. Qual è la gerarchia di eccezioni del progetto e perché distinguete `FieldValidationException` da `std::invalid_argument`?**

*Risposta modello:* `AppException` è la base per tutte le eccezioni di dominio applicativo, con sottoclassi come `FieldValidationException` (errore di validazione input utente) e `BusinessRuleException` (violazione di una regola di business, es. stato non valido). `std::invalid_argument` e `std::logic_error` sono riservate esclusivamente a errori di programmazione (bug interni, precondizioni violate da chi chiama l'API in modo scorretto), mai a errori prevedibili causati dall'utente finale. Questa distinzione permette al Controller di catturare `AppException` e mostrare `userMessage()` nella UI, mentre un `std::logic_error` indicherebbe un bug da correggere, non un messaggio da mostrare all'utente.

*Approfondimento:* Come gestireste un'eccezione `DatabaseConstraintException` che arriva da un trigger SQLite con un codice non riconosciuto?

---

**Q18. Cos'è il "post-INSERT refetch pattern" e perché è intenzionale in P-Force?**

*Risposta modello:* Alcuni campi (es. il BMI in `ProgressRecord`) sono calcolati da trigger AFTER INSERT lato SQLite, non in C++. Dopo un INSERT, il Model in memoria non conterrebbe questi valori calcolati dal DB; per questo, dopo l'INSERT, il Controller riesegue una SELECT per "rileggere" la riga completa, comprensiva dei campi calcolati dal trigger. È una scelta architetturale esplicita: la fonte di verità per certi calcoli resta il database, non il C++.

*Approfondimento:* Perché il BMI è calcolato dal trigger SQLite e non in C++? Quali garanzie di consistenza offre questa scelta anche in un futuro scenario multi-client?

---

**Q19. Perché le delta dei progressi (es. variazione di peso) sono calcolate in C++ e non con window function SQLite?**

*Risposta modello:* È una decisione architetturale deliberata: i calcoli di business "interpretativi" (confronti tra periodi, logica di presentazione) restano nel Model/Service C++, mentre SQLite gestisce solo validazione e calcoli puramente derivati e deterministici da una singola riga (come il BMI). Questo mantiene la logica di business testabile con i framework C++ e indipendente dal dialetto SQL specifico, riducendo l'accoppiamento al motore SQLite in vista di una futura migrazione.

*Approfondimento:* Quali sarebbero i rischi se in futuro si scegliesse di spostare tutta la logica di business nel DB tramite stored procedure/trigger?

---

**Q20. Cos'è il pattern Strategy applicato ad `AuthService`/`PasswordHasher`?**

*Risposta modello:* L'algoritmo di verifica credenziali è incapsulato dietro un'interfaccia `IHasher` iniettata come dipendenza. Cambiare algoritmo di hashing (ad esempio da SHA-256 semplice a PBKDF2-HMAC-SHA256, come effettivamente fatto nel progetto) significa sostituire l'implementazione concreta di `IHasher` senza toccare `SessionManager` o `AuthController`: è il pattern Strategy applicato alla sicurezza.

*Approfondimento:* Come gestireste la coesistenza di due algoritmi di hashing durante una migrazione graduale degli utenti esistenti (rehash silenzioso)?

---

## Sezione 3 — Database e SQLite (Q21–Q32)

**Q21. Perché avete scelto di implementare regole di business nei trigger SQLite invece di lasciarle solo al livello C++?**

*Risposta modello:* I trigger costituiscono la terza linea di difesa nel modello difesa-in-profondità: anche se un bug nel Controller C++ bypassasse una validazione, il DB rifiuterebbe comunque l'operazione tramite `RAISE(ABORT, '<codice>')`. Esempio: `trg_assegn_prog_before_insert_unicita` impedisce che un cliente abbia due programmi attivi contemporaneamente, indipendentemente da cosa fa il livello applicativo.

*Approfondimento:* Quali sono gli svantaggi di mettere logica di business nei trigger (debug più difficile, portabilità ridotta verso altri DBMS)?

---

**Q22. Come avete reso "catturabili" in C++ gli errori sollevati da `RAISE(ABORT, ...)` nei trigger?**

*Risposta modello:* Ogni trigger usa codici di errore testuali standardizzati (es. `EMAIL_GIA_REGISTRATA`, `FEEDBACK_FINESTRA_MODIFICA_SCADUTA`). Quando SQLite restituisce l'errore, `DatabaseConstraintException::triggerCode()` estrae questo codice dal messaggio SQLite grezzo, permettendo ad `AppException` di mapparlo a un messaggio utente leggibile e localizzato, senza esporre il testo tecnico SQLite all'utente finale.

*Approfondimento:* Cosa succede se il codice del trigger cambia formato in una futura versione dello schema? Come garantireste retrocompatibilità del parsing?

---

**Q23. Spiegate la differenza tra trigger BEFORE e AFTER nel vostro schema, con un esempio per ciascuno.**

*Risposta modello:* I trigger BEFORE gestiscono la validazione, bloccando l'operazione con `RAISE(ABORT,...)` se una regola è violata — esempio: `trg_progressi_before_insert_valori` impedisce che la massa magra superi il peso totale. I trigger AFTER gestiscono effetti collaterali su un'operazione già accettata — esempio: il calcolo automatico del BMI dopo un INSERT in progressi, o la cascata di soft-delete quando un professionista viene disattivato.

*Approfondimento:* Perché un controllo di unicità o di vincolo deve essere BEFORE e non AFTER? Cosa succederebbe altrimenti?

---

**Q24. Come è implementata la macchina a stati per le assegnazioni di programmi/piani, e dove viene validata?**

*Risposta modello:* Lo stato di un'assegnazione segue il ciclo `attivo → completato/sospeso/annullato`, con `completato` e `annullato` come stati finali. La validità delle transizioni è verificata sia nel Model (`Assegnazione<T>`) sia, come seconda linea di difesa, dal trigger `trg_assegn_prog_before_update_stato`, che rifiuta un `UPDATE` che tenti di riportare un'assegnazione da uno stato finale a uno stato attivo.

*Approfondimento:* Come modellereste in SQL puro un vincolo che impedisca *tutte* le transizioni non valide, non solo quella specifica testata?

---

**Q25. Cos'è l'"exclusive arc" nello schema feedback e come viene garantito?**

*Risposta modello:* Un feedback può riferirsi a un programma di allenamento OPPURE a un piano nutrizionale, mai a entrambi né a nessuno dei due: è un vincolo CHECK che impone `id_programma XOR id_piano` (uno dei due valorizzato, l'altro NULL). Questo evita la necessità di due tabelle separate `feedback_programmi` e `feedback_piani`, mantenendo un'unica tabella `feedback` con relazione 1-a-molti verso entrambe le entità tramite colonne nullable mutuamente esclusive.

*Approfondimento:* Quali sono le alternative di modellazione a un exclusive arc (es. tabella di join polimorfica, gerarchia di tabelle), e quali trade-off comportano?

---

**Q26. Perché il feedback è modificabile solo entro 7 giorni, e come è garantito a livello DB?**

*Risposta modello:* È una regola di business per evitare valutazioni modificate a distanza di mesi, che comprometterebbero l'affidabilità dei dati storici per i professionisti. È garantita da `trg_feedback_before_update_finestra`, che confronta `data_feedback` con la data corrente e blocca l'`UPDATE` oltre la finestra, oltre a essere verificata preventivamente nel Model con `Feedback::isModificabile()` per dare un feedback immediato all'utente prima ancora di interrogare il DB.

*Approfondimento:* Come gestireste fusi orari diversi se l'applicazione diventasse multi-regione?

---

**Q27. Spiegate il meccanismo di soft-delete e perché è preferito a una DELETE fisica.**

*Risposta modello:* La disattivazione di un utente avviene con `UPDATE utenti SET attivo=0`, non con una `DELETE`. Questo preserva l'integrità referenziale storica (programmi, sessioni, feedback collegati restano consultabili) ed è anche un requisito GDPR (RNF-11): il "diritto all'oblio" è supportato disattivando l'account piuttosto che cancellando dati che potrebbero essere necessari per finalità di audit o contabilità.

*Approfondimento:* Il soft-delete da solo soddisfa pienamente il GDPR? Cosa manca per una cancellazione definitiva dei dati personali su richiesta esplicita dell'utente?

---

**Q28. Come garantite che le query con JOIN su più tabelle restino performanti (RNF-01)?**

*Risposta modello:* Il requisito impone che le query principali rispondano entro 500ms su hardware standard, verificabile con `EXPLAIN QUERY PLAN`: le query con JOIN su 3+ tabelle devono essere coperte da indici, evitando `SCAN` completi su tabelle con più di 1000 righe. In pratica, ogni colonna usata frequentemente in `WHERE` o `JOIN` (es. `id_cliente`, `id_trainer`) ha un indice dedicato definito nello schema.

*Approfondimento:* Come distinguereste in `EXPLAIN QUERY PLAN` un `SEARCH` efficiente da uno `SCAN` problematico?

---

**Q29. Perché attivate `PRAGMA foreign_keys=ON` esplicitamente all'apertura della connessione SQLite?**

*Risposta modello:* In SQLite il supporto alle foreign key è disattivato di default per retrocompatibilità storica; va attivato per ogni connessione. Senza questo PRAGMA, i vincoli di integrità referenziale definiti nello schema (`REFERENCES utenti(id)`) non verrebbero effettivamente applicati, permettendo inserimenti orfani.

*Approfondimento:* Cosa succederebbe ai test se questo PRAGMA venisse dimenticato in `pforce_tests` ma presente nell'eseguibile principale?

---

**Q30. Come gestite le transazioni atomiche in operazioni multi-tabella, ad esempio la registrazione utente?**

*Risposta modello:* `DatabaseManager::withTransaction()` esegue `BEGIN`, invoca una lambda contenente le operazioni (es. INSERT in `utenti` + INSERT nel profilo specifico del ruolo), ed esegue `COMMIT` se tutto va a buon fine. Se la lambda lancia un'eccezione in qualsiasi punto, viene eseguito `ROLLBACK` e l'eccezione viene rilanciata: o l'utente esiste completo col suo profilo, o non esiste affatto, mai uno stato intermedio incoerente.

*Approfondimento:* Come gestireste un fallimento di `COMMIT` stesso (non solo della logica nella lambda), ad esempio per un lock del database?

---

**Q31. Cosa contiene il file dei seed (`pforce_seed.sql`) e perché è separato dallo schema?**

*Risposta modello:* Contiene dati di esempio (utenti demo, esercizi precaricati, programmi tipo) usati per popolare il database in fase di sviluppo e test, separati dallo schema (`pforce_schema_v2.sql`) e dai trigger (`pforce_triggers.sql`) per mantenere ciascun file con una responsabilità singola: struttura, comportamento, dati. Questo permette anche di rigenerare un ambiente di test pulito eseguendo schema + trigger senza seed, o con seed diversi per scenari diversi.

*Approfondimento:* Come garantireste che i seed restino coerenti con eventuali modifiche allo schema nel tempo (es. nuove colonne NOT NULL)?

---

**Q32. Quali vincoli di validazione sono duplicati tra Validator C++ e trigger SQLite, e perché questa ridondanza è accettabile?**

*Risposta modello:* Ad esempio il formato email è verificato sia da `Validator` in C++ (con un controllo regex o simile, per dare feedback immediato e leggero senza I/O) sia dal trigger `trg_utenti_before_insert_email` lato DB. È accettabile perché il C++ offre UX rapida e messaggi precisi, mentre il DB garantisce che il vincolo sia rispettato anche in scenari non previsti dal Controller (accesso diretto, bug futuri, migrazione dati).

*Approfondimento:* Come evitereste che le due implementazioni (regex C++ e pattern SQL) divergano nel tempo?

---

## Sezione 4 — Sicurezza (Q33–Q40)

**Q33. Come vengono memorizzate le password in P-Force? Descrivete l'algoritmo nel dettaglio.**

*Risposta modello:* Le password non sono mai salvate in chiaro. Si usa PBKDF2-HMAC-SHA256 tramite OpenSSL, con un salt casuale di 16 byte generato con `RAND_bytes` per ogni utente e 600.000 iterazioni, un numero scelto per rendere computazionalmente costoso un attacco a forza bruta pur restando accettabile per la UX di login. Il risultato è serializzato in un formato auto-descrittivo: `"PBKDF2$SHA256$600000$<salt_base64>$<hash_base64>"`, che incorpora anche il numero di iterazioni usate, permettendo upgrade futuri senza ambiguità.

*Approfondimento:* Perché 600.000 iterazioni e non un numero fisso "a caso"? Come si sceglie questo parametro in base alle raccomandazioni OWASP?

---

**Q34. Cos'è il "rehash silenzioso" e quando viene attivato?**

*Risposta modello:* Dopo un login riuscito, `SessionManager` verifica se il numero di iterazioni con cui è stata salvata la password è inferiore allo standard corrente (`PasswordHasher::needsRehash()`). Se sì, ricalcola l'hash con i parametri aggiornati usando la password in chiaro appena verificata (che si ha disponibile solo in quell'istante) e aggiorna silenziosamente il DB, senza richiedere nulla all'utente. Questo permette di alzare gradualmente lo standard di sicurezza su tutta la base utenti nel tempo, senza forzare un reset password collettivo.

*Approfondimento:* Perché questa operazione è marcata `noexcept` e non blocca il login in caso di errore?

---

**Q35. Come è implementato il meccanismo di lockout contro attacchi a forza bruta?**

*Risposta modello:* `SessionManager` mantiene un contatore di tentativi falliti (`m_failedAttempts`) e, superata una soglia (`MAX_FAILED_ATTEMPTS`), imposta `m_lockoutUntil` a un timestamp futuro. La verifica di lockout (`checkLockout()`) avviene PRIMA di qualsiasi query al DB, per evitare I/O inutile e ridurre la superficie di un attacco a forza bruta anche dal punto di vista del carico sul database. Un login riuscito resetta il contatore.

*Approfondimento:* Questo lockout è per IP, per account o globale nel processo? Quali sono i rischi di un lockout per-account in termini di Denial of Service contro un utente specifico?

---

**Q36. Perché distinguete esplicitamente "credenziali errate" da "account disabilitato" nei messaggi di errore?**

*Risposta modello:* In realtà la query `SQL_FIND_BY_EMAIL` (senza filtro `attivo=1`) è usata appositamente per dare un messaggio chiaro "account disabilitato, contatta l'amministratore" distinto da "credenziali errate" — ma solo dopo aver verificato che l'email esiste. Va però notato che questa distinzione va bilanciata contro il rischio di "user enumeration": rivelare se un'email esiste o meno può essere sfruttato da un attaccante. Nel nostro caso la scelta privilegia l'usabilità per un'applicazione interna a una palestra, dove questo rischio è ritenuto accettabile.

*Approfondimento:* In un contesto a rischio più alto (es. servizio finanziario), come modifichereste questo comportamento per prevenire enumeration?

---

**Q37. Come evitate che la password in chiaro resti in memoria più del necessario?**

*Risposta modello:* La password in chiaro viene mantenuta in un `std::string` locale solo per il tempo necessario alla verifica PBKDF2 (e all'eventuale rehash), e non viene mai copiata in nessun attributo persistente della classe né in `UserSession`. Uscendo dallo scope della funzione, la stringa viene distrutta.

*Approfondimento:* `std::string` garantisce realmente che la memoria venga azzerata alla distruzione? Cosa servirebbe per una garanzia più forte (es. `secure_string`, `explicit_bzero`)?

---

**Q38. Come prevenite SQL Injection nel progetto? Fate un esempio di query vulnerabile e la sua versione sicura.**

*Risposta modello:* Tutte le query usano parametri bindati tramite l'API SQLite (`sqlite3_bind_*`), mai concatenazione di stringhe contenenti input utente. Esempio vulnerabile: `"SELECT * FROM utenti WHERE email = '" + email + "'"`, sfruttabile con un input come `' OR '1'='1`. Versione sicura: `"SELECT * FROM utenti WHERE email = ?"` con `email` bindato come parametro tramite `DatabaseManager`. Questo è anche un criterio di verifica esplicito nel piano di test (RNF-02: "nessuna query SQL concatenata").

*Approfondimento:* Come testereste automaticamente, in CI, che nessuna query nel codebase usi concatenazione diretta di input utente?

---

**Q39. Quali controlli di sicurezza sono applicati al livello RBAC (Role-Based Access Control)?**

*Risposta modello:* L'autorizzazione per ruolo è incorporata direttamente nelle clausole `WHERE` delle query, non come filtro post-fetch: ad esempio un Trainer può leggere solo i feedback sui propri programmi perché la query stessa filtra per `id_trainer = sessione_corrente`, non perché si scartano risultati dopo averli letti dal DB. Il controllo amministrativo usa un metodo centralizzato `SessionManager::isAdmin()`, evitando inferenze negative sparse nel codice (es. `if (ruolo != "cliente" && ruolo != "trainer")`) che sarebbero fragili a future aggiunte di ruoli.

*Approfondimento:* Perché il filtro RBAC nella query SQL è più sicuro del filtro post-fetch in C++? Cosa potrebbe succedere con un filtro post-fetch e un bug di paginazione?

---

**Q40. Come gestireste un audit trail degli accessi, e cosa viene effettivamente loggato in P-Force?**

*Risposta modello:* `SessionManager` registra tramite `Logger` ogni evento di autenticazione rilevante: login riusciti, login falliti (con motivo: password errata, account disabilitato, lockout), logout, e gli eventi di rehash. I log non contengono mai la password in chiaro né l'hash completo, solo identificatori come email ed esito, sufficienti per analisi forense senza esporre segreti.

*Approfondimento:* Dove e per quanto tempo andrebbero conservati questi log per essere utili in caso di incidente di sicurezza, e quali implicazioni privacy comporta?

---

## Sezione 5 — GUI, frontend e qualità (Q41–Q50)

**Q41. Perché la GUI è in HTML/CSS/JS e non in una libreria desktop nativa C++ (Qt, GTK)?**

*Risposta modello:* La scelta consente di mantenere il backend C++ puro (logica + persistenza) completamente disaccoppiato dalla presentazione, in coerenza con la futura migrazione a architettura client-server (EXT-01): un frontend web è già il primo passo verso una SPA che parlerà con un backend REST. Inoltre permette di sfruttare librerie JS mature (Chart.js, jsPDF) senza dover reinventare componenti grafici complessi in C++.

*Approfondimento:* Quale meccanismo di comunicazione locale (IPC, file system, futuro REST) collega oggi la View HTML al backend C++?

---

**Q42. Spiegate perché la generazione PDF è stata fatta client-side con jsPDF e non server-side in C++.**

*Risposta modello:* La generazione server-side richiederebbe integrare una libreria PDF nativa in C++ (es. libharu o PoDoFo), aggiungere un nuovo endpoint binario (`Content-Type: application/pdf`) e gestire lo streaming di byte attraverso i Controller — complessità non giustificata per un export su richiesta dell'utente già loggato. Con jsPDF il PDF è generato istantaneamente nel browser usando dati già recuperati per popolare la pagina (la stessa fonte usata da Chart.js), mantenendo il backend puro REST/JSON e i moduli JS come View-layer puro, senza logica di dominio.

*Approfondimento:* In quale scenario reale (citato nel codice) sarebbe invece preferibile l'opzione server-side, e quale libreria C++ consigliereste?

---

**Q43. Come è organizzato il design system CSS e perché `dashboard-cliente.css` è la "fonte di verità"?**

*Risposta modello:* Le CSS custom properties (variabili CSS) definite in `dashboard-cliente.css` — palette dark mode con accento rosso (`#0d0d0f` sfondo, `#e5162a` accento) — sono la fonte di verità del design system, riutilizzate da tutti gli altri fogli di stile (trainer, nutrizionista, admin, moduli come progress-charts) per garantire coerenza visiva senza duplicare valori hardcoded. Si usa la convenzione BEM per la nomenclatura delle classi, migliorando leggibilità e prevenendo collisioni di stile tra componenti.

*Approfondimento:* Come gestireste un cambio di tema (light mode) dato questo sistema di variabili centralizzate?

---

**Q44. Cosa intendete per "View-layer puro" nei moduli JS come `progress-charts.js` o `exercise-search.js`?**

*Risposta modello:* Questi moduli non contengono logica di dominio: non calcolano BMI, non validano regole di business, si limitano a recuperare dati già calcolati dal backend C++ e a presentarli (grafici, ricerca, filtri). Se il backend non è raggiungibile, ricadono su dati demo/statici predefiniti, ma anche questi sono puramente illustrativi e mai usati per calcoli autoritativi. Questo rispetta RNF-04: nessuna logica di business nella GUI.

*Approfondimento:* Come testereste che un modulo JS non stia "silenziosamente" duplicando una regola di business presente anche nel C++?

---

**Q45. Spiegate il meccanismo di comunicazione inter-modulo basato su `window.PForce*` e `pforce:*` custom events.**

*Risposta modello:* I moduli JS espongono API pubbliche tramite oggetti globali con prefisso `window.PForce*` (es. `window.PForceCharts`) per evitare collisioni di namespace, e comunicano in modo disaccoppiato tramite eventi custom DOM (`pforce:*`, es. `pforce:workout-completed`) anziché chiamate dirette tra moduli. Questo permette lazy initialization: un modulo si registra come listener e si attiva solo quando l'evento rilevante viene emesso, senza che i moduli debbano conoscersi a vicenda esplicitamente.

*Approfondimento:* Questo pattern è simile a un Observer/Event Bus lato backend? Quali sono i rischi di debug con un'architettura a eventi così disaccoppiata?

---

**Q46. Come è strutturato il piano di test e quali livelli copre?**

*Risposta modello:* Il piano di test copre cinque livelli: database (vincoli e trigger SQLite), backend (Model/Service/Controller C++17), frontend (HTML/CSS/JS), autenticazione, e workflow end-to-end. Ogni caso di test specifica obiettivo, input e output atteso, in coerenza con l'architettura a difesa multilivello. Ad esempio i test DB (DB-01...DB-12) verificano specificamente che i trigger blocchino correttamente le violazioni di business rule, mentre i test BE (BE-01...) verificano la robustezza del `DatabaseManager` e la corretta propagazione delle eccezioni.

*Approfondimento:* Quale framework di test C++ avete scelto (Catch2, Google Test) e perché, dato il target `pforce_tests` separato?

---

**Q47. Cosa verifica nello specifico il test BE-03 sulla mappatura degli errori dei trigger?**

*Risposta modello:* Verifica che, a fronte di un INSERT che genera l'errore `EMAIL_GIA_REGISTRATA` a livello DB, l'eccezione C++ catturata abbia `triggerCode() == "EMAIL_GIA_REGISTRATA"` e che `AppException` la traduca in un messaggio utente leggibile, non nel testo tecnico grezzo restituito da SQLite. È un test cruciale perché valida l'intera catena difesa-in-profondità: dal trigger SQL fino al messaggio mostrato in UI.

*Approfondimento:* Come testereste un codice trigger non ancora mappato in `AppException`, per garantire un fallback "graceful" anziché un crash o un messaggio criptico?

---

**Q48. Quali requisiti non funzionali (RNF) avete reso misurabili, e perché è importante farlo in un progetto universitario?**

*Risposta modello:* Ad esempio RNF-01 (performance, query entro 500ms verificabili con `EXPLAIN QUERY PLAN`), RNF-02 (sicurezza, verificabile controllando assenza di password in chiaro e di query concatenate), RNF-04 (manutenibilità, verificabile con code review su `sqlite3.h`), RNF-11 (GDPR, supportato dal meccanismo `attivo=0`). Renderli misurabili evita che un RNF resti una dichiarazione vaga ("il sistema deve essere sicuro") non verificabile in sede di collaudo, e dimostra maturità ingegneristica nella stesura dei requisiti.

*Approfondimento:* Quale RNF ritenete più difficile da verificare oggettivamente, e perché?

---

**Q49. Cosa è scaffolded ma esplicitamente fuori scope nella v1.0, e come lo comunicate in modo trasparente?**

*Risposta modello:* L'Admin (RF-17: gestione utenti, disabilitazione account, reset password) è documentato come EXT-09, fuori scope v1.0 ma architetturalmente predisposto: esiste già una classe `Admin` scaffold e una dashboard admin HTML/CSS/JS con un banner visibile che dichiara esplicitamente lo scope limitato, per evitare che in sede di demo si crei l'impressione che la funzionalità sia completa quando in realtà è solo strutturalmente prevista per la v2.0.

*Approfondimento:* Come distinguete in fase di valutazione un "non implementato" onestamente dichiarato da una funzionalità che sembra completa ma non lo è?

---

**Q50. Se doveste indicare le tre estensioni più rilevanti per dimostrare maturità progettuale oltre il programma del corso, quali scegliereste e perché?**

*Risposta modello:* (1) L'uso sistematico di classi e oggetti in C++ con una gerarchia OOP corretta e revisionata secondo principi SOLID, oltre la semplice sintassi del corso. (2) La progettazione esplicita per una futura architettura client-server, con Model disaccoppiati dalla persistenza concreta. (3) L'integrazione reale con un DBMS (SQLite) tramite query parametrizzate, trigger e transazioni atomiche, anziché una persistenza in-memory o su file di testo. Questi tre punti corrispondono esattamente alle aree di premialità indicate dal corso per estensioni non trattate a lezione.

*Approfondimento:* Quale di queste tre estensioni richiederebbe il maggior sforzo di refactoring se il progetto dovesse essere effettivamente messo in produzione, e perché?

---

## Note per il candidato

Durante la discussione orale, la commissione tende a seguire il filo "perché", non solo "cosa": per ogni risposta tecnica è utile avere pronto un confronto con l'alternativa scartata (es. "perché SQLite e non un ORM", "perché trigger e non solo C++", "perché PBKDF2 e non bcrypt"). I documenti di progetto (`P-Force_OOP_Review_v2.0`, `P-Force_Piano_di_Test_v1_0`, `P-Force_Revisione_Requisiti_v1.1`) contengono già le motivazioni esplicite dietro le scelte principali: vale la pena rileggerli prima della discussione per avere citazioni precise pronte all'uso.
