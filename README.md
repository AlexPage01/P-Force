<<<<<<< HEAD
# P-Force — Digital Gym Platform

Progetto universitario A.A. 2024/2025. Piattaforma di gestione palestra e
nutrizione, backend C++17 / SQLite con architettura MVC, frontend HTML/CSS/JS.

## Struttura del repository

```
database/   Schema SQL (v2, attivo), trigger, seed, layer DAO (DatabaseManager)
models/     Entità di dominio (Model)
services/   Controller applicativi + gestione sessione (Controller)
utils/      Infrastruttura trasversale: logging, validazione, eccezioni, hashing
gui/        Frontend HTML/CSS/JS (View)
tests/      Test unitari (GoogleTest)
docs/       Documentazione di progetto (analisi, design, revisioni, piano di test)
obsolete/   File superati, mantenuti solo per riferimento storico
tools/      Script di generazione interni al workflow di sviluppo
```

## Build (VS Code)

1. Installare l'estensione **CMake Tools** (`ms-vscode.cmake-tools`)
2. Dipendenze di sistema: `libsqlite3-dev`, `libssl-dev` (su Debian/Ubuntu:
   `sudo apt install libsqlite3-dev libssl-dev`)
3. Aprire la cartella del progetto — VS Code rileva `CMakeLists.txt`
4. **CMake: Configure**, poi **CMake: Build** (o tasto `F7`)
5. Eseguire i test: **CMake: Run Tests**, oppure da terminale:
   ```
   cd build && ctest --output-on-failure
   ```

Target disponibili: `pforce_core` (libreria statica, business logic),
`pforce_tests` (test GoogleTest). Il terzo target previsto dall'architettura,
`pforce` (eseguibile finale), è documentato ma non ancora attivabile — vedi
sotto.

## Stato del progetto

Build completa verificata da zero (`rm -rf build && cmake && cmake --build`):
- `pforce_core` (25 file `.cpp`, inclusi `ProgressController` e `Json`): 0 errori, 0 warning
- `pforce` (server HTTP, 10/30 endpoint cablati): 0 errori, 0 warning, testato end-to-end con `curl` reale
- `pforce_tests`: **15/15 test superati** via `ctest` (7 `PasswordHasher`, 8 `DatabaseIntegrationTest` su schema/trigger reali)

**Completato in questa fase (vedi commenti nei file per il dettaglio):**
- `ProgressController.h/.cpp` — implementato da zero (era solo citato nel Piano di Test), verificato con query SQL reali contro lo schema
- `src/main.cpp` + `utils/Json.h/.cpp` — server HTTP con 10 endpoint funzionanti end-to-end (auth, progressi, feedback, workout, admin); i restanti 20 seguono lo stesso pattern documentato in testa a `main.cpp`
- `tests/test_database_integration.cpp` — 8 nuovi test su schema/trigger reali (BE-01/02/03/04, DB-01/05/06/10)

**Bug reali trovati e corretti eseguendo il codice** (non rilevabili dalla sola compilazione):
- `utenti` non aveva la colonna `username`, usata ovunque nel C++ e nel frontend → aggiunta allo schema e al seed
- CHECK constraint su `data_nascita` con `date('now')` → SQLite vieta funzioni non deterministiche nei CHECK → spostato in trigger dedicato
- `SessionManager::instance().init(db)` non veniva mai chiamato in `main.cpp` → aggiunto
- `throwMappedException` classificava male gli errori dei trigger (`RAISE(ABORT,...)` produce `SQLITE_CONSTRAINT`, non `SQLITE_ERROR` come assunto) → `triggerCode()` era sempre vuoto → corretto l'ordine dei controlli

**Ancora aperto:**
- 20/30 endpoint HTTP (stesso pattern, elenco completo in `src/main.cpp`)
- 38/46 casi del Piano di Test non ancora automatizzati (i `FE-*`/`WF-*` richiedono browser/scenari multi-attore, non automatizzabili in GoogleTest)
- SessionManager resta un Singleton mono-sessione: il server HTTP non supporta utenti concorrenti (limite architetturale documentato in `main.cpp`)

## Correzioni applicate in fase di riorganizzazione

Durante la validazione tramite compilazione reale sono stati trovati e
corretti alcuni disallineamenti tra componenti del progetto (dettagli nei
commenti dei file interessati):

- `utils/PasswordHasher.h/.cpp` — ricostruito da zero: era referenziato da
  `AuthController`/`SessionManager` ma il file non esisteva.
- `database/DatabaseManager.h` — la gerarchia di eccezioni locale duplicava
  (con basi incompatibili) quella centralizzata in `utils/AppException.h`;
  unificata mantenendo invariati i nomi di classe già usati dai Controller.
- `utils/AppException.h/.cpp` — aggiunte `EntityNotFoundException`,
  `DuplicateEntryException` e le factory `makeAuthorizationException`,
  `makeAuthenticationException`, `makeAppException`, tutte già usate dai
  Controller ma mai dichiarate.
- `services/SessionManager.h` — aggiunto `currentSession()` come alias di
  `requireCurrentUser()`.
=======
# P-Force
Progetto universitario del corso di Informatica (ITPS) per un lavoro di Laboratorio di Programmazione.
>>>>>>> 45908c6e301a2c650e2e44797eff49b6a7ada582
