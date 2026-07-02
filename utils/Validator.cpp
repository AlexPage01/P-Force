// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/Validator.cpp
//  Ruolo    : Implementazione delle regole di validazione input centralizzate.
//             Tutte le validazioni restituiscono ValidationResult: nessuna
//             eccezione per input malformato (errore atteso, non eccezionale).
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//  Dipendenze   : Validator.h, <algorithm>, <cctype>, <climits>,
//                 <regex>, <sstream>, <stdexcept>
//
//  Note implementative:
//    — Le regex sono compilate come static const all'interno delle funzioni:
//      la compilazione avviene una sola volta (inizializzazione lazy thread-safe
//      garantita da C++11 per le static locali) e non al caricamento del modulo.
//    — trim() normalizza l'input prima di ogni validazione: previene falsi
//      negativi causati da spazi accidentali nei form.
//    — I messaggi d'errore sono in italiano per coerenza con l'interfaccia
//      utente della piattaforma.
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "Validator.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace pforce {

// =============================================================================
// SEZIONE 1 — VALIDAZIONE EMAIL
// =============================================================================

ValidationResult Validator::validateEmail(std::string_view email) {

    const std::string input = trim(email);

    // -------------------------------------------------------------------------
    // 1a. Controllo vuoto
    // -------------------------------------------------------------------------
    if (input.empty()) {
        return ValidationResult::failure("L'indirizzo email non può essere vuoto.");
    }

    // -------------------------------------------------------------------------
    // 1b. Lunghezza massima RFC 5321 (254 caratteri totali)
    // -------------------------------------------------------------------------
    if (input.size() > 254) {
        return ValidationResult::failure(
            "L'indirizzo email non può superare 254 caratteri (RFC 5321).");
    }

    // -------------------------------------------------------------------------
    // 1c. Solo caratteri ASCII stampabili (no Unicode nella parte locale)
    // -------------------------------------------------------------------------
    if (!isAsciiPrintable(input)) {
        return ValidationResult::failure(
            "L'indirizzo email contiene caratteri non consentiti.");
    }

    // -------------------------------------------------------------------------
    // 1d. Presenza e unicità della '@'
    // -------------------------------------------------------------------------
    const auto atPos = input.find('@');
    if (atPos == std::string::npos) {
        return ValidationResult::failure(
            "L'indirizzo email deve contenere il simbolo '@'.");
    }
    if (input.find('@', atPos + 1) != std::string::npos) {
        return ValidationResult::failure(
            "L'indirizzo email non può contenere più di una '@'.");
    }

    // -------------------------------------------------------------------------
    // 1e. Lunghezza parte locale (1–64 caratteri, RFC 5321 §4.5.3)
    // -------------------------------------------------------------------------
    const std::string localPart  = input.substr(0, atPos);
    const std::string domainPart = input.substr(atPos + 1);

    if (localPart.empty() || localPart.size() > 64) {
        return ValidationResult::failure(
            "La parte locale dell'email (prima di '@') deve essere lunga 1–64 caratteri.");
    }

    // -------------------------------------------------------------------------
    // 1f. Dominio non vuoto e con almeno un punto
    // -------------------------------------------------------------------------
    if (domainPart.empty() || domainPart.find('.') == std::string::npos) {
        return ValidationResult::failure(
            "Il dominio dell'email non è valido (es. gmail.com).");
    }

    // -------------------------------------------------------------------------
    // 1g. Regex completa — compilata una volta sola (static const)
    //
    // Pattern:
    //   ^[a-zA-Z0-9._%+\-]{1,64}   → parte locale
    //   @                            → separatore
    //   [a-zA-Z0-9.\-]+             → sottodomini
    //   \.                           → punto separatore TLD
    //   [a-zA-Z]{2,}$               → TLD (min 2 caratteri)
    // -------------------------------------------------------------------------
    static const std::regex EMAIL_REGEX(
        R"(^[a-zA-Z0-9._%+\-]{1,64}@[a-zA-Z0-9.\-]+\.[a-zA-Z]{2,}$)",
        std::regex::ECMAScript | std::regex::optimize
    );

    if (!std::regex_match(input, EMAIL_REGEX)) {
        return ValidationResult::failure(
            "Il formato dell'indirizzo email non è valido (es. nome@dominio.it).");
    }

    return ValidationResult::success();
}

