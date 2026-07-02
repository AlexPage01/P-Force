/**
 * =============================================================================
 * P-FORCE  |  workout-timer.js
 *
 * Modulo "Workout Timer" — cronometro di sessione + countdown di recupero,
 * usato nella tab "Sessione di oggi" della sezione Allenamenti.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — View layer) ─────────────────────────────────
 *   Puro View: nessuna logica di dominio qui dentro. Il timer locale è uno
 *   specchio "ottimistico" di ciò che accadrà server-side su WorkoutSession:
 *
 *     - START  → rispecchia WorkoutSession::avviaSessione()  (PIANIFICATA → ATTIVA)
 *     - PAUSA  → concetto solo-client (il DB non ha uno stato "in pausa":
 *                la sessione resta ATTIVA; la pausa sospende solo il
 *                cronometro visivo, la durata reale viene comunque
 *                ricalcolata server-side da dataInizio/dataFine)
 *     - RESET  → azzera il cronometro locale; NON tocca lo stato server
 *                (non equivale a interrompiSessione(): è un "ricomincia
 *                il conteggio", utile se il Cliente ha aperto la pagina
 *                per errore prima di allenarsi davvero)
 *     - RECUPERO → countdown indipendente fra una serie e l'altra, puro
 *                  ausilio UX, non persistito lato server
 *
 *   Il calcolo autorevole della durata sessione resta SEMPRE
 *   WorkoutSession::getDurataSec() (now() - dataInizio_ lato C++): questo
 *   timer è un readout client-side per UX, non la fonte di verità.
 *
 * ─── ENDPOINT BACKEND ATTESI (WorkoutController) ─────────────────────────────
 *   POST /api/workout/sessione/avvia        → avviaSessione()       (PIANIFICATA → ATTIVA)
 *   POST /api/workout/sessione/completa      → completaSessione()   (ATTIVA → COMPLETATA)
 *   POST /api/workout/sessione/interrompi     → interrompiSessione() (ATTIVA → INTERROTTA)
 *
 *   Tutte le chiamate sono "best effort": se il backend non risponde il
 *   timer continua a funzionare solo lato client (stesso pattern difensivo
 *   già adottato in dashboard-cliente.js / progress-charts.js).
 *
 * ─── PERSISTENZA LOCALE (resilienza a refresh accidentale) ───────────────────
 *   Lo stato del cronometro (running/paused, secondi trascorsi, timestamp
 *   di riferimento) viene salvato in sessionStorage — non in localStorage,
 *   per non sopravvivere oltre la tab/sessione browser corrente, e mai in
 *   localStorage persistente per dati legati a una sessione di allenamento
 *   che ha un suo ciclo di vita server-side ben preciso.
 *
 * Pattern: IIFE, ES2020, nessuna dipendenza esterna.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceWorkoutTimer() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const API = {
    avviaSessione:      '/api/workout/sessione/avvia',
    completaSessione:    '/api/workout/sessione/completa',
    interrompiSessione:  '/api/workout/sessione/interrompi',
  };

  /** Chiave sessionStorage per la resilienza al refresh. */
  const STORAGE_KEY = 'pforce_workout_timer_state_v1';

  /** Durate predefinite (in secondi) per i pulsanti rapidi del recupero. */
  const REST_PRESETS_SEC = [30, 60, 90, 120];

  /** Durata di default del countdown di recupero se non specificata. */
  const DEFAULT_REST_SEC = 90;

  /** Soglia (secondi residui) sotto la quale il countdown lampeggia in rosso. */
  const REST_WARNING_THRESHOLD_SEC = 10;

  // ===========================================================================
  // 2. STATO LOCALE DEL MODULO
  // ===========================================================================

  /**
   * Stato del cronometro principale di sessione.
   * @type {{
   *   status: 'idle'|'running'|'paused',
   *   elapsedMs: number,        // tempo accumulato fino all'ultima pausa
   *   startedAtMs: number|null, // timestamp Date.now() dell'ultimo (ri)avvio
   *   idSessione: number|null,  // id WorkoutSession lato server, se già creata
   * }}
   */
  let sessionTimerState = {
    status: 'idle',
    elapsedMs: 0,
    startedAtMs: null,
    idSessione: null,
  };

  /**
   * Stato del countdown di recupero, indipendente dal cronometro principale:
   * un Cliente può mettere in pausa l'allenamento e il recupero resta
   * un timer a parte (sono due concetti distinti anche nel dominio reale).
   * @type {{
   *   status: 'idle'|'running'|'paused',
   *   totalSec: number,
   *   remainingMs: number,
   *   lastTickMs: number|null,
   * }}
   */
  let restTimerState = {
    status: 'idle',
    totalSec: DEFAULT_REST_SEC,
    remainingMs: DEFAULT_REST_SEC * 1000,
    lastTickMs: null,
  };

  /** ID dei requestAnimationFrame attivi, per poterli cancellare in modo pulito. */
  let sessionRafId = null;
  let restRafId = null;

  /** Riferimenti DOM, risolti in init() per evitare query ripetute ad ogni tick. */
  const dom = {};

  /** Audio per il segnale acustico di fine recupero (generato via WebAudio, no asset esterni). */
  let audioCtx = null;

  // ===========================================================================
  // 3. UTILITY: FORMATTAZIONE TEMPO
  // ===========================================================================

  /**
   * Formatta millisecondi in mm:ss (o hh:mm:ss se supera l'ora), per il
   * cronometro principale di sessione.
   * @param {number} ms
   */
  function formatElapsed(ms) {
    const totalSec = Math.floor(ms / 1000);
    const h = Math.floor(totalSec / 3600);
    const m = Math.floor((totalSec % 3600) / 60);
    const s = totalSec % 60;
    const pad = (n) => String(n).padStart(2, '0');
    return h > 0 ? `${pad(h)}:${pad(m)}:${pad(s)}` : `${pad(m)}:${pad(s)}`;
  }

  /**
   * Formatta millisecondi in m:ss per il countdown di recupero (sempre
   * sotto i 10 minuti in pratica, niente bisogno delle ore).
   * @param {number} ms
   */
  function formatRest(ms) {
    const totalSec = Math.max(0, Math.ceil(ms / 1000));
    const m = Math.floor(totalSec / 60);
    const s = totalSec % 60;
    return `${m}:${String(s).padStart(2, '0')}`;
  }

  // ===========================================================================
  // 4. CRONOMETRO DI SESSIONE — START / PAUSA / RESET
  // ===========================================================================

  /**
   * Avvia (o riprende dopo pausa) il cronometro di sessione.
   * Allo start "a freddo" (status idle) notifica il backend per la
   * transizione di stato WorkoutSession PIANIFICATA → ATTIVA.
   */
  async function startSessionTimer() {
    if (sessionTimerState.status === 'running') return;

    const isColdStart = sessionTimerState.status === 'idle';

    sessionTimerState.status = 'running';
    sessionTimerState.startedAtMs = Date.now();
    persistSessionState();
    updateSessionButtonsUI();
    runSessionTick();

    if (isColdStart) {
      await notificaAvvioSessione();
    }
  }

  /**
   * Mette in pausa il cronometro: consolida il tempo trascorso in
   * elapsedMs e ferma il tick. Il timer di recupero NON viene toccato:
   * sono due timer indipendenti.
   */
  function pauseSessionTimer() {
    if (sessionTimerState.status !== 'running') return;

    sessionTimerState.elapsedMs += Date.now() - sessionTimerState.startedAtMs;
    sessionTimerState.startedAtMs = null;
    sessionTimerState.status = 'paused';

    cancelAnimationFrame(sessionRafId);
    persistSessionState();
    updateSessionButtonsUI();
    renderSessionDisplay();
  }

  /**
   * Azzera completamente il cronometro di sessione (torna a idle, 00:00).
   * Operazione esclusivamente locale: non invia alcuna richiesta al
   * backend, perché non corrisponde a nessuna transizione valida della
   * state machine WorkoutSession (vedi nota in testa al file).
   */
  function resetSessionTimer() {
    cancelAnimationFrame(sessionRafId);
    sessionTimerState = {
      status: 'idle',
      elapsedMs: 0,
      startedAtMs: null,
      idSessione: sessionTimerState.idSessione, // l'id sessione server, se esiste, resta valido
    };
    persistSessionState();
    updateSessionButtonsUI();
    renderSessionDisplay();
  }

  /** Loop di rendering del cronometro principale, sincronizzato a requestAnimationFrame. */
  function runSessionTick() {
    if (sessionTimerState.status !== 'running') return;
    renderSessionDisplay();
    sessionRafId = requestAnimationFrame(runSessionTick);
  }

  /** Calcola il tempo trascorso corrente e aggiorna il DOM del cronometro. */
  function renderSessionDisplay() {
    if (!dom.sessionTimeDisplay) return;

    const liveElapsed = sessionTimerState.status === 'running'
      ? sessionTimerState.elapsedMs + (Date.now() - sessionTimerState.startedAtMs)
      : sessionTimerState.elapsedMs;

    dom.sessionTimeDisplay.textContent = formatElapsed(liveElapsed);
  }

  /** Aggiorna lo stato abilitato/disabilitato e l'etichetta dei tre pulsanti principali. */
  function updateSessionButtonsUI() {
    const { status } = sessionTimerState;

    if (dom.startBtn) {
      dom.startBtn.disabled = status === 'running';
      dom.startBtn.textContent = status === 'paused' ? 'Riprendi' : 'Avvia';
    }
    if (dom.pauseBtn) {
      dom.pauseBtn.disabled = status !== 'running';
    }
    if (dom.resetBtn) {
      dom.resetBtn.disabled = status === 'idle';
    }
    if (dom.sessionStatusBadge) {
      dom.sessionStatusBadge.textContent =
        status === 'running' ? 'In corso' : (status === 'paused' ? 'In pausa' : 'Non avviata');
      dom.sessionStatusBadge.classList.toggle('timer-badge--active', status === 'running');
      dom.sessionStatusBadge.classList.toggle('timer-badge--paused', status === 'paused');
    }
  }

  // ===========================================================================
  // 5. COUNTDOWN DI RECUPERO
  // ===========================================================================

  /**
   * Avvia (o riprende) il countdown di recupero con la durata correntemente
   * impostata (totalSec), tipicamente selezionata tramite i preset rapidi
   * o l'input numerico personalizzato.
   */
  function startRestTimer() {
    if (restTimerState.status === 'running') return;

    if (restTimerState.status === 'idle') {
      restTimerState.remainingMs = restTimerState.totalSec * 1000;
    }
    restTimerState.status = 'running';
    restTimerState.lastTickMs = Date.now();
    updateRestButtonsUI();
    runRestTick();
  }

  /** Mette in pausa il countdown di recupero, congelando il tempo residuo. */
  function pauseRestTimer() {
    if (restTimerState.status !== 'running') return;
    restTimerState.status = 'paused';
    cancelAnimationFrame(restRafId);
    updateRestButtonsUI();
  }

  /** Azzera il countdown di recupero riportandolo alla durata totale impostata. */
  function resetRestTimer() {
    cancelAnimationFrame(restRafId);
    restTimerState.status = 'idle';
    restTimerState.remainingMs = restTimerState.totalSec * 1000;
    updateRestButtonsUI();
    renderRestDisplay();
    setRestRingProgress(1);
  }

  /**
   * Imposta una nuova durata totale per il recupero (da preset o input
   * manuale) e resetta il countdown a quella durata.
   * @param {number} seconds
   */
  function setRestDuration(seconds) {
    const clamped = Math.max(5, Math.min(900, Math.round(seconds)));
    restTimerState.totalSec = clamped;
    resetRestTimer();

    // Sincronizza i pulsanti preset: evidenzia quello corrispondente, se esiste.
    if (dom.restPresetButtons) {
      dom.restPresetButtons.forEach((btn) => {
        const presetVal = parseInt(btn.dataset.restSeconds, 10);
        btn.classList.toggle('timer-preset--active', presetVal === clamped);
      });
    }
    if (dom.restCustomInput) {
      dom.restCustomInput.value = clamped;
    }
  }

  /** Loop di tick del countdown di recupero. */
  function runRestTick() {
    if (restTimerState.status !== 'running') return;

    const now = Date.now();
    const delta = now - restTimerState.lastTickMs;
    restTimerState.lastTickMs = now;
    restTimerState.remainingMs = Math.max(0, restTimerState.remainingMs - delta);

    renderRestDisplay();

    if (restTimerState.remainingMs <= 0) {
      onRestComplete();
      return;
    }

    restRafId = requestAnimationFrame(runRestTick);
  }

  /** Aggiorna il numero del countdown, l'anello di progresso e lo stato di warning. */
  function renderRestDisplay() {
    if (!dom.restTimeDisplay) return;

    dom.restTimeDisplay.textContent = formatRest(restTimerState.remainingMs);

    const progress = restTimerState.totalSec > 0
      ? restTimerState.remainingMs / (restTimerState.totalSec * 1000)
      : 0;
    setRestRingProgress(progress);

    const remainingSec = Math.ceil(restTimerState.remainingMs / 1000);
    const isWarning = restTimerState.status === 'running'
      && remainingSec <= REST_WARNING_THRESHOLD_SEC
      && remainingSec > 0;
    dom.restRingWrap?.classList.toggle('rest-ring--warning', isWarning);
  }

  /**
   * Aggiorna lo stroke-dashoffset dell'anello SVG di progresso del recupero.
   * @param {number} fraction  0..1 (1 = appena iniziato, 0 = scaduto)
   */
  function setRestRingProgress(fraction) {
    if (!dom.restRingProgress) return;
    const circumference = parseFloat(dom.restRingProgress.dataset.circumference || '0');
    const clamped = Math.max(0, Math.min(1, fraction));
    dom.restRingProgress.style.strokeDashoffset = String(circumference * (1 - clamped));
  }

  /** Gestisce la chiusura naturale del countdown: segnale acustico + UI di fine. */
  function onRestComplete() {
    restTimerState.status = 'idle';
    restTimerState.remainingMs = 0;
    updateRestButtonsUI();
    renderRestDisplay();
    playRestCompleteChime();
    flashRestComplete();
    // Il countdown si auto-resetta alla durata impostata dopo il flash,
    // pronto per il prossimo recupero senza richiedere un click extra.
    window.setTimeout(() => resetRestTimer(), 1400);
  }

  /** Aggiorna lo stato abilitato/disabilitato dei pulsanti del countdown recupero. */
  function updateRestButtonsUI() {
    const { status } = restTimerState;
    if (dom.restStartBtn) {
      dom.restStartBtn.disabled = status === 'running';
      dom.restStartBtn.textContent = status === 'paused' ? 'Riprendi' : 'Avvia recupero';
    }
    if (dom.restPauseBtn) {
      dom.restPauseBtn.disabled = status !== 'running';
    }
    if (dom.restResetBtn) {
      dom.restResetBtn.disabled = status === 'idle';
    }
  }

  /** Breve animazione/evidenziazione visiva quando il recupero termina. */
  function flashRestComplete() {
    if (!dom.restRingWrap) return;
    dom.restRingWrap.classList.remove('rest-ring--warning');
    dom.restRingWrap.classList.add('rest-ring--complete');
    window.setTimeout(() => dom.restRingWrap?.classList.remove('rest-ring--complete'), 1300);
  }

  /**
   * Segnale acustico di fine recupero generato via Web Audio API — niente
   * file audio esterni da gestire/caricare. Tre beep brevi ascendenti.
   * Fallisce silenziosamente se il browser blocca l'audio non interagito.
   */
  function playRestCompleteChime() {
    try {
      audioCtx = audioCtx || new (window.AudioContext || window.webkitAudioContext)();
      const frequencies = [880, 1046.5, 1318.5]; // La5, Do6, Mi6 — accordo breve e riconoscibile
      frequencies.forEach((freq, idx) => {
        const t0 = audioCtx.currentTime + idx * 0.14;
        const osc = audioCtx.createOscillator();
        const gain = audioCtx.createGain();
        osc.type = 'sine';
        osc.frequency.setValueAtTime(freq, t0);
        gain.gain.setValueAtTime(0.0001, t0);
        gain.gain.exponentialRampToValueAtTime(0.18, t0 + 0.02);
        gain.gain.exponentialRampToValueAtTime(0.0001, t0 + 0.18);
        osc.connect(gain).connect(audioCtx.destination);
        osc.start(t0);
        osc.stop(t0 + 0.2);
      });
    } catch (_) {
      // Web Audio non disponibile o bloccata: il feedback resta solo visivo.
    }
  }

  // ===========================================================================
  // 6. PERSISTENZA LOCALE (resilienza a refresh) — solo cronometro di sessione
  // ===========================================================================

  /** Salva lo stato del cronometro di sessione in sessionStorage. */
  function persistSessionState() {
    try {
      sessionStorage.setItem(STORAGE_KEY, JSON.stringify(sessionTimerState));
    } catch (_) {
      // sessionStorage non disponibile (es. modalità privata restrittiva): non bloccante.
    }
  }

  /** Ripristina lo stato del cronometro di sessione da sessionStorage, se presente. */
  function restoreSessionState() {
    try {
      const raw = sessionStorage.getItem(STORAGE_KEY);
      if (!raw) return;
      const saved = JSON.parse(raw);

      // Se era "running" al momento del salvataggio, il tempo trascorso
      // durante l'assenza (refresh, chiusura tab) va riassorbito in
      // elapsedMs prima di riprendere il tick, altrimenti il cronometro
      // "salterebbe indietro" visivamente.
      if (saved.status === 'running' && saved.startedAtMs) {
        saved.elapsedMs += Date.now() - saved.startedAtMs;
        saved.startedAtMs = Date.now();
      }
      sessionTimerState = saved;
    } catch (_) {
      // Stato corrotto o assente: si riparte da idle, nessun problema bloccante.
    }
  }

  // ===========================================================================
  // 7. CHIAMATE BACKEND (best-effort, non bloccanti)
  // ===========================================================================

  /**
   * Notifica il backend dell'avvio sessione (transizione WorkoutSession
   * PIANIFICATA → ATTIVA). Se il backend risponde con l'id sessione creata,
   * lo si conserva per le successive chiamate completa/interrompi.
   */
  async function notificaAvvioSessione() {
    try {
      const res = await fetch(API.avviaSessione, {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
      });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      if (data?.idSessione) {
        sessionTimerState.idSessione = data.idSessione;
        persistSessionState();
      }
    } catch (_) {
      // Nessun backend collegato: il timer continua a funzionare solo
      // lato client, coerente col pattern difensivo del resto del progetto.
    }
  }

  // ===========================================================================
  // 8. BINDING EVENTI DOM
  // ===========================================================================

  function bindEvents() {
    dom.startBtn?.addEventListener('click', startSessionTimer);
    dom.pauseBtn?.addEventListener('click', pauseSessionTimer);
    dom.resetBtn?.addEventListener('click', () => {
      if (sessionTimerState.elapsedMs > 0 || sessionTimerState.status !== 'idle') {
        const conferma = window.confirm('Azzerare il cronometro della sessione corrente?');
        if (!conferma) return;
      }
      resetSessionTimer();
    });

    dom.restStartBtn?.addEventListener('click', startRestTimer);
    dom.restPauseBtn?.addEventListener('click', pauseRestTimer);
    dom.restResetBtn?.addEventListener('click', resetRestTimer);

    dom.restPresetButtons?.forEach((btn) => {
      btn.addEventListener('click', () => {
        const seconds = parseInt(btn.dataset.restSeconds, 10);
        if (!Number.isNaN(seconds)) setRestDuration(seconds);
      });
    });

    dom.restCustomInput?.addEventListener('change', () => {
      const seconds = parseInt(dom.restCustomInput.value, 10);
      if (!Number.isNaN(seconds) && seconds > 0) {
        setRestDuration(seconds);
      } else {
        dom.restCustomInput.value = restTimerState.totalSec;
      }
    });

    // Scorciatoia da tastiera: barra spaziatrice = start/pausa sessione,
    // utile durante l'allenamento quando lo schermo è lontano (es. su un
    // tablet appoggiato). Attiva solo quando il focus non è su un campo
    // di input testuale, per non interferire con form altrove in pagina.
    document.addEventListener('keydown', (ev) => {
      if (ev.code !== 'Space') return;
      if (!dom.timerWidget || dom.timerWidget.closest('.page-section[hidden]')) return;
      const tag = document.activeElement?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'BUTTON') return;
      ev.preventDefault();
      sessionTimerState.status === 'running' ? pauseSessionTimer() : startSessionTimer();
    });
  }

  // ===========================================================================
  // 9. INIZIALIZZAZIONE
  // ===========================================================================

  let initialized = false;

  function resolveDom() {
    dom.timerWidget        = document.getElementById('workoutTimerWidget');
    dom.sessionTimeDisplay = document.getElementById('sessionTimeDisplay');
    dom.sessionStatusBadge = document.getElementById('sessionTimerStatusBadge');
    dom.startBtn            = document.getElementById('timerStartBtn');
    dom.pauseBtn            = document.getElementById('timerPauseBtn');
    dom.resetBtn            = document.getElementById('timerResetBtn');

    dom.restTimeDisplay   = document.getElementById('restTimeDisplay');
    dom.restRingWrap      = document.getElementById('restRingWrap');
    dom.restRingProgress  = document.getElementById('restRingProgress');
    dom.restStartBtn       = document.getElementById('restStartBtn');
    dom.restPauseBtn       = document.getElementById('restPauseBtn');
    dom.restResetBtn       = document.getElementById('restResetBtn');
    dom.restCustomInput    = document.getElementById('restCustomInput');
    dom.restPresetButtons  = Array.from(document.querySelectorAll('.timer-preset[data-rest-seconds]'));
  }

  /** Inizializza la circonferenza dell'anello SVG di progresso recupero. */
  function setupRestRing() {
    if (!dom.restRingProgress) return;
    const radius = parseFloat(dom.restRingProgress.getAttribute('r') || '0');
    const circumference = 2 * Math.PI * radius;
    dom.restRingProgress.dataset.circumference = String(circumference);
    dom.restRingProgress.style.strokeDasharray = String(circumference);
    setRestRingProgress(1);
  }

  function init() {
    if (initialized) return;
    initialized = true;

    resolveDom();
    if (!dom.timerWidget) return; // widget non presente in questa pagina: no-op sicuro

    setupRestRing();
    restoreSessionState();
    bindEvents();

    updateSessionButtonsUI();
    renderSessionDisplay();
    if (sessionTimerState.status === 'running') runSessionTick();

    updateRestButtonsUI();
    renderRestDisplay();
  }

  document.addEventListener('DOMContentLoaded', init);

  // API pubblica minima, per integrazione con altri moduli (es. saveSessionBtn
  // in dashboard-cliente.js potrebbe voler leggere il tempo trascorso finale,
  // o forzare un avvio quando l'utente clicca "Inizia allenamento").
  window.PForceWorkoutTimer = {
    init,
    start: startSessionTimer,
    pause: pauseSessionTimer,
    reset: resetSessionTimer,
    getElapsedMs: () =>
      sessionTimerState.status === 'running'
        ? sessionTimerState.elapsedMs + (Date.now() - sessionTimerState.startedAtMs)
        : sessionTimerState.elapsedMs,
    startRest: startRestTimer,
    setRestDuration,
  };

})();
