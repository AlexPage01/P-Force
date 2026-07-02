@echo off
REM =============================================================================
REM  P-FORCE  |  Digital Gym Platform
REM  File     : avvia.bat
REM  Ruolo    : Script di avvio rapido per Windows. Esegue in sequenza:
REM               1. Verifica presenza di cmake
REM               2. Configurazione CMake (solo se build\ non esiste gia')
REM               3. Compilazione (pforce_core + pforce + pforce_tests)
REM               4. Esecuzione dei test (ctest) - non bloccante
REM               5. Avvio del server HTTP su http://localhost:8080
REM
REM  Prerequisiti: Visual Studio 2022 (o Build Tools) con workload C++,
REM  CMake, e le dipendenze SQLite3/OpenSSL (consigliato: vcpkg).
REM
REM  Uso:
REM    avvia.bat                 (porta default 8080)
REM    avvia.bat 9000             (porta custom)
REM    avvia.bat --skip-tests
REM    avvia.bat --rebuild
REM
REM  Progetto Universitario - Anno Accademico 2024/2025
REM =============================================================================

setlocal enabledelayedexpansion
cd /d "%~dp0"

if not exist "CMakeLists.txt" (
    echo [ERRORE] CMakeLists.txt non trovato. Esegui questo script dalla root del progetto P-Force.
    exit /b 1
)

REM -----------------------------------------------------------------------
REM Parsing argomenti
REM -----------------------------------------------------------------------
set PORT=8080
set SKIP_TESTS=0
set FORCE_REBUILD=0

for %%A in (%*) do (
    if "%%A"=="--skip-tests" set SKIP_TESTS=1
    if "%%A"=="--rebuild" set FORCE_REBUILD=1
    echo %%A| findstr /r "^[0-9][0-9]*$" >nul && set PORT=%%A
)

REM -----------------------------------------------------------------------
REM 1. Verifica cmake
REM -----------------------------------------------------------------------
echo [P-Force] Verifico le dipendenze di sistema...
where cmake >nul 2>&1
if errorlevel 1 (
    echo [ERRORE] cmake non trovato nel PATH.
    echo Installa CMake da https://cmake.org/download/ oppure con winget:
    echo   winget install Kitware.CMake
    exit /b 1
)
echo [OK] cmake trovato.
echo.
echo [NOTA] Questo script non verifica automaticamente SQLite3/OpenSSL:
echo        se la configurazione fallisce sotto, installa le dipendenze
echo        con vcpkg:
echo          vcpkg install sqlite3 openssl
echo        e riconfigura con:
echo          cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=[vcpkg]/scripts/buildsystems/vcpkg.cmake
echo.

REM -----------------------------------------------------------------------
REM 2. Configurazione CMake
REM -----------------------------------------------------------------------
if "%FORCE_REBUILD%"=="1" if exist build (
    echo [P-Force] Rebuild forzato: rimuovo build\ esistente...
    rmdir /s /q build
)

if not exist build (
    echo [P-Force] Prima configurazione: scarico GoogleTest e cpp-httplib ^(richiede internet^)...
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
    if errorlevel 1 (
        echo [ERRORE] Configurazione CMake fallita. Controlla l'output sopra.
        exit /b 1
    )
    echo [OK] Configurazione completata.
) else (
    echo [P-Force] Cartella build\ gia' presente, salto la configurazione ^(usa --rebuild per forzarla^).
)

REM -----------------------------------------------------------------------
REM 3. Compilazione
REM -----------------------------------------------------------------------
echo [P-Force] Compilazione in corso...
cmake --build build --config Debug
if errorlevel 1 (
    echo [ERRORE] Build fallita. Controlla l'output sopra per il primo errore di compilazione.
    exit /b 1
)
echo [OK] Build completata: pforce_core, pforce, pforce_tests.

REM -----------------------------------------------------------------------
REM 4. Test (non bloccante)
REM -----------------------------------------------------------------------
if "%SKIP_TESTS%"=="0" (
    echo [P-Force] Eseguo la suite di test ^(ctest^)...
    pushd build
    ctest -C Debug --output-on-failure
    if errorlevel 1 (
        echo [ATTENZIONE] Alcuni test sono falliti - il server verra' avviato comunque.
    ) else (
        echo [OK] Tutti i test sono passati.
    )
    popd
) else (
    echo [P-Force] Test saltati ^(--skip-tests^).
)

REM -----------------------------------------------------------------------
REM 5. Avvio del server
REM -----------------------------------------------------------------------
set DB_PATH=pforce.sqlite
set SCHEMA_PATH=database\pforce_schema_v2.sql

echo.
echo [P-Force] Avvio del server sulla porta %PORT%...
echo [P-Force] Database: %DB_PATH% ^(creato automaticamente se non esiste^)
echo [P-Force] Apri il browser su: http://localhost:%PORT%/login.html
echo.
echo [NOTA] SessionManager supporta UNA sola sessione attiva per processo
echo        ^(server locale mono-utente, non multi-client concorrente^).
echo.
echo [P-Force] Premi Ctrl+C per fermare il server.
echo.

REM L'eseguibile su Windows con generatori multi-config (Visual Studio)
REM finisce tipicamente in build\Debug\pforce.exe; con altri generatori
REM (es. Ninja) in build\pforce.exe. Proviamo entrambi i percorsi.
if exist build\Debug\pforce.exe (
    build\Debug\pforce.exe %DB_PATH% %SCHEMA_PATH% %PORT%
) else (
    build\pforce.exe %DB_PATH% %SCHEMA_PATH% %PORT%
)

endlocal
