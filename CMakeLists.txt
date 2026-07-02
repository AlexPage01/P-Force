# =============================================================================
#  P-FORCE  |  Digital Gym Platform
#  File     : CMakeLists.txt
#  Ruolo    : Build system del progetto. Definisce 3 target come da
#             architettura originale del progetto:
#
#               pforce_core   — libreria statica: models/ + services/ +
#                                utils/ + database/ (tutta la business logic,
#                                nessun entry point)
#               pforce        — eseguibile finale. RIMANDATO: richiede
#                                main.cpp e un layer HTTP che mappi gli
#                                endpoint /api/... attesi dal frontend
#                                (gui/*.js) sui Controller. Nessuno dei due
#                                esiste ancora nel codice sorgente — vedi
#                                nota in fondo a questo file. Il target è
#                                dichiarato ma escluso dalla build di default
#                                (EXCLUDE_FROM_ALL) per evitare un fallimento
#                                di configurazione su un file inesistente.
#               pforce_tests  — eseguibile di test (GoogleTest via
#                                FetchContent). Attualmente copre solo
#                                PasswordHasher; i 40 casi del Piano di Test
#                                restano da tradurre in test GoogleTest.
#
#  Standard    : C++17
#  Dipendenze  : SQLite3 (sviluppo: libsqlite3-dev / apt, o vcpkg su Windows)
#                OpenSSL  (sviluppo: libssl-dev / apt, o vcpkg su Windows)
#                GoogleTest (scaricato automaticamente da CMake via
#                FetchContent alla prima configurazione — richiede rete)
#
#  Uso in VS Code:
#    1. Installare l'estensione "CMake Tools" (ms-vscode.cmake-tools)
#    2. Aprire la cartella del progetto, VS Code rileva CMakeLists.txt
#    3. "CMake: Configure" poi "CMake: Build" (oppure F7)
#    4. Target di default: pforce_core, pforce_tests
#
#  Progetto Universitario — Anno Accademico 2024/2025
# =============================================================================

cmake_minimum_required(VERSION 3.20)

project(PForce
    VERSION     1.0.0
    DESCRIPTION "P-Force — Digital Gym Platform (progetto universitario)"
    LANGUAGES   CXX
)

# -----------------------------------------------------------------------------
# Standard C++17 obbligatorio, nessuna estensione compilatore-specifica
# (coerente con l'uso di std::optional, std::string_view, [[nodiscard]]
# già presenti in tutto il codebase).
# -----------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compilation database (compile_commands.json) — utile per clangd/IntelliSense
# in VS Code e per strumenti di analisi statica.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Se non specificata, build di sviluppo con simboli di debug.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

# -----------------------------------------------------------------------------
# Dipendenze esterne
# -----------------------------------------------------------------------------
find_package(SQLite3 REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

# =============================================================================
# TARGET 1 — pforce_core (libreria statica)
#
# Contiene tutta la business logic: entità di dominio (models/), Controller
# (services/), infrastruttura trasversale (utils/) e layer DAO (database/).
# Nessun main(): è pensata per essere linkata sia dall'eseguibile finale
# (pforce, quando esisterà) sia dai test (pforce_tests).
# =============================================================================

file(GLOB PFORCE_CORE_SOURCES
    CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/models/*.cpp"
    "${CMAKE_SOURCE_DIR}/services/*.cpp"
    "${CMAKE_SOURCE_DIR}/utils/*.cpp"
    "${CMAKE_SOURCE_DIR}/database/*.cpp"
)

add_library(pforce_core STATIC ${PFORCE_CORE_SOURCES})

target_include_directories(pforce_core
    PUBLIC
        "${CMAKE_SOURCE_DIR}"
)

target_link_libraries(pforce_core
    PUBLIC
        SQLite::SQLite3
        OpenSSL::Crypto
)

target_compile_options(pforce_core
    PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra>
        $<$<CXX_COMPILER_ID:MSVC>:/W4>
)

# =============================================================================
# TARGET 2 — pforce (eseguibile finale)
#
# AGGIORNAMENTO: main.cpp e il layer HTTP sono stati implementati (vedi
# src/main.cpp). Il target, prima dichiarato solo in commento, è ora
# attivo. cpp-httplib (header-only, MIT license) è scaricato via
# FetchContent alla prima configurazione.
#
# Copertura endpoint: 10 dei 30 endpoint attesi da gui/*.js sono cablati in
# questa fase (vedi commento in testa a src/main.cpp per l'elenco completo
# di cosa manca — stesso pattern, aggiungibile incrementalmente).
# =============================================================================

include(FetchContent)
FetchContent_Declare(
    httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.18.5.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(httplib)

add_executable(pforce src/main.cpp)

target_link_libraries(pforce
    PRIVATE
        pforce_core
        httplib::httplib
)

target_compile_options(pforce
    PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra>
)

# =============================================================================
# TARGET 3 — pforce_tests (eseguibile di test — GoogleTest)
#
# GoogleTest scaricato automaticamente via FetchContent alla prima
# configurazione (richiede connessione di rete). Se il progetto deve
# compilare offline, sostituire con una copia locale di googletest/ e
# find_package(GTest REQUIRED) al suo posto.
# =============================================================================

option(PFORCE_BUILD_TESTS "Compila il target pforce_tests" ON)

if(PFORCE_BUILD_TESTS)
    enable_testing()

    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    # Su Windows forza runtime CRT dinamico coerente con pforce_core
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    file(GLOB PFORCE_TEST_SOURCES
        CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/tests/*.cpp"
    )

    add_executable(pforce_tests ${PFORCE_TEST_SOURCES})

    target_link_libraries(pforce_tests
        PRIVATE
            pforce_core
            GTest::gtest_main
    )

    target_compile_options(pforce_tests
        PRIVATE
            $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra>
    )

    include(GoogleTest)
    gtest_discover_tests(pforce_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()

# =============================================================================
# RIEPILOGO STATO BUILD (stampato a ogni "cmake configure")
# =============================================================================

message(STATUS "")
message(STATUS "===== P-Force build configuration =====")
message(STATUS "  pforce_core   : ATTIVO  (${CMAKE_SOURCE_DIR}/{models,services,utils,database})")
message(STATUS "  pforce        : ATTIVO  (src/main.cpp, 10/30 endpoint cablati)")
message(STATUS "  pforce_tests  : ATTIVO  (PasswordHasher + Json, 40 casi Piano di Test da tradurre)")
message(STATUS "=========================================")
message(STATUS "")
