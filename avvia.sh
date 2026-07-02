#!/usr/bin/env bash
# =============================================================================
#  P-FORCE  |  Digital Gym Platform
#  File     : avvia.sh
#  Ruolo    : Script di avvio rapido per Linux/macOS. Esegue in sequenza:
#               1. Verifica dipendenze di sistema (cmake, compilatore, sqlite3/openssl dev)
#               2. Configurazione CMake (solo se build/ non esiste già)
#               3. Compilazione (pforce_core + pforce + pforce_tests)
#               4. Esecuzione dei test (ctest) — non bloccante, solo report
#               5. Avvio del server HTTP su http://localhost:8080
#
#  Uso:
#    chmod +x avvia.sh
#    ./avvia.sh                  # porta default 8080
#    ./avvia.sh 9000             # porta custom
#    ./avvia.sh --skip-tests     # salta il passo ctest (build più veloce)
#    ./avvia.sh --rebuild        # forza una ricompilazione pulita (rm -rf build)
#
#  Progetto Universitario — Anno Accademico 2024/2025
# =============================================================================

set -e  # interrompe lo script al primo comando fallito (fail-fast)

# -----------------------------------------------------------------------------
# Colori per output leggibile (dark mode friendly, coerente con lo stile
# del progetto: dettagli in rosso)
# -----------------------------------------------------------------------------
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BOLD='\033[1m'
NC='\033[0m' # No Color

log()  { echo -e "${BOLD}[P-Force]${NC} $1"; }
ok()   { echo -e "${GREEN}✓${NC} $1"; }
warn() { echo -e "${YELLOW}⚠${NC}  $1"; }
err()  { echo -e "${RED}✗${NC} $1"; }

# -----------------------------------------------------------------------------
# Parsing argomenti
# -----------------------------------------------------------------------------
PORT=8080
SKIP_TESTS=0
FORCE_REBUILD=0

for arg in "$@"; do
    case "$arg" in
        --skip-tests) SKIP_TESTS=1 ;;
        --rebuild)    FORCE_REBUILD=1 ;;
        [0-9]*)       PORT="$arg" ;;
        *) warn "Argomento non riconosciuto: $arg (ignorato)" ;;
    esac
done

# -----------------------------------------------------------------------------
# 0. Ci si assicura di essere nella root del repository (dove sta questo file)
# -----------------------------------------------------------------------------
cd "$(dirname "${BASH_SOURCE[0]}")"

if [ ! -f "CMakeLists.txt" ]; then
    err "CMakeLists.txt non trovato. Esegui questo script dalla root del progetto P-Force."
    exit 1
fi

# -----------------------------------------------------------------------------
# 1. Verifica dipendenze di sistema
# -----------------------------------------------------------------------------
log "Verifico le dipendenze di sistema..."

MISSING=()
command -v cmake  >/dev/null 2>&1 || MISSING+=("cmake")
command -v g++    >/dev/null 2>&1 || command -v clang++ >/dev/null 2>&1 || MISSING+=("g++ o clang++")

# Header di sviluppo (non binari): verifichiamo cercando i file più comuni
if ! find /usr/include /usr/local/include -maxdepth 2 -iname "sqlite3.h" 2>/dev/null | grep -q .; then
    MISSING+=("libsqlite3-dev")
fi
if ! find /usr/include /usr/local/include -maxdepth 2 -iname "evp.h" -path "*openssl*" 2>/dev/null | grep -q .; then
    MISSING+=("libssl-dev")
fi

if [ ${#MISSING[@]} -ne 0 ]; then
    err "Dipendenze mancanti: ${MISSING[*]}"
    echo ""
    echo "Su Debian/Ubuntu, installale con:"
    echo "  sudo apt install cmake build-essential libsqlite3-dev libssl-dev"
    echo ""
    echo "Su macOS (Homebrew):"
    echo "  brew install cmake sqlite openssl"
    exit 1
fi
ok "Tutte le dipendenze di sistema sono presenti."

# -----------------------------------------------------------------------------
# 2. Configurazione CMake
# -----------------------------------------------------------------------------
if [ "$FORCE_REBUILD" -eq 1 ] && [ -d "build" ]; then
    log "Rebuild forzato: rimuovo build/ esistente..."
    rm -rf build
fi

# LC_ALL=C.UTF-8: alcuni ambienti containerizzati hanno una locale non-UTF8
# che fa fallire l'estrazione degli archivi scaricati da FetchContent
# (GoogleTest, cpp-httplib). Impostarla qui evita il problema a monte.
export LC_ALL=C.UTF-8
export LANG=C.UTF-8

if [ ! -d "build" ]; then
    log "Prima configurazione: scarico GoogleTest e cpp-httplib (richiede internet)..."
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
    ok "Configurazione completata."
else
    log "Cartella build/ già presente, salto la configurazione (usa --rebuild per forzarla)."
fi

# -----------------------------------------------------------------------------
# 3. Compilazione
# -----------------------------------------------------------------------------
NPROC=$(command -v nproc >/dev/null 2>&1 && nproc || echo 4)
log "Compilazione in corso (-j$NPROC)..."
if cmake --build build -j"$NPROC"; then
    ok "Build completata: pforce_core, pforce, pforce_tests."
else
    err "Build fallita. Controlla l'output sopra per il primo errore di compilazione."
    exit 1
fi

# -----------------------------------------------------------------------------
# 4. Test (non bloccante: un test fallito avvisa ma non impedisce l'avvio)
# -----------------------------------------------------------------------------
if [ "$SKIP_TESTS" -eq 0 ]; then
    log "Eseguo la suite di test (ctest)..."
    if (cd build && ctest --output-on-failure); then
        ok "Tutti i test sono passati."
    else
        warn "Alcuni test sono falliti — il server verrà avviato comunque."
        warn "Controlla l'output sopra per i dettagli, o rilancia con --skip-tests per saltare questo passo."
    fi
else
    log "Test saltati (--skip-tests)."
fi

# -----------------------------------------------------------------------------
# 5. Avvio del server
# -----------------------------------------------------------------------------
DB_PATH="pforce.sqlite"
SCHEMA_PATH="database/pforce_schema_v2.sql"

echo ""
log "Avvio del server P-Force sulla porta $PORT..."
log "Database: $DB_PATH  (creato automaticamente se non esiste)"
log "Apri il browser su: ${BOLD}http://localhost:$PORT/login.html${NC}"
echo ""
warn "Nota: SessionManager supporta UNA sola sessione attiva per processo"
warn "(server locale mono-utente, non multi-client concorrente — vedi src/main.cpp)."
echo ""
log "Premi Ctrl+C per fermare il server."
echo ""

exec ./build/pforce "$DB_PATH" "$SCHEMA_PATH" "$PORT"
