// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : tests/test_database_integration.cpp
//  Ruolo    : Test di integrazione DB (GoogleTest) contro schema e trigger
//             REALI (non mock), caricati in un file SQLite temporaneo per
//             ogni test — coerente con l'approccio già usato per validare
//             ProgressController durante la Fase 2 di riorganizzazione.
//
//  AGGIUNTA: copre una parte dei 46 casi documentati in
//  P-Force_Piano_di_Test_v1_0.docx (BE-01..11, DB-01..12, FE-01..8,
//  AUTH-01..8, WF-01..7). I casi FE-* e WF-* richiedono un browser reale o
//  scenari multi-attore end-to-end e NON sono automatizzabili in GoogleTest:
//  restano test manuali/di accettazione. Questo file copre il sottoinsieme
//  DB-*/BE-* effettivamente automatizzabile a livello di unit/integration
//  test C++.
//
//  Casi coperti in questo file:
//    BE-01 — apertura DB + PRAGMA foreign_keys=ON
//    BE-02 — path DB non scrivibile → eccezione, nessun crash
//    BE-03 — DatabaseConstraintException::triggerCode() mappa EMAIL_GIA_REGISTRATA
//    BE-04 — Validator rifiuta input vuoto prima di interrogare il DB
//    DB-01 — trigger email duplicata case-insensitive
//    DB-05 — vincolo massa magra <= peso (trg_progressi)
//    DB-06 — data misurazione futura rifiutata
//    DB-10 — BMI calcolato dal trigger AFTER INSERT, non da C++
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include <gtest/gtest.h>

#include "../database/DatabaseManager.h"
#include "../utils/AppException.h"
#include "../utils/Validator.h"

#include <cstdio>
#include <fstream>
#include <sstream>

using namespace pforce;

namespace {

/**
 * @brief Fixture che crea un DB SQLite temporaneo, carica schema E trigger
 *        reali dal filesystem del progetto, e lo elimina a fine test.
 *
 * Percorsi relativi alla working directory di pforce_tests (root del
 * repository, dove CMake posiziona l'eseguibile — vedi CMakeLists.txt).
 */
class DatabaseIntegrationTest : public ::testing::Test {
protected:
    std::string dbPath;
    std::unique_ptr<DatabaseManager> db;

    void SetUp() override {
        dbPath = "test_pforce_" + std::to_string(::testing::UnitTest::GetInstance()
                     ->current_test_info()->line()) + ".sqlite";
        std::remove(dbPath.c_str());

        db = std::make_unique<DatabaseManager>(dbPath, "database/pforce_schema_v2.sql");

        std::ifstream triggerFile("database/pforce_triggers.sql");
        ASSERT_TRUE(triggerFile.is_open())
            << "database/pforce_triggers.sql non trovato — eseguire i test "
               "dalla root del repository.";
        std::ostringstream buf;
        buf << triggerFile.rdbuf();
        db->executeScript(buf.str());
    }

    void TearDown() override {
        db.reset();
        std::remove(dbPath.c_str());
    }

    /** @brief Inserisce un utente minimale valido, restituisce il suo id. */
    int64_t inserisciUtenteValido(const std::string& email, const std::string& username) {
        return db->insert(
            "INSERT INTO utenti (nome, cognome, username, email, password_hash, ruolo) "
            "VALUES ('Test', 'Utente', ?, ?, "
            "'x0000000000000000000000000000000', 'cliente')",
            { username, email });
    }
};

} // namespace anonimo


// =============================================================================
// BE-01 — Apertura DB + PRAGMA foreign_keys=ON
// =============================================================================

TEST_F(DatabaseIntegrationTest, BE01_ApreConnessioneEAttivaForeignKeys) {
    const Row row = db->queryOne("PRAGMA foreign_keys;");
    ASSERT_FALSE(row.empty());
    EXPECT_EQ(row.at("foreign_keys"), "1");
}

// =============================================================================
// BE-02 — Path DB non scrivibile: eccezione pulita, nessun crash
// =============================================================================

TEST(DatabaseManagerStandalone, BE02_PathNonValidoLanciaEccezionePulita) {
    EXPECT_THROW(
        { DatabaseManager bad("/percorso/sicuramente/inesistente/db.sqlite", ""); },
        DatabaseConnectionException);
}