// =============================================================================
// SEZIONE 2 — VALIDAZIONE PASSWORD
// =============================================================================

ValidationResult Validator::validatePassword(std::string_view password) {

    // Nota: la password NON viene trimmata — gli spazi iniziali/finali
    // sono caratteri validi ma raramente intenzionali; vengono però
    // segnalati dal controllo "nessuno spazio" sotto.
    const std::string input(password);

    // -------------------------------------------------------------------------
    // 2a. Lunghezza minima
    // -------------------------------------------------------------------------
    if (input.size() < 8) {
        return ValidationResult::failure(
            "La password deve contenere almeno 8 caratteri.");
    }

    // -------------------------------------------------------------------------
    // 2b. Lunghezza massima (limite pratico, non RFC)
    // -------------------------------------------------------------------------
    if (input.size() > 128) {
        return ValidationResult::failure(
            "La password non può superare 128 caratteri.");
    }

    // -------------------------------------------------------------------------
    // 2c. Verifica requisiti di complessità con flag booleani
    //     (singolo passaggio sul testo — O(n))
    // -------------------------------------------------------------------------
    bool hasUpper   = false;
    bool hasLower   = false;
    bool hasDigit   = false;
    bool hasSpecial = false;
    bool hasSpace   = false;

    // Caratteri speciali ammessi nella policy P-Force
    static const std::string SPECIAL_CHARS = "!@#$%^&*()_+-=[]{};\':\",./<>?";

    for (const char c : input) {
        if (std::isupper(static_cast<unsigned char>(c))) hasUpper   = true;
        if (std::islower(static_cast<unsigned char>(c))) hasLower   = true;
        if (std::isdigit(static_cast<unsigned char>(c))) hasDigit   = true;
        if (std::isspace(static_cast<unsigned char>(c))) hasSpace   = true;
        if (SPECIAL_CHARS.find(c) != std::string::npos)  hasSpecial = true;
    }

    // -------------------------------------------------------------------------
    // 2d. Feedback granulare: un messaggio per ogni requisito mancante
    //     (il Controller può mostrare tutti i requisiti non soddisfatti)
    // -------------------------------------------------------------------------
    if (hasSpace) {
        return ValidationResult::failure(
            "La password non può contenere spazi.");
    }
    if (!hasUpper) {
        return ValidationResult::failure(
            "La password deve contenere almeno una lettera maiuscola (A-Z).");
    }
    if (!hasLower) {
        return ValidationResult::failure(
            "La password deve contenere almeno una lettera minuscola (a-z).");
    }
    if (!hasDigit) {
        return ValidationResult::failure(
            "La password deve contenere almeno una cifra (0-9).");
    }
    if (!hasSpecial) {
        return ValidationResult::failure(
            "La password deve contenere almeno un carattere speciale "
            "tra: ! @ # $ % ^ & * ( ) _ + - = [ ] { } ; ' : \" , . < > ? /");
    }

    return ValidationResult::success();
}

ValidationResult Validator::validatePasswordMatch(std::string_view password,
                                                   std::string_view confirmPassword)
{
    if (password != confirmPassword) {
        return ValidationResult::failure(
            "Le password non coincidono. Verificare la conferma password.");
    }
    return ValidationResult::success();
}

// =============================================================================
// SEZIONE 3 — VALIDAZIONE USERNAME
// =============================================================================

