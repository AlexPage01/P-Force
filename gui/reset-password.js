/**
 * =============================================================================
 * P-FORCE  |  reset-password.js
 *
 * Logica View per la pagina "Reimposta password" (gui/reset-password.html),
 * secondo passo del flusso "password dimenticata" iniziato in
 * gui/recovery.html.
 *
 * Il token arriva come query param nell'URL (?token=...), generato da
 * AuthController::richiediResetPassword() e "recapitato" via il box email
 * simulata di recovery.html (nessun server SMTP in questo progetto).
 *
 * Il markup del form password (strength meter + checklist requisiti) è
 * identico a Step 3 di gui/register.html, stessi id: la logica di
 * analyzePassword()/updatePasswordStrength() è riusata pari pari, invece di
 * duplicarla con nomi diversi.
 *
 * Mapping endpoint → AuthController C++:
 *   POST /api/auth/password-reset/conferma → AuthController::confermaResetPassword()
 *
 * Pattern: IIFE, nessuna dipendenza esterna.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceResetPassword() {

  const API_CONFERMA = '/api/auth/password-reset/conferma';

  // ===========================================================================
  // RIFERIMENTI DOM
  // ===========================================================================

  const stepTokenMancante = document.getElementById('stepTokenMancante');
  const stepForm          = document.getElementById('stepForm');
  const stepSuccesso      = document.getElementById('stepSuccesso');

  const resetForm      = document.getElementById('resetForm');
  const passwordInput  = document.getElementById('password');
  const confermaInput  = document.getElementById('confermaPassword');
  const fieldPassword  = document.getElementById('fieldPassword');
  const fieldConferma  = document.getElementById('fieldConferma');
  const passwordError  = document.getElementById('passwordError');
  const confermaError  = document.getElementById('confermaError');

  const pwdStrengthFill  = document.getElementById('pwdStrengthFill');
  const pwdStrengthLabel = document.getElementById('pwdStrengthLabel');
  const pwdStrengthDesc  = document.getElementById('pwdStrengthDesc');

  const resetError     = document.getElementById('resetError');
  const resetErrorText = document.getElementById('resetErrorText');

  const submitBtn        = document.getElementById('submitBtn');
  const redirectCountdown = document.getElementById('redirectCountdown');

  /** Token letto dall'URL al caricamento della pagina. */
  let token = '';

  // ===========================================================================
  // STRENGTH METER — identico a register.js (Step 3), stessi id nel DOM
  // ===========================================================================

  /**
   * @param {string} pwd
   * @returns {{ score: number, level: string, label: string,
   *             reqs: { length: boolean, upper: boolean, number: boolean, special: boolean } }}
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

      document.querySelectorAll('.pwd-reqs__item').forEach((el) => {
        el.classList.remove('pwd-reqs__item--met');
      });
      return;
    }

    const { level, label, reqs } = analyzePassword(pwd);

    pwdStrengthFill.className = `pwd-strength__fill pwd-strength__fill--${level}`;
    pwdStrengthLabel.className = `pwd-strength__label pwd-strength__label--${level}`;
    pwdStrengthLabel.textContent = label;
    pwdStrengthDesc.textContent = `Forza password: ${label}`;

    Object.entries(reqs).forEach(([key, met]) => {
      const el = document.getElementById(`req-${key}`);
      if (el) el.classList.toggle('pwd-reqs__item--met', met);
    });
  }

  // ===========================================================================
  // ERRORI CAMPO / GLOBALI
  // ===========================================================================

  function setFieldError(fieldEl, errorEl, message) {
    if (fieldEl) fieldEl.classList.add('field--error');
    if (errorEl) errorEl.textContent = message;
  }

  function clearFieldError(fieldEl, errorEl) {
    if (fieldEl) fieldEl.classList.remove('field--error');
    if (errorEl) errorEl.textContent = '';
  }

  function showGlobalError(message) {
    if (!resetError || !resetErrorText) return;
    resetErrorText.textContent = message;
    resetError.hidden = false;
  }

  function hideGlobalError() {
    if (resetError) resetError.hidden = true;
  }

  function setSubmitLoading(loading) {
    if (!submitBtn) return;
    submitBtn.disabled = loading;
    submitBtn.classList.toggle('btn--loading', loading);
  }

  // ===========================================================================
  // VALIDAZIONE (stessa policy di register.js Step 3)
  // ===========================================================================

  function validateForm() {
    let valid = true;
    clearFieldError(fieldPassword, passwordError);
    clearFieldError(fieldConferma, confermaError);

    const pwd     = passwordInput.value;
    const confirm = confermaInput.value;

    if (!pwd) {
      setFieldError(fieldPassword, passwordError, 'Inserisci una password.');
      valid = false;
    } else if (!analyzePassword(pwd).reqs.length) {
      setFieldError(fieldPassword, passwordError, 'La password deve avere almeno 8 caratteri.');
      valid = false;
    }

    if (!confirm) {
      setFieldError(fieldConferma, confermaError, 'Ripeti la password.');
      valid = false;
    } else if (pwd !== confirm) {
      setFieldError(fieldConferma, confermaError, 'Le password non corrispondono.');
      valid = false;
    }

    return valid;
  }

  // ===========================================================================
  // SUBMIT
  // ===========================================================================

  async function handleSubmit(event) {
    event.preventDefault();
    hideGlobalError();

    if (!validateForm()) return;

    setSubmitLoading(true);

    try {
      const res = await fetch(API_CONFERMA, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          token,
          nuovaPassword: passwordInput.value,
          confermaPassword: confermaInput.value,
        }),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        showSuccesso();
        return;
      }

      if (res.status === 404) {
        // Token inesistente: non ha senso lasciare il form, mostriamo lo
        // stesso stato di "link non valido" del caricamento pagina.
        showTokenMancante(data?.message);
        return;
      }

      showGlobalError(data?.message ?? 'Errore del server. Riprova tra qualche momento.');
    } catch (_) {
      showGlobalError('Impossibile contattare il server. Verifica la connessione e riprova.');
    } finally {
      setSubmitLoading(false);
    }
  }

  // ===========================================================================
  // STATI PAGINA
  // ===========================================================================

  function showTokenMancante(message) {
    if (stepForm) stepForm.hidden = true;
    if (stepSuccesso) stepSuccesso.hidden = true;
    if (stepTokenMancante) {
      stepTokenMancante.hidden = false;
      if (message) {
        const subtitle = stepTokenMancante.querySelector('.form-header__subtitle');
        if (subtitle) subtitle.textContent = message;
      }
    }
  }

  function showSuccesso() {
    if (stepForm) stepForm.hidden = true;
    if (stepTokenMancante) stepTokenMancante.hidden = true;
    if (stepSuccesso) stepSuccesso.hidden = false;

    let countdown = 3;
    if (redirectCountdown) redirectCountdown.textContent = String(countdown);

    const timer = setInterval(() => {
      countdown -= 1;
      if (redirectCountdown) redirectCountdown.textContent = String(countdown);
      if (countdown <= 0) {
        clearInterval(timer);
        window.location.href = 'login.html';
      }
    }, 1000);
  }

  // ===========================================================================
  // TOGGLE VISIBILITÀ PASSWORD (identico a register.js/login.js)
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
  // INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    const params = new URLSearchParams(window.location.search);
    token = params.get('token') || '';

    if (!token) {
      showTokenMancante();
      return;
    }

    if (stepForm) stepForm.hidden = false;

    if (resetForm) resetForm.addEventListener('submit', handleSubmit);
    if (passwordInput) {
      passwordInput.addEventListener('input', () => updatePasswordStrength(passwordInput.value));
    }

    initTogglePassword('togglePassword', passwordInput);
    initTogglePassword('toggleConferma', confermaInput);
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
