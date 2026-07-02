// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : tests/test_password_hasher.cpp
//  Ruolo    : Test unitari su utils/PasswordHasher (framework GoogleTest).
//
//  STATO: primo test reale del target pforce_tests. Copre solo
//  PasswordHasher perché è l'unico componente per cui è stata già
//  verificata manualmente la corrispondenza col caso BE-05 del Piano di
//  Test durante la Fase 2 di riorganizzazione.
//
//  I restanti 40 casi del Piano di Test (P-Force_Piano_di_Test_v1_0.docx)
//  NON sono ancora stati tradotti in test GoogleTest: è lavoro successivo,
//  intenzionalmente non generato qui per non eccedere lo scope della
//  riorganizzazione/CMakeLists richiesta in questa fase.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include <gtest/gtest.h>

#include "../utils/PasswordHasher.h"

using namespace pforce;

// -----------------------------------------------------------------------------
// BE-05a — Due hash della stessa password devono essere diversi (salt random)
// -----------------------------------------------------------------------------
TEST(PasswordHasher, HashIsSaltedAndNonDeterministic) {
    const HashResult h1 = PasswordHasher::hash("Test1234!");
    const HashResult h2 = PasswordHasher::hash("Test1234!");
    EXPECT_NE(h1.serialize(), h2.serialize());
}

// -----------------------------------------------------------------------------
// BE-05b — Il formato serializzato rispetta "PBKDF2$SHA256$<iter>$<salt>$<hash>"
// -----------------------------------------------------------------------------
TEST(PasswordHasher, SerializeFormatIsWellFormed) {
    const HashResult h = PasswordHasher::hash("Test1234!");
    const std::string serialized = h.serialize();

    EXPECT_EQ(serialized.substr(0, 14), "PBKDF2$SHA256$");
    EXPECT_EQ(std::count(serialized.begin(), serialized.end(), '$'), 4);
}

// -----------------------------------------------------------------------------
// BE-05c — verify() ritorna true con la password corretta
// -----------------------------------------------------------------------------
TEST(PasswordHasher, VerifySucceedsWithCorrectPassword) {
    const HashResult h = PasswordHasher::hash("Test1234!");
    EXPECT_TRUE(PasswordHasher::verify("Test1234!", h.serialize()));
}

// -----------------------------------------------------------------------------
// BE-05d — verify() ritorna false con una password errata
// -----------------------------------------------------------------------------
TEST(PasswordHasher, VerifyFailsWithWrongPassword) {
    const HashResult h = PasswordHasher::hash("Test1234!");
    EXPECT_FALSE(PasswordHasher::verify("PasswordSbagliata", h.serialize()));
}

// -----------------------------------------------------------------------------
// BE-05e — needsRehash() è false su un hash appena generato
// -----------------------------------------------------------------------------
TEST(PasswordHasher, NeedsRehashFalseOnFreshHash) {
    const HashResult h = PasswordHasher::hash("Test1234!");
    EXPECT_FALSE(PasswordHasher::needsRehash(h.serialize()));
}

// -----------------------------------------------------------------------------
// BE-05f — needsRehash() è true su un hash con iterazioni obsolete
// -----------------------------------------------------------------------------
TEST(PasswordHasher, NeedsRehashTrueOnOutdatedIterations) {
    const HashResult h = PasswordHasher::hash("Test1234!");
    const std::string oldFormatHash =
        "PBKDF2$SHA256$10000$" + h.saltBase64 + "$" + h.hashBase64;
    EXPECT_TRUE(PasswordHasher::needsRehash(oldFormatHash));
}

// -----------------------------------------------------------------------------
// BE-05g — verify() lancia eccezione su hash con formato non riconosciuto
// -----------------------------------------------------------------------------
TEST(PasswordHasher, VerifyThrowsOnCorruptedHash) {
    EXPECT_THROW(
        { (void)PasswordHasher::verify("qualsiasi", "formato_non_valido"); },
        std::runtime_error);
}