ValidationResult Validator::validateUsername(std::string_view username) {

    const std::string input = trim(username);

    // -------------------------------------------------------------------------
    // 3a. Lunghezza minima / massima
    // -------------------------------------------------------------------------
    if (input.size() < 3) {
        return ValidationResult::failure(
            "Lo username deve contenere almeno 3 caratteri.");
    }
    if (input.size() > 30) {
        return ValidationResult::failure(
            "Lo username non può superare 30 caratteri.");
    }

    // -------------------------------------------------------------------------
    // 3b. Solo ASCII stampabile (esclude Unicode, emoji, caratteri di controllo)
    // -------------------------------------------------------------------------
    if (!isAsciiPrintable(input)) {
        return ValidationResult::failure(
            "Lo username contiene caratteri non consentiti.");
    }

    // -------------------------------------------------------------------------
    // 3c. Caratteri iniziale e finale non possono essere '.', '-', '_'
    // -------------------------------------------------------------------------
    const char first = input.front();
    const char last  = input.back();

    static const std::string SPECIAL_EDGE = ".-_";

    if (SPECIAL_EDGE.find(first) != std::string::npos) {
        return ValidationResult::failure(
            "Lo username non può iniziare con '.', '-' o '_'.");
    }
    if (SPECIAL_EDGE.find(last) != std::string::npos) {
        return ValidationResult::failure(
            "Lo username non può terminare con '.', '-' o '_'.");
    }

    // -------------------------------------------------------------------------
    // 3d. Nessuna coppia di caratteri speciali consecutivi
    //     (es. "..", "__", "--", "._", "-." ecc.)
    // -------------------------------------------------------------------------
    for (std::size_t i = 0; i + 1 < input.size(); ++i) {
        const char a = input[i];
        const char b = input[i + 1];
        if (SPECIAL_EDGE.find(a) != std::string::npos &&
            SPECIAL_EDGE.find(b) != std::string::npos)
        {
            return ValidationResult::failure(
                "Lo username non può contenere due caratteri speciali consecutivi "
                "(es. '..',  '__',  '--').");
        }
    }

    // -------------------------------------------------------------------------
    // 3e. Regex finale: solo lettere, cifre, '.', '_', '-'
    //     (spazi già esclusi da isAsciiPrintable + regex)
    // -------------------------------------------------------------------------
    static const std::regex USERNAME_REGEX(
        R"(^[a-zA-Z0-9._\-]+$)",
        std::regex::ECMAScript | std::regex::optimize
    );

    if (!std::regex_match(input, USERNAME_REGEX)) {
        return ValidationResult::failure(
            "Lo username può contenere solo lettere, cifre, '.', '_' e '-'. "
            "Nessuno spazio o simbolo speciale.");
    }

    return ValidationResult::success();
}

// =============================================================================
// SEZIONE 4 — VALIDAZIONE NUMERI POSITIVI
// =============================================================================

// -----------------------------------------------------------------------------
// 4a. validatePositiveInt — da stringa
// -----------------------------------------------------------------------------
ValidationResult Validator::validatePositiveInt(std::string_view value) {

    const std::string input = trim(value);

    if (input.empty()) {
        return ValidationResult::failure("Il campo numerico non può essere vuoto.");
    }

    // Solo cifre decimali (no segno, no punto, no virgola)
    for (const char c : input) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return ValidationResult::failure(
                "Il valore deve essere un numero intero senza simboli o decimali.");
        }
    }

    // Conversione con protezione da overflow
    // stoll lancia std::out_of_range se il valore supera LLONG_MAX
    long long num = 0;
    try {
        std::size_t processed = 0;
        num = std::stoll(input, &processed);
        if (processed != input.size()) {
            // Non tutti i caratteri sono stati consumati (non dovrebbe accadere
            // dopo il controllo isdigit, ma difesa in profondità)
            return ValidationResult::failure(
                "Il valore contiene caratteri non numerici.");
        }
    } catch (const std::out_of_range&) {
        return ValidationResult::failure(
            "Il valore è troppo grande. Inserire un numero intero valido.");
    }

    if (num <= 0) {
        return ValidationResult::failure(
            "Il valore deve essere un numero intero positivo (maggiore di zero).");
    }

    if (num > static_cast<long long>(INT_MAX)) {
        return ValidationResult::failure(
            "Il valore supera il limite consentito (" +
            std::to_string(INT_MAX) + ").");
    }

    return ValidationResult::success();
}

