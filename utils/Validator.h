// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/Validator.h
//  Ruolo    : Dichiarazione della classe di validazione input centralizzata.
//             Espone metodi statici per validare email, password, username
//             e valori numerici positivi prima che raggiungano il Service
//             layer o il database.
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Dipendenza   : <string>, <string_view>, <regex>, <optional>
//  Standard     : C++17
//
//  Pattern:
//    Ogni metodo restituisce un ValidationResult che contiene:
//      — ok     : bool          (true se valido)
//      — error  : std::string   (messaggio localizzato, vuoto se ok)
//    Questo evita eccezioni per errori di input attesi (email malformata
//    non è un errore eccezionale) e consente al Controller di mostrare
//    messaggi UI senza try/catch.
//
//  Uso tipico nel Service layer:
//    auto res = Validator::validateEmail(input);
//    if (!res.ok) { showError(res.error); return; }
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace pforce {

// =============================================================================
// STRUCT ValidationResult
//
// Valore di ritorno unificato per tutti i metodi di validazione.
// Evita eccezioni per errori attesi (input malformato) mantenendo
// la distinzione esplicita tra successo e fallimento.
// =============================================================================

struct ValidationResult {
    bool        ok;       ///< true se la validazione è passata.
    std::string error;    ///< Messaggio d'errore localizzato (vuoto se ok).

    /** @brief Costruisce un risultato positivo. */
    static ValidationResult success() {
        return { true, {} };
    }

    /** @brief Costruisce un risultato negativo con messaggio d'errore. */
    static ValidationResult failure(std::string message) {
        return { false, std::move(message) };
    }

    /** @brief Permette uso in contesto booleano: if (res) { ... } */
    explicit operator bool() const noexcept { return ok; }
};

// =============================================================================
// CLASSE Validator
//
// Classe utility con soli metodi statici: non ha stato interno,
// non è istanziabile. Raccoglie tutte le regole di validazione
// dell'applicazione in un unico punto (Single Responsibility).
//
// Le regole sono documentate inline per consentire al team di
// aggiornare i vincoli senza cercare logica sparsa nel codebase.
// =============================================================================

class Validator {
public:
    // =========================================================================
    // Non istanziabile — classe utility pura
    // =========================================================================
    Validator()                            = delete;
    Validator(const Validator&)            = delete;
    Validator& operator=(const Validator&) = delete;

    // =========================================================================
    // SEZIONE 1 — Validazione Email
    // =========================================================================

    /**
     * @brief Valida un indirizzo email secondo RFC 5321 semplificato.
     *
     * Regole applicate:
     *   — Non vuota e non composta da soli spazi.
     *   — Lunghezza massima 254 caratteri (limite RFC 5321).
     *   — Contiene esattamente una '@'.
     *   — La parte locale (prima di '@') è lunga 1–64 caratteri e contiene
     *     solo caratteri ammessi: lettere, cifre, '.', '_', '+', '-'.
     *   — Il dominio (dopo '@') contiene almeno un punto, nessun punto
     *     iniziale o finale, nessun doppio punto.
     *   — Il TLD (ultima parte) è lungo almeno 2 caratteri.
     *   — Regex finale: ^[a-zA-Z0-9._%+\-]{1,64}@[a-zA-Z0-9.\-]+\.[a-zA-Z]{2,}$
     *
     * @param email  Stringa da validare (accetta string_view).
     * @return ValidationResult con ok=true o messaggio d'errore specifico.
     */
    static ValidationResult validateEmail(std::string_view email);

    // =========================================================================
    // SEZIONE 2 — Validazione Password
    // =========================================================================

    /**
     * @brief Valida una password secondo la policy di sicurezza P-Force.
     *
     * Regole applicate (in ordine di verifica):
     *   — Lunghezza minima: 8 caratteri.
     *   — Lunghezza massima: 128 caratteri (limite pratico).
     *   — Almeno 1 lettera maiuscola [A-Z].
     *   — Almeno 1 lettera minuscola [a-z].
     *   — Almeno 1 cifra [0-9].
     *   — Almeno 1 carattere speciale tra: ! @ # $ % ^ & * ( ) _ + - = [ ] { } ; ' : " , . < > ? /
     *   — Nessuno spazio (le password con spazi sono scomode e insicure).
     *
     * I messaggi d'errore indicano il requisito mancante specifico per
     * consentire un feedback UI granulare (es. barra di forza password).
     *
     * @param password  Password in chiaro da validare.
     * @return ValidationResult con ok=true o messaggio del requisito mancante.
     */
    static ValidationResult validatePassword(std::string_view password);

    /**
     * @brief Verifica che due password coincidano (conferma password).
     *
     * Da usare in combinazione con validatePassword():
     *   auto r1 = Validator::validatePassword(pwd);
     *   auto r2 = Validator::validatePasswordMatch(pwd, confirm);
     *
     * @param password        Password originale.
     * @param confirmPassword Password di conferma.
     * @return ValidationResult ok=true se le stringhe sono identiche.
     */
    static ValidationResult validatePasswordMatch(std::string_view password,
                                                   std::string_view confirmPassword);

    // =========================================================================
    // SEZIONE 3 — Validazione Username
    // =========================================================================

    /**
     * @brief Valida uno username secondo le convenzioni P-Force.
     *
     * Regole applicate:
     *   — Lunghezza minima: 3 caratteri.
     *   — Lunghezza massima: 30 caratteri.
     *   — Caratteri ammessi: lettere (a-z, A-Z), cifre (0-9), underscore (_),
     *     punto (.), trattino (-).
     *   — Non può iniziare o terminare con '.', '-' o '_'.
     *   — Non può contenere due caratteri speciali consecutivi (.., __, --,
     *     ._, _. ecc.).
     *   — Nessuno spazio.
     *
     * @param username  Username da validare.
     * @return ValidationResult con ok=true o messaggio d'errore specifico.
     */
    static ValidationResult validateUsername(std::string_view username);

    // =========================================================================
    // SEZIONE 4 — Validazione Valori Numerici
    // =========================================================================

    /**
     * @brief Verifica che una stringa rappresenti un intero positivo (> 0).
     *
     * Usato per validare campi come: ID, durata sessione (minuti),
     * numero di serie/ripetizioni.
     *
     * Regole:
     *   — Non vuota.
     *   — Composta solo da cifre decimali [0-9] (nessun segno, nessun punto).
     *   — Valore numerico > 0 (lo zero non è positivo).
     *   — Valore ≤ INT_MAX per evitare overflow alla conversione.
     *
     * @param value  Stringa da validare.
     * @return ValidationResult con ok=true o messaggio d'errore.
     */
    static ValidationResult validatePositiveInt(std::string_view value);

    /**
     * @brief Verifica che una stringa rappresenti un numero decimale positivo (> 0.0).
     *
     * Usato per: peso corporeo (kg), calorie, altezza (cm), BMI target,
     * peso degli esercizi (kg).
     *
     * Regole:
     *   — Non vuota.
     *   — Formato: cifre opzionalmente seguite da '.' e altre cifre.
     *     Esempi validi: "75", "75.5", "0.5", "100.00"
     *     Esempi non validi: ".5", "75.", "75,5", "-1.0"
     *   — Valore > 0.0 (zero non è ammesso).
     *   — Valore ≤ limite fisico ragionevole (configurabile per campo).
     *
     * @param value      Stringa da validare.
     * @param maxValue   Valore massimo ammesso (default: 9999.99).
     * @return ValidationResult con ok=true o messaggio d'errore.
     */
    static ValidationResult validatePositiveDouble(std::string_view value,
                                                    double           maxValue = 9999.99);

    /**
     * @brief Verifica che un valore intero (già convertito) sia positivo.
     *
     * Overload di convenienza per validazione a runtime su valori già parsati.
     *
     * @param value    Valore intero da controllare.
     * @param label    Nome del campo (usato nel messaggio d'errore).
     * @return ValidationResult con ok=true se value > 0.
     */
    static ValidationResult validatePositiveInt(int                value,
                                                 std::string_view   label = "Valore");

    /**
     * @brief Verifica che un valore double (già convertito) sia positivo.
     *
     * @param value    Valore double da controllare.
     * @param label    Nome del campo (usato nel messaggio d'errore).
     * @param maxValue Limite superiore (default: 9999.99).
     * @return ValidationResult con ok=true se 0.0 < value <= maxValue.
     */
    static ValidationResult validatePositiveDouble(double           value,
                                                    std::string_view label    = "Valore",
                                                    double           maxValue = 9999.99);

    // =========================================================================
    // SEZIONE 5 — Validazioni di dominio P-Force
    // =========================================================================

    /**
     * @brief Valida un nome proprio (nome, cognome).
     *
     * Regole:
     *   — Lunghezza 2–50 caratteri.
     *   — Solo lettere (incluse accentate: à è ì ò ù), spazi e trattino.
     *   — Non può iniziare o terminare con spazio o trattino.
     *
     * @param name   Stringa da validare.
     * @param label  Etichetta per il messaggio d'errore ("Nome", "Cognome").
     * @return ValidationResult.
     */
    static ValidationResult validateName(std::string_view name,
                                          std::string_view label = "Nome");

    /**
     * @brief Valida un numero di telefono in formato italiano o internazionale.
     *
     * Formati accettati:
     *   — "+39 333 1234567"  (internazionale con prefisso)
     *   — "333 1234567"      (nazionale senza prefisso)
     *   — "3331234567"       (compatto senza spazi)
     *   — Lunghezza totale cifre: 9–15 (standard E.164).
     *
     * @param phone  Stringa da validare.
     * @return ValidationResult.
     */
    static ValidationResult validatePhone(std::string_view phone);

    /**
     * @brief Valida una stringa generica non vuota con limite di lunghezza.
     *
     * Usato per campi testuali liberi: note, descrizione piano alimentare,
     * testo feedback, nome esercizio.
     *
     * @param text       Stringa da validare.
     * @param label      Nome del campo per il messaggio d'errore.
     * @param minLength  Lunghezza minima (default: 1).
     * @param maxLength  Lunghezza massima (default: 500).
     * @return ValidationResult.
     */
    static ValidationResult validateText(std::string_view text,
                                          std::string_view label,
                                          std::size_t      minLength = 1,
                                          std::size_t      maxLength = 500);

private:
    // =========================================================================
    // SEZIONE 6 — Helper privati
    // =========================================================================

    /**
     * @brief Rimuove spazi iniziali e finali da una stringa.
     *
     * Usato prima di ogni validazione per normalizzare l'input dell'utente.
     * Non modifica la stringa originale.
     *
     * @param sv  Stringa da trimmare.
     * @return Copia trimmata come std::string.
     */
    [[nodiscard]] static std::string trim(std::string_view sv);

    /**
     * @brief Verifica se una stringa contiene solo caratteri ASCII.
     *
     * Usato per email e username che non accettano caratteri Unicode
     * al di fuori del range ASCII stamapbile.
     *
     * @param sv  Stringa da controllare.
     * @return true se tutti i byte sono nel range [0x20, 0x7E].
     */
    [[nodiscard]] static bool isAsciiPrintable(std::string_view sv) noexcept;

    /**
     * @brief Conta le cifre decimali presenti in una stringa.
     *
     * @param sv  Stringa da analizzare.
     * @return Numero di caratteri nel range ['0', '9'].
     */
    [[nodiscard]] static std::size_t countDigits(std::string_view sv) noexcept;
};

} // namespace pforce
