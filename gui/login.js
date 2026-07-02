/**
 * =============================================================================
 * P-FORCE  |  login.js
 *
 * Logica View per la schermata di login.
 * Responsabilità:
 *   1. Validazione client-side (email format, password min-length)
 *   2. Comunicazione HTTP con l'AuthController C++ (endpoint /api/auth/login)
 *   3. Gestione lockout lato client (mirror del guardrail server >5 tentativi)
 *   4. Toggle visibilità password
 *   5. Redirect alla dashboard corretta in base al ruolo restituito dal server
 *
 * Pattern: IIFE per incapsulamento, nessuna dipendenza esterna.
 * Standard: ES2020 — async/await, optional chaining, nullish coalescing.
 *
 * Guardrail implementati:
 *   ─ Il server è la fonte di verità per il lockout (>5 tentativi → 15 min).
 *   ─ Il client conta solo i tentativi falliti NELLA sessione corrente
 *     per anticipare il messaggio e migliorare la UX, non per applicare
 *     la sicurezza (quella è implementata in SessionManager.cpp).
 *
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceLogin() {

  // ===========================================================================
  // 1. COSTANTI & CONFIGURAZIONE
  // ===========================================================================

  /** Endpoint REST esposto dall'AuthController C++ tramite il server HTTP. */
  const API_LOGIN = '/api/auth/login';

  /** Redirect per ruolo dopo login riuscito. */
  const DASHBOARD_BY_ROLE = {
    cliente:        'dashboard-cliente.html',
    trainer:        'dashboard-trainer.html',
    nutrizionista:  'dashboard-nutrizionista.html',
    admin:          'dashboard-admin.html',
  };

  /** Soglia client-side per mostrare avviso anticipato (il server blocca a 5). */
  const MAX_ATTEMPTS_CLIENT  = 5;

  /** Durata lockout in secondi (deve coincidere con SessionManager.cpp). */
  const LOCKOUT_DURATION_SEC = 15 * 60;  // 900 s = 15 min

  /** Validazione email: RFC 5322 semplificata. */
  const EMAIL_REGEX = /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/;

  // ===========================================================================
  // 2. STATO LOCALE
  // ===========================================================================

  /** Numero di tentativi falliti nella sessione browser corrente. */
  let failedAttempts = 0;

  /** Handler del timer lockout (clearInterval al logout/reset). */
  let lockoutIntervalId = null;

  /** Timestamp fine lockout (ms epoch). */
  let lockoutEndsAt = 0;

  // ===========================================================================
  // 3. RIFERIMENTI DOM
  // ===========================================================================

  const form         = /** @type {HTMLFormElement}    */ (document.getElementById('loginForm'));
  const emailInput   = /** @type {HTMLInputElement}   */ (document.getElementById('email'));
  const passwordInput= /** @type {HTMLInputElement}   */ (document.getElementById('password'));
  const submitBtn    = /** @type {HTMLButtonElement}  */ (document.getElementById('submitBtn'));
  const togglePwdBtn = /** @type {HTMLButtonElement}  */ (document.getElementById('togglePassword'));

  const loginErrorEl  = /** @type {HTMLElement} */ (document.getElementById('loginError'));
  const loginErrorTxt = /** @type {HTMLElement} */ (document.getElementById('loginErrorText'));
  const lockoutAlertEl= /** @type {HTMLElement} */ (document.getElementById('lockoutAlert'));
  const lockoutTimerEl= /** @type {HTMLElement} */ (document.getElementById('lockoutTimer'));
  const attemptCountEl= /** @type {HTMLElement} */ (document.getElementById('attemptCount'));

  const fieldEmail    = /** @type {HTMLElement} */ (document.getElementById('fieldEmail'));
  const emailErrorEl  = /** @type {HTMLElement} */ (document.getElementById('emailError'));
  const fieldPassword = /** @type {HTMLElement} */ (document.getElementById('fieldPassword'));
  const pwdErrorEl    = /** @type {HTMLElement} */ (document.getElementById('passwordError'));

  // ===========================================================================
  // 4. VALIDAZIONE CLIENT-SIDE
  // ===========================================================================

  /**
   * Valida tutti i campi del form.
   * @returns {boolean} true se tutto è valido.
   */
  function validateForm() {
    let valid = true;

    // Resetta errori precedenti
    clearFieldError(fieldEmail, emailErrorEl);
    clearFieldError(fieldPassword, pwdErrorEl);

    const email    = emailInput.value.trim();
    const password = passwordInput.value;

    // Validazione email
    if (!email) {
      setFieldError(fieldEmail, emailErrorEl, 'Inserisci la tua email.');
      valid = false;
    } else if (!EMAIL_REGEX.test(email)) {
      setFieldError(fieldEmail, emailErrorEl, 'Formato email non valido.');
      valid = false;
    }

    // Validazione password
    if (!password) {
      setFieldError(fieldPassword, pwdErrorEl, 'Inserisci la tua password.');
      valid = false;
    } else if (password.length < 8) {
      setFieldError(fieldPassword, pwdErrorEl, 'La password deve avere almeno 8 caratteri.');
      valid = false;
    }

    return valid;
  }

  /**
   * Imposta lo stato di errore su un campo.
   * @param {HTMLElement} fieldEl  - Wrapper .field
   * @param {HTMLElement} errorEl  - Span .field__error
   * @param {string}      message  - Testo errore
   */
  function setFieldError(fieldEl, errorEl, message) {
    fieldEl.classList.add('field--error');
    errorEl.textContent = message;
  }

  /**
   * Rimuove lo stato di errore da un campo.
   * @param {HTMLElement} fieldEl
   * @param {HTMLElement} errorEl
   */
  function clearFieldError(fieldEl, errorEl) {
    fieldEl.classList.remove('field--error');
    errorEl.textContent = '';
  }

  // ===========================================================================
  // 5. GESTIONE ALERT GLOBALE
  // ===========================================================================

  /**
   * Mostra l'alert errore globale sotto l'intestazione.
   * @param {string} message
   */
  function showError(message) {
    lockoutAlertEl.hidden = true;
    loginErrorTxt.textContent = message;
    loginErrorEl.hidden = false;
    loginErrorEl.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  /** Nasconde l'alert errore globale. */
  function hideError() {
    loginErrorEl.hidden = true;
    loginErrorTxt.textContent = '';
  }

  // ===========================================================================
  // 6. GESTIONE LOCKOUT
  // ===========================================================================

  /**
   * Avvia il timer di lockout lato client.
   * Viene chiamato quando il server risponde con HTTP 429 (Too Many Requests)
   * o quando il client ha raggiunto MAX_ATTEMPTS_CLIENT localmente.
   *
   * @param {number} [durationSec=LOCKOUT_DURATION_SEC] - Durata in secondi.
   */
  function startLockout(durationSec = LOCKOUT_DURATION_SEC) {
    lockoutEndsAt = Date.now() + durationSec * 1000;

    hideError();
    loginErrorEl.hidden  = true;
    lockoutAlertEl.hidden = false;
    setSubmitDisabled(true);

    // Aggiorna il countdown ogni secondo
    updateLockoutTimer();
    lockoutIntervalId = setInterval(updateLockoutTimer, 1000);
  }

  /** Aggiorna il testo del countdown nel DOM. */
  function updateLockoutTimer() {
    const remaining = Math.max(0, Math.round((lockoutEndsAt - Date.now()) / 1000));
    const mm = Math.floor(remaining / 60).toString().padStart(2, '0');
    const ss = (remaining % 60).toString().padStart(2, '0');
    lockoutTimerEl.textContent = `${mm}:${ss}`;

    // Countdown scaduto: sblocca il form
    if (remaining === 0) {
      clearInterval(lockoutIntervalId);
      lockoutIntervalId = null;
      lockoutAlertEl.hidden = true;
      failedAttempts = 0;
      setSubmitDisabled(false);
    }
  }

  // ===========================================================================
  // 7. STATO LOADING DEL BOTTONE
  // ===========================================================================

  /**
   * Imposta il bottone submit in stato loading/normale.
   * @param {boolean} loading
   */
  function setSubmitLoading(loading) {
    if (loading) {
      submitBtn.classList.add('btn--loading');
      submitBtn.disabled = true;
      submitBtn.setAttribute('aria-busy', 'true');
    } else {
      submitBtn.classList.remove('btn--loading');
      submitBtn.disabled = false;
      submitBtn.removeAttribute('aria-busy');
    }
  }

  /**
   * Imposta il bottone submit come disabilitato (non loading).
   * @param {boolean} disabled
   */
  function setSubmitDisabled(disabled) {
    submitBtn.disabled = disabled;
  }

  // ===========================================================================
  // 8. TOGGLE VISIBILITÀ PASSWORD
  // ===========================================================================

  function initTogglePassword() {
    if (!togglePwdBtn) return;

    togglePwdBtn.addEventListener('click', () => {
      const isPassword = passwordInput.type === 'password';
      passwordInput.type = isPassword ? 'text' : 'password';

      // Aggiorna aria-pressed e le icone
      togglePwdBtn.setAttribute('aria-pressed', String(isPassword));
      togglePwdBtn.setAttribute('aria-label', isPassword ? 'Nascondi password' : 'Mostra password');

      const iconEye    = togglePwdBtn.querySelector('.icon-eye');
      const iconEyeOff = togglePwdBtn.querySelector('.icon-eye-off');

      if (iconEye && iconEyeOff) {
        iconEye.style.display    = isPassword ? 'none'  : '';
        iconEyeOff.style.display = isPassword ? ''      : 'none';
      }
    });
  }

  // ===========================================================================
  // 9. SUBMIT E CHIAMATA API
  // ===========================================================================

  /**
   * Gestisce il submit del form di login.
   * Flusso:
   *   1. Previeni default browser.
   *   2. Valida client-side.
   *   3. POST /api/auth/login con JSON.
   *   4. Gestisci risposta: redirect su successo, mostra errore altrimenti.
   *
   * @param {SubmitEvent} event
   */
  async function handleSubmit(event) {
    event.preventDefault();

    // Ignora se lockout attivo
    if (lockoutIntervalId !== null) return;

    hideError();

    if (!validateForm()) {
      // Focus sul primo campo con errore
      const firstError = form.querySelector('.field--error .field__input');
      if (firstError) /** @type {HTMLInputElement} */(firstError).focus();
      return;
    }

    setSubmitLoading(true);

    const payload = {
      email:    emailInput.value.trim().toLowerCase(),
      password: passwordInput.value,
    };

    try {
      const response = await fetch(API_LOGIN, {
        method:  'POST',
        headers: { 'Content-Type': 'application/json' },
        body:    JSON.stringify(payload),
        // Includi cookie di sessione (se il server usa cookie HTTP-only)
        credentials: 'same-origin',
      });

      const data = await response.json().catch(() => ({}));

      if (response.ok) {
        // ── LOGIN RIUSCITO ──────────────────────────────────────────────────
        handleLoginSuccess(data);

      } else if (response.status === 429) {
        // ── LOCKOUT SERVER: troppi tentativi ────────────────────────────────
        const retryAfter = parseInt(response.headers.get('Retry-After') ?? '900', 10);
        startLockout(retryAfter);

      } else if (response.status === 401) {
        // ── CREDENZIALI ERRATE ──────────────────────────────────────────────
        failedAttempts++;
        handleWrongCredentials(data?.message);

      } else if (response.status === 403) {
        // ── ACCOUNT DISABILITATO ────────────────────────────────────────────
        showError(data?.message ?? 'Il tuo account è stato disabilitato. Contatta il supporto.');

      } else {
        // ── ERRORE GENERICO SERVER ──────────────────────────────────────────
        showError(data?.message ?? 'Errore del server. Riprova tra qualche momento.');
      }

    } catch (networkError) {
      // ── ERRORE DI RETE (offline / server irraggiungibile) ────────────────
      console.error('[PForce Login] Errore di rete:', networkError);
      showError('Impossibile contattare il server. Verifica la connessione e riprova.');

    } finally {
      setSubmitLoading(false);
    }
  }

  /**
   * Gestisce un login riuscito: salva il ruolo in sessionStorage e redirige.
   * @param {{ role: string, username: string }} data - Risposta JSON del server.
   */
  function handleLoginSuccess(data) {
    const role = (data?.role ?? '').toLowerCase().trim();

    // Salva info minime in sessionStorage per personalizzare la dashboard
    // (il token/sessione reale è nel cookie HTTP-only gestito dal server)
    try {
      sessionStorage.setItem('pf_role',     role);
      sessionStorage.setItem('pf_username', data?.username ?? '');
    } catch (_) {
      // sessionStorage bloccato (modalità privata restrittiva): non critico
    }

    const destination = DASHBOARD_BY_ROLE[role] ?? 'dashboard.html';
    window.location.href = destination;
  }

  /**
   * Gestisce credenziali errate, mostra messaggio e gestisce avviso pre-lockout.
   * @param {string|undefined} serverMessage
   */
  function handleWrongCredentials(serverMessage) {
    const remaining = MAX_ATTEMPTS_CLIENT - failedAttempts;

    // Aggiorna contatore per screen reader
    attemptCountEl.textContent =
      remaining > 0
        ? `Tentativo fallito. Hai ancora ${remaining} ${remaining === 1 ? 'tentativo' : 'tentativi'}.`
        : '';

    if (failedAttempts >= MAX_ATTEMPTS_CLIENT) {
      // Il prossimo tentativo verrà bloccato dal server: avvisa subito
      startLockout();
    } else {
      const attemptsNote = remaining > 1
        ? ` (${remaining} tentativi rimanenti)`
        : ` (ultimo tentativo disponibile)`;

      showError(
        (serverMessage ?? 'Email o password non corretti.') + attemptsNote
      );

      // Shake del bottone come feedback visivo
      shakeSubmitBtn();
    }

    // Pulisce il campo password per sicurezza
    passwordInput.value = '';
    passwordInput.focus();
  }

  /**
   * Effetto shake sul bottone submit per feedback visivo su errore.
   */
  function shakeSubmitBtn() {
    if (window.matchMedia('(prefers-reduced-motion: reduce)').matches) return;

    submitBtn.style.animation = 'none';
    // Force reflow
    void submitBtn.offsetWidth;
    submitBtn.style.animation = 'pf-shake 0.4s ease';
    submitBtn.addEventListener('animationend', () => {
      submitBtn.style.animation = '';
    }, { once: true });
  }

  // ===========================================================================
  // 10. VALIDAZIONE INLINE (feedback live durante la digitazione)
  // ===========================================================================

  /** Valida il campo email al blur (quando l'utente esce dal campo). */
  function initInlineValidation() {
    emailInput.addEventListener('blur', () => {
      const email = emailInput.value.trim();
      if (email && !EMAIL_REGEX.test(email)) {
        setFieldError(fieldEmail, emailErrorEl, 'Formato email non valido.');
      } else {
        clearFieldError(fieldEmail, emailErrorEl);
      }
    });

    emailInput.addEventListener('input', () => {
      if (fieldEmail.classList.contains('field--error')) {
        clearFieldError(fieldEmail, emailErrorEl);
      }
      hideError();
    });

    passwordInput.addEventListener('input', () => {
      if (fieldPassword.classList.contains('field--error')) {
        clearFieldError(fieldPassword, pwdErrorEl);
      }
      hideError();
    });
  }

  // ===========================================================================
  // 11. SESSIONE ATTIVA (redirect automatico se già loggato)
  // ===========================================================================

  /**
   * Verifica se esiste già una sessione attiva lato server.
   * Se sì, redirige direttamente alla dashboard senza mostrare il form.
   */
  async function checkExistingSession() {
    try {
      const res = await fetch('/api/auth/session', {
        method: 'GET',
        credentials: 'same-origin',
      });

      if (res.ok) {
        // GET /api/auth/session risponde con l'oggetto UserSession serializzato
        // ({id, email, username, nome, cognome, role, attivo}) solo quando
        // c'è una sessione attiva (altrimenti risponde 401, gestito sotto
        // dal catch/!res.ok) — non esiste un campo "authenticated" nel body,
        // quindi res.ok da solo è già la condizione corretta.
        const data = await res.json().catch(() => ({}));
        if (data?.role) {
          const dest = DASHBOARD_BY_ROLE[data.role.toLowerCase()] ?? 'dashboard.html';
          window.location.replace(dest);
        }
      }
    } catch (_) {
      // Nessuna sessione o server non raggiungibile: mostra il form normalmente
    }
  }

  // ===========================================================================
  // 12. INIEZIONE KEYFRAME SHAKE (runtime, evita file CSS separato)
  // ===========================================================================

  function injectShakeKeyframe() {
    if (document.getElementById('pf-shake-style')) return;
    const style = document.createElement('style');
    style.id = 'pf-shake-style';
    style.textContent = `
      @keyframes pf-shake {
        0%, 100% { transform: translateX(0); }
        20%       { transform: translateX(-6px); }
        40%       { transform: translateX(6px); }
        60%       { transform: translateX(-4px); }
        80%       { transform: translateX(4px); }
      }
    `;
    document.head.appendChild(style);
  }

  // ===========================================================================
  // 13. INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    injectShakeKeyframe();
    initTogglePassword();
    initInlineValidation();

    form.addEventListener('submit', handleSubmit);

    // Controlla sessione esistente (non-bloccante: la pagina è già visibile)
    checkExistingSession();
  }

  // Avvia quando il DOM è pronto
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
