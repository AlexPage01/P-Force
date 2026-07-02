/**
 * =============================================================================
 * P-FORCE  |  recovery.js
 *
 * Logica View per la pagina "Password dimenticata" (gui/recovery.html).
 * Flusso a due step, entrambi sulla stessa pagina (nessun reload):
 *
 *   1. L'utente inserisce la propria email.
 *   2. POST /api/auth/password-reset/richiedi → AuthController::richiediResetPassword()
 *      Il backend risponde SEMPRE con lo stesso messaggio generico (per non
 *      rivelare quali email sono registrate), ma se l'account esiste include
 *      anche "resetToken" nella risposta.
 *
 * IMPORTANTE — nessuna email reale viene inviata: questo progetto
 * universitario non ha un server SMTP configurato. Se "resetToken" è
 * presente, costruiamo qui il link a reset-password.html e lo mostriamo
 * direttamente a video, simulando ciò che in produzione arriverebbe via
 * email (vedi il box "alert--warning" in recovery.html).
 *
 * Pattern: IIFE, nessuna dipendenza esterna, stesso stile di login.js/register.js.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceRecovery() {

  const API_RICHIEDI = '/api/auth/password-reset/richiedi';

  const EMAIL_REGEX = /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/;

  // ===========================================================================
  // RIFERIMENTI DOM
  // ===========================================================================

  const stepRichiesta = document.getElementById('stepRichiesta');
  const stepEsito      = document.getElementById('stepEsito');
  const esitoSubtitle  = document.getElementById('esitoSubtitle');

  const simulatedEmailBox  = document.getElementById('simulatedEmailBox');
  const simulatedResetLink = document.getElementById('simulatedResetLink');

  const recoveryForm      = document.getElementById('recoveryForm');
  const emailInput        = document.getElementById('email');
  const fieldEmail        = document.getElementById('fieldEmail');
  const emailError        = document.getElementById('emailError');

  const recoveryError     = document.getElementById('recoveryError');
  const recoveryErrorText = document.getElementById('recoveryErrorText');

  const submitBtn = document.getElementById('submitBtn');

  // ===========================================================================
  // UTILITY: ERRORI CAMPO / GLOBALI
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
    if (!recoveryError || !recoveryErrorText) return;
    recoveryErrorText.textContent = message;
    recoveryError.hidden = false;
  }

  function hideGlobalError() {
    if (recoveryError) recoveryError.hidden = true;
  }

  function setSubmitLoading(loading) {
    if (!submitBtn) return;
    submitBtn.disabled = loading;
    submitBtn.classList.toggle('btn--loading', loading);
  }

  // ===========================================================================
  // VALIDAZIONE CLIENT-SIDE (solo formato — l'esistenza dell'account non è
  // verificabile lato client per design: vedi nota su user enumeration)
  // ===========================================================================

  function validateEmailField() {
    clearFieldError(fieldEmail, emailError);

    const value = emailInput.value.trim();
    if (!value) {
      setFieldError(fieldEmail, emailError, 'Inserisci la tua email.');
      return null;
    }
    if (!EMAIL_REGEX.test(value)) {
      setFieldError(fieldEmail, emailError, 'Inserisci un indirizzo email valido.');
      return null;
    }
    return value;
  }

  // ===========================================================================
  // SUBMIT
  // ===========================================================================

  async function handleSubmit(event) {
    event.preventDefault();
    hideGlobalError();

    const email = validateEmailField();
    if (!email) return;

    setSubmitLoading(true);

    try {
      const res = await fetch(API_RICHIEDI, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ email }),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showGlobalError(data?.message ?? 'Errore del server. Riprova tra qualche momento.');
        return;
      }

      showEsito(data);
    } catch (_) {
      showGlobalError('Impossibile contattare il server. Verifica la connessione e riprova.');
    } finally {
      setSubmitLoading(false);
    }
  }

  /**
   * Passa allo step di esito. Costruisce e mostra il link di reset SOLO se
   * il backend ha incluso "resetToken" nella risposta (cioè solo se l'email
   * corrisponde davvero a un account — ma il messaggio testuale resta
   * generico in entrambi i casi, per non rivelare l'esistenza dell'account).
   * @param {{ message?: string, resetToken?: string }} data
   */
  function showEsito(data) {
    if (stepRichiesta) stepRichiesta.hidden = true;
    if (stepEsito) stepEsito.hidden = false;

    if (esitoSubtitle && data?.message) {
      esitoSubtitle.textContent = data.message;
    }

    if (data?.resetToken && simulatedEmailBox && simulatedResetLink) {
      const link = `${window.location.origin}/reset-password.html?token=${encodeURIComponent(data.resetToken)}`;
      simulatedResetLink.href = link;
      simulatedResetLink.textContent = link;
      simulatedEmailBox.hidden = false;
    }
  }

  // ===========================================================================
  // INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    if (recoveryForm) {
      recoveryForm.addEventListener('submit', handleSubmit);
    }
    if (emailInput) {
      emailInput.addEventListener('input', () => clearFieldError(fieldEmail, emailError));
    }
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