// -----------------------------------------------------------------------------
// 4b. validatePositiveInt — da int (già convertito)
// -----------------------------------------------------------------------------
ValidationResult Validator::validatePositiveInt(int value, std::string_view label) {
    if (value <= 0) {
        return ValidationResult::failure(
            std::string(label) + " deve essere un numero intero positivo (maggiore di zero).");
    }
    return ValidationResult::success();
}

// -----------------------------------------------------------------------------
// 4c. validatePositiveDouble — da stringa
// -----------------------------------------------------------------------------
ValidationResult Validator::validatePositiveDouble(std::string_view value,
                                                    double           maxValue)
{
    const std::string input = trim(value);

    if (input.empty()) {
        return ValidationResult::failure("Il campo numerico non può essere vuoto.");
    }

    // -------------------------------------------------------------------------
    // Regex per formato decimale valido:
    //   ^[0-9]+(\.[0-9]+)?$
    //   — Deve iniziare con almeno una cifra
    //   — Punto decimale opzionale seguito da cifre
    //   — No virgola, no segno, no notazione scientifica
    // -------------------------------------------------------------------------
    static const std::regex DOUBLE_REGEX(
        R"(^[0-9]+(\.[0-9]+)?$)",
        std::regex::ECMAScript | std::regex::optimize
    );

    if (!std::regex_match(input, DOUBLE_REGEX)) {
        return ValidationResult::failure(
            "Il valore deve essere un numero decimale positivo (es. 75.5). "
            "Usare il punto '.' come separatore decimale.");
    }

    // Conversione con protezione da out_of_range
    double num = 0.0;
    try {
        std::size_t processed = 0;
        num = std::stod(input, &processed);
        if (processed != input.size()) {
            return ValidationResult::failure(
                "Il valore contiene caratteri non numerici.");
        }
    } catch (const std::out_of_range&) {
        return ValidationResult::failure("Il valore è fuori dall'intervallo consentito.");
    }

    if (num <= 0.0) {
        return ValidationResult::failure(
            "Il valore deve essere un numero decimale positivo (maggiore di zero).");
    }

    if (num > maxValue) {
        std::ostringstream oss;
        oss << "Il valore non può superare " << maxValue << ".";
        return ValidationResult::failure(oss.str());
    }

    return ValidationResult::success();
}

// -----------------------------------------------------------------------------
// 4d. validatePositiveDouble — da double (già convertito)
// -----------------------------------------------------------------------------
ValidationResult Validator::validatePositiveDouble(double           value,
                                                    std::string_view label,
                                                    double           maxValue)
{
    if (value <= 0.0) {
        return ValidationResult::failure(
            std::string(label) + " deve essere un numero decimale positivo (maggiore di zero).");
    }
    if (value > maxValue) {
        std::ostringstream oss;
        oss << label << " non può superare " << maxValue << ".";
        return ValidationResult::failure(oss.str());
    }
    return ValidationResult::success();
}

// =============================================================================
// SEZIONE 5 — VALIDAZIONI DI DOMINIO P-FORCE
// =============================================================================

