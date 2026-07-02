/**
 * =============================================================================
 * P-FORCE  |  register.js
 *
 * Logica View per la schermata di registrazione — wizard a 3 step.
 *
 * Step 1 — Dati personali: nome, cognome, username, email.
 * Step 2 — Selezione ruolo: cliente | trainer | nutrizionista.
 * Step 3 — Password: impostazione + conferma + strength meter + requisiti.
 *
 * Responsabilità:
 *   1. Navigazione tra step con validazione per-step prima di avanzare.
 *   2. Validazione client-side completa (unicità username/email verificate
 *      anche con debounce tramite un endpoint /api/auth/check).
 *   3. Strength meter della password (4 livelli: debole/discreta/buona/forte).
 *   4. POST /api/auth/registra al submit finale.
 *   5. Schermata di successo con countdown redirect alla dashboard.
 *   6. Sincronizzazione indicatori brand panel (colonna sinistra).
 *
 * Pattern: IIFE, nessuna dipendenza esterna.
 * Standard: ES2020 — async/await, optional chaining.
 *
 * Mapping endpoint → AuthController C++:
 *   POST /api/auth/registra  → AuthController::registra(RegistrazioneInput)
 *   GET  /api/auth/check     → verifica unicità email/username (query EXISTS)
 *
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceRegister() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const API_REGISTRA    = '/api/auth/registra';
  const API_LOGIN       = '/api/auth/login';
  const API_CHECK       = '/api/auth/check';   // ?field=email|username&value=...

  const DASHBOARD_BY_ROLE = {
    cliente:       'dashboard-cliente.html',
    trainer:       'dashboard-trainer.html',
    nutrizionista: 'dashboard-nutrizionista.html',
  };

  const TOTAL_STEPS = 3;

  const EMAIL_REGEX    = /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/;
  const USERNAME_REGEX = /^[a-zA-Z0-9_\-]{3,30}$/;

  /** Debounce delay per le verifiche unicità (ms). */
  const DEBOUNCE_MS = 500;

  // ===========================================================================
  // 2. STATO
  // ===========================================================================

  let currentStep = 1;

  /**
   * Raccolta dati wizard — specchia il DTO RegistrazioneInput C++.
   * @type {{ nome: string, cognome: string, username: string, email: string,
   *          ruolo: string, password: string, confermaPassword: string }}
   */
  const formData = {
    nome:             '',
    cognome:          '',
    username:         '',
    email:            '',
    ruolo:            '',
    password:         '',
    confermaPassword: '',
  };

  /** Timer debounce per email/username check. */
  let debounceTimers = {};

  // ===========================================================================
  // 3. RIFERIMENTI DOM
  // ===========================================================================

  // Step sections
  const stepEls = {
    1: document.getElementById('step1'),
    2: document.getElementById('step2'),
    3: document.getElementById('step3'),
    success: document.getElementById('stepSuccess'),
  };

  // Steps nav (barra progresso top)
  const stepsNavItems = document.querySelectorAll('.steps-nav__item');
  const stepsFill     = document.getElementById('stepsFill');

  // Brand panel steps
  const brandStepEls = document.querySelectorAll('.brand-step');

  // Alert globale
  const regErrorEl   = document.getElementById('regError');
  const regErrorText = document.getElementById('regErrorText');

  // Step 1 fields
  const nomeInput     = document.getElementById('nome');
  const cognomeInput  = document.getElementById('cognome');
  const usernameInput = document.getElementById('username');
  const emailInput    = document.getElementById('email');

  const fieldNome     = document.getElementById('fieldNome');
  const fieldCognome  = document.getElementById('fieldCognome');
  const fieldUsername = document.getElementById('fieldUsername');
  const fieldEmail    = document.getElementById('fieldEmail');

  const nomeError     = document.getElementById('nomeError');
  const cognomeError  = document.getElementById('cognomeError');
  const usernameError = document.getElementById('usernameError');
  const emailError    = document.getElementById('emailError');

  // Step 2 fields
  const roleGrid  = document.getElementById('roleGrid');
  const roleError = document.getElementById('roleError');

  // Step 3 fields
  const passwordInput  = document.getElementById('password');
  const confermaInput  = document.getElementById('confermaPassword');

  const fieldPassword = document.getElementById('fieldPassword');
  const fieldConferma = document.getElementById('fieldConferma');

  const passwordError = document.getElementById('passwordError');
  const confermaError = document.getElementById('confermaError');

  const pwdStrengthFill  = document.getElementById('pwdStrengthFill');
  const pwdStrengthLabel = document.getElementById('pwdStrengthLabel');
  const pwdStrengthDesc  = document.getElementById('pwdStrengthDesc');

  // Buttons
  const btnStep1Next  = document.getElementById('btnStep1Next');
  const btnStep2Back  = document.getElementById('btnStep2Back');
  const btnStep2Next  = document.getElementById('btnStep2Next');
  const btnStep3Back  = document.getElementById('btnStep3Back');
  const submitBtn     = document.getElementById('btnSubmit');

  // Footer
  const formFooter    = document.getElementById('formFooter');

  // Success
  const redirectCountdown    = document.getElementById('redirectCountdown');
  const successRedirectBtn   = document.getElementById('successRedirectBtn');

  // ===========================================================================
  // 4. NAVIGAZIONE STEP
  // ===========================================================================

  /**
   * Porta il wizard allo step indicato.
   * @param {number} stepNumber
   */
  function goToStep(stepNumber) {
    // Nascondi step corrente
    const currentEl = stepEls[currentStep];
    if (currentEl) currentEl.hidden = true;

    // Aggiorna stato
    currentStep = stepNumber;

    // Mostra nuovo step
    const nextEl = stepEls[stepNumber];
    if (nextEl) {
      nextEl.hidden = false;
      nextEl.classList.add('wizard-step--active');

      // Focus sul primo campo del nuovo step per a11y
      const firstInput = nextEl.querySelector('input:not([type="radio"]), button');
      if (firstInput) setTimeout(() => firstInput.focus(), 50);
    }

    // Aggiorna indicatori UI
    updateStepsNav(stepNumber);
    updateBrandSteps(stepNumber);
    hideGlobalError();
  }

  /**
   * Aggiorna la barra di progresso top e le bolle degli step.
   * @param {number} step
   */
  function updateStepsNav(step) {
    const fillPct = ((step - 1) / (TOTAL_STEPS - 1)) * 100;
    if (stepsFill) stepsFill.style.width = `${fillPct}%`;

    stepsNavItems.forEach((item) => {
      const itemStep = parseInt(item.dataset.step, 10);
      item.classList.remove('steps-nav__item--active', 'steps-nav__item--done');
      item.removeAttribute('aria-current');

      if (itemStep < step) {
        item.classList.add('steps-nav__item--done');
        // Sostituisci numero con checkmark nel bubble
        const bubble = item.querySelector('.steps-nav__bubble');
        if (bubble) bubble.innerHTML = '✓';
      } else if (itemStep === step) {
        item.classList.add('steps-nav__item--active');
        item.setAttribute('aria-current', 'step');
        const bubble = item.querySelector('.steps-nav__bubble');
        if (bubble) bubble.textContent = String(itemStep);
      } else {
        const bubble = item.querySelector('.steps-nav__bubble');
        if (bubble) bubble.textContent = String(itemStep);
      }
    });
  }

  /**
   * Aggiorna gli indicatori step nel brand panel.
   * @param {number} step
   */
  function updateBrandSteps(step) {
    brandStepEls.forEach((el) => {
      const elStep = parseInt(el.dataset.step, 10);
      el.classList.remove('brand-step--active', 'brand-step--done');

      if (elStep < step) el.classList.add('brand-step--done');
      else if (elStep === step) el.classList.add('brand-step--active');
    });
  }

  // ===========================================================================
  // 5. GESTIONE ERRORI CAMPO
  // ===========================================================================

  /**
   * @param {HTMLElement} fieldEl
   * @param {HTMLElement} errorEl
   * @param {string}      message
   */
  function setFieldError(fieldEl, errorEl, message) {
    fieldEl.classList.add('field--error');
    errorEl.textContent = message;
  }

  /**
   * @param {HTMLElement} fieldEl
   * @param {HTMLElement} errorEl
   */
  function clearFieldError(fieldEl, errorEl) {
    fieldEl.classList.remove('field--error');
    errorEl.textContent = '';
  }

  function showGlobalError(message) {
    regErrorText.textContent = message;
    regErrorEl.hidden = false;
    regErrorEl.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  function hideGlobalError() {
    regErrorEl.hidden = true;
    regErrorText.textContent = '';
  }

  // ===========================================================================
  // 6. VALIDAZIONE STEP 1 — Dati personali
  // ===========================================================================

  /**
   * Valida tutti i campi dello step 1.
   * @returns {boolean}
   */
  function validateStep1() {
    let valid = true;

    clearFieldError(fieldNome, nomeError);
    clearFieldError(fieldCognome, cognomeError);
    clearFieldError(fieldUsername, usernameError);
    clearFieldError(fieldEmail, emailError);

    const nome     = nomeInput.value.trim();
    const cognome  = cognomeInput.value.trim();
    const username = usernameInput.value.trim();
    const email    = emailInput.value.trim();

    if (!nome) {
      setFieldError(fieldNome, nomeError, 'Inserisci il tuo nome.');
      valid = false;
    } else if (nome.length < 2) {
      setFieldError(fieldNome, nomeError, 'Il nome deve avere almeno 2 caratteri.');
      valid = false;
    }

    if (!cognome) {
      setFieldError(fieldCognome, cognomeError, 'Inserisci il tuo cognome.');
      valid = false;
    } else if (cognome.length < 2) {
      setFieldError(fieldCognome, cognomeError, 'Il cognome deve avere almeno 2 caratteri.');
      valid = false;
    }

    if (!username) {
      setFieldError(fieldUsername, usernameError, 'Scegli uno username.');
      valid = false;
    } else if (!USERNAME_REGEX.test(username)) {
      setFieldError(fieldUsername, usernameError,
        'Username non valido. Usa 3–30 caratteri: lettere, numeri, _ o -');
      valid = false;
    }

    if (!email) {
      setFieldError(fieldEmail, emailError, 'Inserisci la tua email.');
      valid = false;
    } else if (!EMAIL_REGEX.test(email)) {
      setFieldError(fieldEmail, emailError, 'Formato email non valido.');
      valid = false;
    }

    return valid;
  }

  /**
   * Verifica unicità di email e username tramite API (debounced).
   * Chiama GET /api/auth/check?field=email&value=...
   * La risposta attesa: { available: boolean, message?: string }
   *
   * @param {'email'|'username'} field
   * @param {string}              value
   * @param {HTMLElement}         fieldEl
   * @param {HTMLElement}         errorEl
   * @returns {Promise<boolean>}  true se disponibile
   */
  async function checkUniqueness(field, value, fieldEl, errorEl) {
    try {
      const url = `${API_CHECK}?field=${encodeURIComponent(field)}&value=${encodeURIComponent(value)}`;
      const res = await fetch(url, { credentials: 'same-origin' });
      const data = await res.json().catch(() => ({ available: true }));

      if (!data.available) {
        const messages = {
          email:    'Questa email è già registrata.',
          username: 'Questo username è già in uso.',
        };
        setFieldError(fieldEl, errorEl, data.message ?? messages[field] ?? 'Già in uso.');
        return false;
      }
      return true;
    } catch (_) {
      // Errore di rete: lascia passare (il server validerà)
      return true;
    }
  }

  // ===========================================================================
  // 7. VALIDAZIONE STEP 2 — Ruolo
  // ===========================================================================

  function validateStep2() {
    const selectedRole = document.querySelector('input[name="ruolo"]:checked');
    if (!selectedRole) {
      roleError.textContent = 'Seleziona il tuo ruolo per continuare.';
      return false;
    }
    roleError.textContent = '';
    return true;
  }

  // ===========================================================================
  // 8. VALIDAZIONE STEP 3 — Password
  // ===========================================================================

  /**
   * Analizza la forza di una password.
   * @param {string} pwd
   * @returns {{ score: number, level: 'weak'|'fair'|'good'|'strong',
   *             label: string, reqs: Record<string, boolean> }}
   */
  function analyzePassword(pwd) {
    const reqs = {
      length:  pwd.length >= 8,
      upper:   /[A-Z]/.test(pwd),
      number:  /[0-9]/.test(pwd),
      special: /[^A-Za-z0-9]/.test(pwd),
    };

    const score = Object.values(reqs).filter(Boolean).length;

    const levels = ['', 'weak', 'fair', 'good', 'strong'];
    const labels = ['', 'Debole', 'Discreta', 'Buona', 'Forte'];

    return {
      score,
      level: levels[score] || 'weak',
      label: labels[score] || '',
      reqs,
    };
  }

  /**
   * Aggiorna il strength meter e la checklist requisiti nel DOM.
   * @param {string} pwd
   */
  function updatePasswordStrength(pwd) {
    if (!pwd) {
      pwdStrengthFill.className = 'pwd-strength__fill';
      pwdStrengthLabel.className = 'pwd-strength__label';
      pwdStrengthLabel.textContent = '';
      pwdStrengthDesc.textContent = '';

      // Resetta tutti i requisiti
      document.querySelectorAll('.pwd-reqs__item').forEach((el) => {
        el.classList.remove('pwd-reqs__item--met');
      });
      return;
    }

    const { level, label, reqs } = analyzePassword(pwd);

    // Strength bar
    pwdStrengthFill.className = `pwd-strength__fill pwd-strength__fill--${level}`;
    pwdStrengthLabel.className = `pwd-strength__label pwd-strength__label--${level}`;
    pwdStrengthLabel.textContent = label;
    pwdStrengthDesc.textContent = `Forza password: ${label}`;

    // Checklist requisiti
    Object.entries(reqs).forEach(([key, met]) => {
      const el = document.getElementById(`req-${key}`);
      if (el) el.classList.toggle('pwd-reqs__item--met', met);
    });
  }

  /**
   * Valida i campi dello step 3.
   * @returns {boolean}
   */
  function validateStep3() {
    let valid = true;
    clearFieldError(fieldPassword, passwordError);
    clearFieldError(fieldConferma, confermaError);

    const pwd     = passwordInput.value;
    const confirm = confermaInput.value;

    if (!pwd) {
      setFieldError(fieldPassword, passwordError, 'Inserisci una password.');
      valid = false;
    } else {
      const { reqs } = analyzePassword(pwd);
      if (!reqs.length) {
        setFieldError(fieldPassword, passwordError, 'La password deve avere almeno 8 caratteri.');
        valid = false;
      }
    }

    if (valid) {
      if (!confirm) {
        setFieldError(fieldConferma, confermaError, 'Ripeti la password.');
        valid = false;
      } else if (pwd !== confirm) {
        setFieldError(fieldConferma, confermaError, 'Le password non corrispondono.');
        valid = false;
      }
    }

    return valid;
  }

  // ===========================================================================
  // 9. HANDLER STEP 1 → STEP 2
  // ===========================================================================

  async function handleStep1Next() {
    if (!validateStep1()) {
      focusFirstError();
      return;
    }

    // Blocca il bottone durante le verifiche async
    btnStep1Next.disabled = true;
    btnStep1Next.textContent = 'Verifica in corso…';

    try {
      // Verifica unicità email e username in parallelo
      const [emailOk, usernameOk] = await Promise.all([
        checkUniqueness('email',    emailInput.value.trim(),    fieldEmail,    emailError),
        checkUniqueness('username', usernameInput.value.trim(), fieldUsername, usernameError),
      ]);

      if (!emailOk || !usernameOk) {
        return; // Errori già mostrati da checkUniqueness
      }

      // Salva dati step 1
      formData.nome     = nomeInput.value.trim();
      formData.cognome  = cognomeInput.value.trim();
      formData.username = usernameInput.value.trim();
      formData.email    = emailInput.value.trim().toLowerCase();

      goToStep(2);

    } finally {
      btnStep1Next.disabled = false;
      btnStep1Next.innerHTML = `Continua
        <svg xmlns="http://www.w3.org/2000/svg" width="16" height="16"
             viewBox="0 0 24 24" fill="none" stroke="currentColor"
             stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
          <line x1="5" y1="12" x2="19" y2="12"/>
          <polyline points="12 5 19 12 12 19"/>
        </svg>`;
    }
  }

  // ===========================================================================
  // 10. HANDLER STEP 2 → STEP 3
  // ===========================================================================

  function handleStep2Next() {
    if (!validateStep2()) return;

    const selectedRole = document.querySelector('input[name="ruolo"]:checked');
    formData.ruolo = selectedRole.value;

    goToStep(3);
  }

  // ===========================================================================
  // 11. HANDLER STEP 3 → SUBMIT
  // ===========================================================================

  async function handleSubmit() {
    if (!validateStep3()) {
      focusFirstError();
      return;
    }

    formData.password         = passwordInput.value;
    formData.confermaPassword = confermaInput.value;

    setSubmitLoading(true);
    hideGlobalError();

    try {
      const response = await fetch(API_REGISTRA, {
        method:  'POST',
        headers: { 'Content-Type': 'application/json' },
        body:    JSON.stringify(formData),
        credentials: 'same-origin',
      });

      const data = await response.json().catch(() => ({}));

      if (response.ok) {
        // AuthController::registra() NON apre una sessione (vedi risposta:
        // solo {"message": ...}, nessun cookie/stato utente). SessionManager
        // è un singleton con una sola sessione in memoria per l'intero
        // processo (limite architetturale documentato in src/main.cpp) e
        // viene popolato solo da AuthController::login(). Senza questa
        // chiamata la dashboard atterrerebbe su una pagina "loggata" ma
        // senza sessione server-side reale: ogni endpoint protetto da
        // requireAuthenticated() (workout, progressi, feedback) risponderebbe
        // 401 nonostante l'account sia stato appena creato correttamente.
        await autoLoginAfterRegistrazione(data);

      } else if (response.status === 409) {
        // Conflict: email o username già esistenti (check server-side)
        const field = data?.field;
        if (field === 'email') {
          showGlobalError('Questa email è già associata a un account. Accedi o usa un\'altra email.');
        } else if (field === 'username') {
          showGlobalError('Questo username è già in uso. Scegline un altro.');
        } else {
          showGlobalError(data?.message ?? 'Account già esistente. Prova ad accedere.');
        }

      } else if (response.status === 422) {
        // Errore di validazione server
        showGlobalError(data?.message ?? 'Dati non validi. Controlla i campi e riprova.');

      } else {
        showGlobalError(data?.message ?? 'Errore del server. Riprova tra qualche momento.');
      }

    } catch (_) {
      showGlobalError('Impossibile contattare il server. Verifica la connessione e riprova.');

    } finally {
      setSubmitLoading(false);
    }
  }

  /**
   * Effettua il login automatico subito dopo una registrazione riuscita,
   * riusando le credenziali appena inserite dall'utente. Necessario perché
   * POST /api/auth/registra non stabilisce una sessione server-side (vedi
   * commento in handleSubmit). Se il login automatico fallisce per qualsiasi
   * motivo, l'account esiste comunque: mandiamo l'utente al login manuale
   * invece di una dashboard priva di sessione valida.
   * @param {{ role?: string, username?: string }} registraData
   */
  async function autoLoginAfterRegistrazione(registraData) {
    try {
      const loginRes = await fetch(API_LOGIN, {
        method:  'POST',
        headers: { 'Content-Type': 'application/json' },
        body:    JSON.stringify({ email: formData.email, password: formData.password }),
        credentials: 'same-origin',
      });

      if (!loginRes.ok) {
        redirectToManualLogin();
        return;
      }
    } catch (_) {
      redirectToManualLogin();
      return;
    }

    handleRegistrazioneSuccess(registraData);
  }

  /** Fallback quando il login automatico post-registrazione non riesce. */
  function redirectToManualLogin() {
    showGlobalError('Account creato. Accedi con le tue credenziali per continuare.');
    setSubmitLoading(false);
    setTimeout(() => {
      window.location.href = 'login.html';
    }, 1800);
  }

  /**
   * Mostra la schermata di successo e avvia il countdown redirect.
   * @param {{ role: string, username: string }} data
   */
  function handleRegistrazioneSuccess(data) {
    const role = (data?.role ?? formData.ruolo).toLowerCase();

    // Salva info in sessionStorage
    try {
      sessionStorage.setItem('pf_role',     role);
      sessionStorage.setItem('pf_username', data?.username ?? formData.username);
    } catch (_) {}

    const destination = DASHBOARD_BY_ROLE[role] ?? 'dashboard.html';

    // Aggiorna href del bottone di redirect
    if (successRedirectBtn) successRedirectBtn.href = destination;

    // Nascondi tutti gli step e mostra successo
    Object.values(stepEls).forEach((el) => { if (el) el.hidden = true; });
    const successEl = stepEls['success'];
    if (successEl) successEl.hidden = false;

    // Nascondi footer
    if (formFooter) formFooter.hidden = true;

    // Aggiorna steps nav a "tutto completato"
    updateStepsNav(TOTAL_STEPS + 1);
    updateBrandSteps(TOTAL_STEPS + 1);

    // Countdown redirect
    let countdown = 3;
    if (redirectCountdown) redirectCountdown.textContent = String(countdown);

    const countdownTimer = setInterval(() => {
      countdown--;
      if (redirectCountdown) redirectCountdown.textContent = String(countdown);
      if (countdown <= 0) {
        clearInterval(countdownTimer);
        window.location.href = destination;
      }
    }, 1000);
  }

  // ===========================================================================
  // 12. UTILITY
  // ===========================================================================

  function setSubmitLoading(loading) {
    if (!submitBtn) return;
    if (loading) {
      submitBtn.classList.add('btn--loading');
      submitBtn.disabled = true;
    } else {
      submitBtn.classList.remove('btn--loading');
      submitBtn.disabled = false;
    }
  }

  /** Focus sul primo campo in errore nello step corrente. */
  function focusFirstError() {
    const stepEl = stepEls[currentStep];
    if (!stepEl) return;
    const firstError = stepEl.querySelector('.field--error input, .field--error select');
    if (firstError) firstError.focus();
  }

  /**
   * Helper debounce generico.
   * @param {string}   key      - Chiave univoca per il timer
   * @param {Function} fn
   * @param {number}   [delay=DEBOUNCE_MS]
   */
  function debounce(key, fn, delay = DEBOUNCE_MS) {
    if (debounceTimers[key]) clearTimeout(debounceTimers[key]);
    debounceTimers[key] = setTimeout(fn, delay);
  }

  // ===========================================================================
  // 13. TOGGLE VISIBILITÀ PASSWORD
  // ===========================================================================

  function initTogglePassword(btnId, inputEl) {
    const btn = document.getElementById(btnId);
    if (!btn || !inputEl) return;

    btn.addEventListener('click', () => {
      const isPassword = inputEl.type === 'password';
      inputEl.type = isPassword ? 'text' : 'password';
      btn.setAttribute('aria-pressed', String(isPassword));
      btn.setAttribute('aria-label', isPassword ? 'Nascondi password' : 'Mostra password');

      const iconEye    = btn.querySelector('.icon-eye');
      const iconEyeOff = btn.querySelector('.icon-eye-off');
      if (iconEye && iconEyeOff) {
        iconEye.style.display    = isPassword ? 'none' : '';
        iconEyeOff.style.display = isPassword ? ''     : 'none';
      }
    });
  }

  // ===========================================================================
  // 14. VALIDAZIONE INLINE (feedback live)
  // ===========================================================================

  function initInlineValidation() {
    // Step 1: clear errori all'input
    [
      [nomeInput,     fieldNome,     nomeError],
      [cognomeInput,  fieldCognome,  cognomeError],
      [usernameInput, fieldUsername, usernameError],
      [emailInput,    fieldEmail,    emailError],
    ].forEach(([input, field, error]) => {
      if (!input) return;
      input.addEventListener('input', () => {
        if (field.classList.contains('field--error')) {
          clearFieldError(field, error);
        }
      });
    });

    // Debounce check unicità email e username al blur
    if (emailInput) {
      emailInput.addEventListener('blur', () => {
        const val = emailInput.value.trim();
        if (val && EMAIL_REGEX.test(val)) {
          debounce('email', () =>
            checkUniqueness('email', val, fieldEmail, emailError), DEBOUNCE_MS);
        }
      });
    }

    if (usernameInput) {
      usernameInput.addEventListener('blur', () => {
        const val = usernameInput.value.trim();
        if (val && USERNAME_REGEX.test(val)) {
          debounce('username', () =>
            checkUniqueness('username', val, fieldUsername, usernameError), DEBOUNCE_MS);
        }
      });
    }

    // Step 2: clear errore ruolo alla selezione
    if (roleGrid) {
      roleGrid.addEventListener('change', () => {
        roleError.textContent = '';
      });
    }

    // Step 3: strength meter live
    if (passwordInput) {
      passwordInput.addEventListener('input', () => {
        updatePasswordStrength(passwordInput.value);
        if (fieldPassword.classList.contains('field--error')) {
          clearFieldError(fieldPassword, passwordError);
        }
        // Ricalcola match conferma se già compilata
        if (confermaInput.value) {
          if (passwordInput.value === confermaInput.value) {
            clearFieldError(fieldConferma, confermaError);
          }
        }
      });
    }

    if (confermaInput) {
      confermaInput.addEventListener('input', () => {
        if (fieldConferma.classList.contains('field--error')) {
          if (passwordInput.value === confermaInput.value) {
            clearFieldError(fieldConferma, confermaError);
          }
        }
      });
    }
  }

  // ===========================================================================
  // 15. INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    // Collega handler bottoni navigazione
    if (btnStep1Next)  btnStep1Next.addEventListener('click', handleStep1Next);
    if (btnStep2Back)  btnStep2Back.addEventListener('click', () => goToStep(1));
    if (btnStep2Next)  btnStep2Next.addEventListener('click', handleStep2Next);
    if (btnStep3Back)  btnStep3Back.addEventListener('click', () => goToStep(2));
    if (submitBtn)     submitBtn.addEventListener('click', handleSubmit);

    // Toggle visibilità password
    initTogglePassword('togglePassword', passwordInput);
    initTogglePassword('toggleConferma', confermaInput);

    // Validazione inline
    initInlineValidation();

    // Imposta lo stato iniziale degli indicatori step
    updateStepsNav(1);
    updateBrandSteps(1);
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