// =============================================================================
// BE-03 — DatabaseConstraintException::triggerCode() mappa EMAIL_GIA_REGISTRATA
// =============================================================================

TEST_F(DatabaseIntegrationTest, BE03_TriggerCodeMappaEmailGiaRegistrata) {
    inserisciUtenteValido("duplicato@test.it", "utente1");

    bool caught = false;
    try {
        inserisciUtenteValido("duplicato@test.it", "utente2");
    } catch (const DatabaseConstraintException& ex) {
        caught = true;
        EXPECT_EQ(ex.triggerCode(), "EMAIL_GIA_REGISTRATA");

        // La traduzione in messaggio utente (Single Point of Truth in
        // AppException.cpp) deve produrre testo leggibile, non l'errore
        // tecnico grezzo di SQLite.
        const auto translated = makeConstraintException(ex.triggerCode(), "test");
        EXPECT_NE(translated.userMessage().find("email"), std::string::npos);
    }
    EXPECT_TRUE(caught) << "Ci si aspettava una DatabaseConstraintException";
}

// =============================================================================
// BE-04 — Validator rifiuta input vuoto PRIMA di interrogare il DB
// =============================================================================

TEST(ValidatorStandalone, BE04_RifiutaEmailVuotaSenzaQueryDb) {
    const auto result = Validator::validateEmail("");
    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.error.empty());
}

// =============================================================================
// DB-01 — Email duplicata rifiutata case-insensitive
// =============================================================================

TEST_F(DatabaseIntegrationTest, DB01_EmailDuplicataCaseInsensitive) {
    inserisciUtenteValido("mario@test.com", "mario1");

    EXPECT_THROW(
        inserisciUtenteValido("Mario@Test.com", "mario2"),
        DatabaseConstraintException);
}

// =============================================================================
// DB-05 — Massa magra non può superare il peso totale
// =============================================================================

TEST_F(DatabaseIntegrationTest, DB05_MassaMagraNonSuperaPesoTotale) {
    const int64_t idCliente = inserisciUtenteValido("cliente@test.it", "clienteTest");

    EXPECT_THROW(
        {
            (void)db->insert(
                "INSERT INTO progressi (id_utente, peso_kg, massa_magra_kg) VALUES (?, ?, ?)",
                { std::to_string(idCliente), "80", "90" });
        },
        DatabaseConstraintException);
}

// =============================================================================
// DB-06 — Data di misurazione futura rifiutata
// =============================================================================

TEST_F(DatabaseIntegrationTest, DB06_DataMisurazioneFuturaRifiutata) {
    const int64_t idCliente = inserisciUtenteValido("cliente2@test.it", "clienteTest2");

    EXPECT_THROW(
        {
            (void)db->insert(
                "INSERT INTO progressi (id_utente, data_misura, peso_kg) VALUES (?, ?, ?)",
                { std::to_string(idCliente), "2099-01-01", "75" });
        },
        DatabaseConstraintException);
}

// =============================================================================
// DB-10 — BMI calcolato dal trigger AFTER INSERT (non da C++)
// =============================================================================

TEST_F(DatabaseIntegrationTest, DB10_BmiCalcolatoDalTriggerNonDaCpp) {
    const int64_t idCliente = inserisciUtenteValido("cliente3@test.it", "clienteTest3");

    // Profilo con altezza, necessaria al trigger per calcolare il BMI.
    db->execute(
        "INSERT INTO profili_cliente (id_utente, altezza_cm) VALUES (?, ?)",
        { std::to_string(idCliente), "180" });

    const int64_t idProgresso = db->insert(
        "INSERT INTO progressi (id_utente, peso_kg) VALUES (?, ?)",
        { std::to_string(idCliente), "81.0" });

    // Post-INSERT refetch: il BMI non è stato passato da C++, deve essere
    // stato popolato dal trigger trg_progressi_after_insert_bmi.
    const Row row = db->queryOne(
        "SELECT bmi FROM progressi WHERE id = ?", { std::to_string(idProgresso) });

    ASSERT_FALSE(row.empty());
    ASSERT_FALSE(row.at("bmi").empty()) << "Il trigger BMI non ha valorizzato il campo";

    const double bmi = std::stod(row.at("bmi"));
    // BMI atteso: 81.0 / 1.80^2 = 25.0
    EXPECT_NEAR(bmi, 25.0, 0.1);
}