ValidationResult Validator::validateName(std::string_view name, std::string_view label) {

    const std::string input = trim(name);

    if (input.size() < 2) {
        return ValidationResult::failure(
            std::string(label) + " deve contenere almeno 2 caratteri.");
    }
    if (input.size() > 50) {
        return ValidationResult::failure(
            std::string(label) + " non può superare 50 caratteri.");
    }

    // Primo e ultimo carattere non possono essere spazio o trattino
    if (input.front() == ' ' || input.front() == '-' ||
        input.back()  == ' ' || input.back()  == '-')
    {
        return ValidationResult::failure(
            std::string(label) + " non può iniziare o terminare con spazio o trattino.");
    }

    // Regex: lettere latine (incluse accentate via \u00C0-\u024F), spazi, trattino
    // std::regex con ECMAScript supporta Unicode solo tramite classi di caratteri hex
    static const std::regex NAME_REGEX(
        R"(^[a-zA-Z\u00C0-\u024F ''\-]+$)",
        std::regex::ECMAScript | std::regex::optimize
    );

    if (!std::regex_match(input, NAME_REGEX)) {
        return ValidationResult::failure(
            std::string(label) + " può contenere solo lettere, spazi e trattini.");
    }

    return ValidationResult::success();
}

ValidationResult Validator::validatePhone(std::string_view phone) {

    const std::string input = trim(phone);

    if (input.empty()) {
        return ValidationResult::failure("Il numero di telefono non può essere vuoto.");
    }

    // Regex: prefisso '+' opzionale, poi cifre e spazi, lunghezza cifre 9-15
    static const std::regex PHONE_REGEX(
        R"(^\+?[0-9\s]{9,20}$)",
        std::regex::ECMAScript | std::regex::optimize
    );

    if (!std::regex_match(input, PHONE_REGEX)) {
        return ValidationResult::failure(
            "Il numero di telefono non è valido. "
            "Formato accettato: +39 333 1234567 oppure 3331234567.");
    }

    // Verifica lunghezza cifre effettive (esclusi spazi e '+')
    const std::size_t digitCount = countDigits(input);
    if (digitCount < 9 || digitCount > 15) {
        return ValidationResult::failure(
            "Il numero di telefono deve contenere tra 9 e 15 cifre (standard E.164).");
    }

    return ValidationResult::success();
}

ValidationResult Validator::validateText(std::string_view text,
                                          std::string_view label,
                                          std::size_t      minLength,
                                          std::size_t      maxLength)
{
    const std::string input = trim(text);

    if (input.size() < minLength) {
        if (minLength == 1) {
            return ValidationResult::failure(
                std::string(label) + " non può essere vuoto.");
        }
        return ValidationResult::failure(
            std::string(label) + " deve contenere almeno " +
            std::to_string(minLength) + " caratteri.");
    }

    if (input.size() > maxLength) {
        return ValidationResult::failure(
            std::string(label) + " non può superare " +
            std::to_string(maxLength) + " caratteri.");
    }

    return ValidationResult::success();
}

// =============================================================================
// SEZIONE 6 — HELPER PRIVATI
// =============================================================================

std::string Validator::trim(std::string_view sv) {
    // Trova il primo carattere non-spazio
    const auto start = std::find_if_not(sv.begin(), sv.end(),
        [](unsigned char c) { return std::isspace(c); });

    // Trova l'ultimo carattere non-spazio (iterazione inversa)
    const auto end = std::find_if_not(sv.rbegin(), sv.rend(),
        [](unsigned char c) { return std::isspace(c); }).base();

    if (start >= end) return {};
    return std::string(start, end);
}

bool Validator::isAsciiPrintable(std::string_view sv) noexcept {
    return std::all_of(sv.begin(), sv.end(), [](unsigned char c) {
        // Range ASCII stampabile: 0x20 (spazio) — 0x7E ('~')
        return c >= 0x20 && c <= 0x7E;
    });
}

std::size_t Validator::countDigits(std::string_view sv) noexcept {
    return static_cast<std::size_t>(
        std::count_if(sv.begin(), sv.end(),
            [](unsigned char c) { return std::isdigit(c); })
    );
}

} // namespace pforce
