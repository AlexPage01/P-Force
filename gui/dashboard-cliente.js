/**
 * =============================================================================
 * P-FORCE  |  dashboard-cliente.js
 *
 * Logica View per la Dashboard Cliente — SPA a singola pagina con sezioni
 * commutabili via JS (no reload), in linea con l'architettura MVC del
 * progetto: questa view dialoga con i seguenti controller C++ via REST.
 *
 * ENDPOINT REALMENTE CABLATI (vedi elenco in cima a src/main.cpp, 25/38):
 *   GET  /api/auth/session             → sessione corrente (id, nome, ruolo...)
 *   POST /api/auth/logout              → AuthController::logout
 *   POST /api/auth/cambia-password     → AuthController::cambiaPassword
 *   GET  /api/workout/storico          → WorkoutController::assegnazioniCliente
 *   GET  /api/workout/sessione-oggi    → WorkoutController::schedaOggi + sessioneAttivaCliente
 *   POST /api/workout/sessione/avvia   → WorkoutController::avviaSessione
 *   POST /api/workout/sessione/salva   → WorkoutController::registraEsercizioSessione
 *   POST /api/workout/sessione/completa → WorkoutController::completaSessione
 *   POST /api/workout/sessione/interrompi → WorkoutController::interrompiSessione
 *   GET  /api/nutrition/piano-attivo   → NutritionController::assegnazioniCliente + visualizzaPiano
 *   GET  /api/progressi/storico        → ProgressController::storicoProgressi
 *   POST /api/progressi/nuova-misurazione → ProgressController::registraProgresso
 *   GET  /api/feedback/miei            → FeedbackController::feedbackDelCliente
 *   POST /api/feedback/invia           → FeedbackController::inserisciFeedback
 *   GET  /api/profilo/me               → UserController::trovaPerId + profiloCliente
 *   POST /api/profilo/anagrafica       → UserController::modificaAnagrafica
 *   POST /api/profilo/dati-fisici      → UserController::modificaProfiloCliente
 *   GET  /api/obiettivi                → lookup tabella 'obiettivi'
 *
 * ENDPOINT NON ANCORA CABLATI (usati dal mock originale, ora rimossi da qui):
 *   /api/feedback/da-lasciare, /api/feedback/ricevuti — le sezioni
 *   corrispondenti mostrano uno stato vuoto onesto (vedi renderEmptyState)
 *   invece di dati statici finti. Il tab "Scheda completa" di Allenamenti
 *   resta un placeholder per lo stesso motivo: mostrerebbe il programma su
 *   tutte le settimane, ma nessun endpoint espone ancora
 *   WorkoutController::visualizzaAllenamento (solo "oggi" è cablato).
 *   La sezione Nutrizione non ha una vista "aderenza" (bar-chart previsto
 *   dal mockup originale, vedi .bar-chart in dashboard-cliente.css): lo
 *   schema non traccia i pasti effettivamente consumati dal cliente, solo
 *   quelli prescritti dal piano — un dato del genere sarebbe finto.
 *
 * La sezione "Da lasciare" del tab Feedback è ricostruita lato client
 * incrociando /api/workout/storico (assegnazioni con stato='completato')
 * con /api/feedback/miei (per escludere quelle già valutate), perché non
 * esiste un endpoint dedicato sul backend.
 *
 * Pattern: IIFE, ES2020, nessuna dipendenza esterna.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceDashboardCliente() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const API = {
    sessioneCorrente:  '/api/auth/session',
    logout:            '/api/auth/logout',
    storicoWorkout:    '/api/workout/storico',       // ?idCliente=
    storicoProgressi:  '/api/progressi/storico',     // ?idCliente=
    nuovaMisurazione:  '/api/progressi/nuova-misurazione',
    eliminaMisurazione:'/api/progressi/elimina',
    feedbackMiei:       '/api/feedback/miei',        // ?idCliente=
    inviaFeedback:      '/api/feedback/invia',
    profiloMe:          '/api/profilo/me',
    profiloAnagrafica:  '/api/profilo/anagrafica',
    profiloDatiFisici:  '/api/profilo/dati-fisici',
    obiettivi:          '/api/obiettivi',
    cambiaPassword:     '/api/auth/cambia-password',
    sessioneOggi:       '/api/workout/sessione-oggi',
    sessioneAvvia:      '/api/workout/sessione/avvia',
    sessioneSalva:      '/api/workout/sessione/salva',
    sessioneCompleta:   '/api/workout/sessione/completa',
    sessioneInterrompi: '/api/workout/sessione/interrompi',
    pianoAttivo:        '/api/nutrition/piano-attivo',
  };

  const MOBILE_BREAKPOINT = 960;

  const MONTH_ABBR_IT = [
    'gen', 'feb', 'mar', 'apr', 'mag', 'giu',
    'lug', 'ago', 'set', 'ott', 'nov', 'dic',
  ];
  const MONTH_NAMES_IT = [
    'gennaio', 'febbraio', 'marzo', 'aprile', 'maggio', 'giugno',
    'luglio', 'agosto', 'settembre', 'ottobre', 'novembre', 'dicembre',
  ];
  const DAY_NAMES_IT = [
    'Domenica', 'Lunedì', 'Martedì', 'Mercoledì', 'Giovedì', 'Venerdì', 'Sabato',
  ];

  const STATO_BADGE_CLASS = {
    attivo:     'green',
    completato: 'blue',
    sospeso:    'amber',
    annullato:  'gray',
  };

  // ===========================================================================
  // 2. STATO LOCALE
  // ===========================================================================

  /** Sezione attualmente visibile. */
  let activeSection = 'overview';

  /** Rating selezionato nel form feedback (0 = nessuno). */
  let selectedRating = 0;

  /** Sessione utente reale, caricata da GET /api/auth/session. */
  let currentUser = null;

  /** Programma su cui si sta per lasciare un feedback (tab "Da lasciare"). */
  let selectedFeedbackTarget = null; // { idProgramma, titolo }

  /** Cache in-memory per evitare fetch duplicate tra sezioni che condividono dati. */
  const dataCache = {
    workout: null,
    progressi: null,
    feedback: null,
    profilo: null,
    obiettivi: null,
    pianoAttivo: null,
  };

  // ===========================================================================
  // 3. RIFERIMENTI DOM
  // ===========================================================================

  const sidebar         = document.getElementById('sidebar');
  const sidebarOverlay   = document.getElementById('sidebarOverlay');
  const menuBtn          = document.getElementById('menuBtn');
  const navItems         = document.querySelectorAll('.nav-item[data-section]');
  const sections         = document.querySelectorAll('.page-section');

  const todayDateEl      = document.getElementById('todayDate');
  const userNameEl       = document.getElementById('userName');
  const userAvatarEl     = document.getElementById('userAvatar');

  const notifBtn         = document.getElementById('notifBtn');
  const notifDot         = document.getElementById('notifDot');

  const ratingInput      = document.getElementById('ratingInput');
  const ratingLabel      = document.getElementById('ratingLabel');
  const feedbackForm     = document.getElementById('feedbackForm');
  const feedbackText     = document.getElementById('feedbackText');
  const charCount        = document.getElementById('charCount');
  const submitFeedbackBtn= document.getElementById('submitFeedbackBtn');
  const feedbackFormCard = document.getElementById('feedbackFormCard');
  const feedbackFormTarget = document.getElementById('feedbackFormTarget');

  const toastContainer   = document.getElementById('toastContainer');
  const logoutLink       = document.getElementById('logoutLink');

  /** Sezioni per cui i dati sono già stati caricati (evita richieste duplicate). */
  const loadedSections = new Set();

  // ===========================================================================
  // 4. NAVIGAZIONE TRA SEZIONI (SPA-style)
  // ===========================================================================

  /**
   * Mostra la sezione richiesta e nasconde le altre.
   * @param {string} sectionId - es. 'allenamenti', 'nutrizione', ecc.
   */
  function showSection(sectionId) {
    sections.forEach((section) => {
      const isTarget = section.id === `section-${sectionId}`;
      section.hidden = !isTarget;
      section.classList.toggle('page-section--active', isTarget);
    });

    navItems.forEach((item) => {
      const isActive = item.dataset.section === sectionId;
      item.classList.toggle('nav-item--active', isActive);
    });

    activeSection = sectionId;

    // Aggiorna l'URL hash senza causare scroll (per bookmark/condivisione)
    history.replaceState(null, '', `#${sectionId}`);

    // Chiudi la sidebar su mobile dopo la selezione
    if (window.innerWidth < MOBILE_BREAKPOINT) {
      closeSidebar();
    }

    // Sposta il focus all'inizio della sezione per accessibilità
    const sectionEl = document.getElementById(`section-${sectionId}`);
    if (sectionEl) {
      const heading = sectionEl.querySelector('h1, h2');
      if (heading) heading.setAttribute('tabindex', '-1');
    }

    // Carica dati dinamici quando si entra nella sezione (lazy-load)
    loadSectionData(sectionId);
  }

  /** Inizializza i click handler della sidebar e i bottoni "vai a" statici. */
  function initSidebarNavigation() {
    navItems.forEach((item) => {
      item.addEventListener('click', () => {
        showSection(item.dataset.section);
      });
    });

    bindGotoButtons(document);

    // Supporto deep-link via hash URL (#nutrizione, #progressi, ecc.)
    const initialHash = window.location.hash.replace('#', '');
    const validSections = ['overview', 'allenamenti', 'nutrizione', 'progressi', 'feedback', 'profilo'];
    if (initialHash && validSections.includes(initialHash)) {
      showSection(initialHash);
    }
  }

  /**
   * Collega i bottoni "vai a" (data-goto) presenti in `scope`. Va richiamata
   * anche dopo aver iniettato markup dinamico (es. la card programma attivo),
   * perché quei bottoni non esistono ancora al primo giro di querySelectorAll.
   * @param {ParentNode} scope
   */
  function bindGotoButtons(scope) {
    scope.querySelectorAll('[data-goto]').forEach((btn) => {
      if (btn.dataset.gotoBound) return;
      btn.dataset.gotoBound = '1';
      btn.addEventListener('click', () => showSection(btn.dataset.goto));
    });
  }

  // ===========================================================================
  // 5. SIDEBAR MOBILE (drawer)
  // ===========================================================================

  function openSidebar() {
    sidebar.classList.add('sidebar--open');
    sidebarOverlay.classList.add('sidebar-overlay--visible');
    menuBtn.setAttribute('aria-expanded', 'true');
  }

  function closeSidebar() {
    sidebar.classList.remove('sidebar--open');
    sidebarOverlay.classList.remove('sidebar-overlay--visible');
    menuBtn.setAttribute('aria-expanded', 'false');
  }

  function initMobileSidebar() {
    menuBtn.addEventListener('click', () => {
      const isOpen = sidebar.classList.contains('sidebar--open');
      isOpen ? closeSidebar() : openSidebar();
    });

    sidebarOverlay.addEventListener('click', closeSidebar);

    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') closeSidebar();
    });

    window.addEventListener('resize', () => {
      if (window.innerWidth >= MOBILE_BREAKPOINT) closeSidebar();
    });
  }

  // ===========================================================================
  // 6. TABS (allenamenti / feedback)
  // ===========================================================================

  function initTabs() {
    const tabGroups = document.querySelectorAll('.tabs');

    tabGroups.forEach((group) => {
      const tabs = group.querySelectorAll('.tab');

      tabs.forEach((tab) => {
        tab.addEventListener('click', () => {
          const targetId = tab.dataset.tab;

          tabs.forEach((t) => {
            t.classList.remove('tab--active');
            t.setAttribute('aria-selected', 'false');
          });

          tab.classList.add('tab--active');
          tab.setAttribute('aria-selected', 'true');

          const sectionEl = group.closest('.page-section');
          const allPanels = sectionEl.querySelectorAll('.tab-panel');

          allPanels.forEach((panel) => {
            const isTarget = panel.id === `tab-${targetId}`;
            panel.hidden = !isTarget;
            panel.classList.toggle('tab-panel--active', isTarget);
          });
        });
      });
    });
  }

  // ===========================================================================
  // 7. FEEDBACK — Rating a stelle
  // ===========================================================================

  function initRatingInput() {
    if (!ratingInput) return;

    const stars = ratingInput.querySelectorAll('.rating-input__star');

    stars.forEach((star) => {
      star.addEventListener('click', () => {
        selectedRating = parseInt(star.dataset.rating, 10);
        updateStarsDisplay(stars, selectedRating);
      });

      star.addEventListener('mouseenter', () => {
        updateStarsDisplay(stars, parseInt(star.dataset.rating, 10));
      });
    });

    ratingInput.addEventListener('mouseleave', () => {
      updateStarsDisplay(stars, selectedRating);
    });

    stars.forEach((star) => {
      star.addEventListener('keydown', (e) => {
        const current = parseInt(star.dataset.rating, 10);
        if (e.key === 'ArrowRight' && current < 5) {
          stars[current].focus();
        } else if (e.key === 'ArrowLeft' && current > 1) {
          stars[current - 2].focus();
        }
      });
    });
  }

  /**
   * @param {NodeListOf<Element>} stars
   * @param {number} rating
   */
  function updateStarsDisplay(stars, rating) {
    const labels = ['', 'Pessimo', 'Scarso', 'Sufficiente', 'Buono', 'Eccellente'];

    stars.forEach((star) => {
      const starValue = parseInt(star.dataset.rating, 10);
      const isActive = starValue <= rating;
      star.classList.toggle('rating-input__star--active', isActive);
      star.setAttribute('aria-pressed', String(starValue === rating));
    });

    ratingLabel.textContent = rating > 0
      ? `${labels[rating]} (${rating}/5)`
      : 'Seleziona una valutazione';
  }

  // ===========================================================================
  // 8. FEEDBACK — Contatore caratteri textarea
  // ===========================================================================

  function initFeedbackCharCounter() {
    if (!feedbackText || !charCount) return;

    feedbackText.addEventListener('input', () => {
      charCount.textContent = String(feedbackText.value.length);
    });
  }

  // ===========================================================================
  // 9. FEEDBACK — Submit form (POST /api/feedback/invia, reale)
  // ===========================================================================

  /**
   * Invia il feedback tramite FeedbackController::inserisciFeedback().
   * Il target (idProgramma) viene scelto cliccando "Lascia un feedback" su
   * uno dei programmi completati e non ancora valutati (vedi renderPendingFeedback).
   */
  async function handleFeedbackSubmit(event) {
    event.preventDefault();

    if (!selectedFeedbackTarget) {
      showToast('Seleziona un contenuto da valutare prima di inviare.', 'error');
      return;
    }
    if (selectedRating === 0) {
      ratingLabel.textContent = 'Seleziona una valutazione prima di inviare.';
      ratingLabel.style.color = 'var(--color-red-text)';
      return;
    }

    const payload = {
      idCliente: currentUser.id,
      target:    'programma',
      idTarget:  selectedFeedbackTarget.idProgramma,
      voto:      selectedRating,
      commento:  feedbackText.value.trim(),
    };

    setButtonLoading(submitFeedbackBtn, true, 'Invio…');

    try {
      const res = await fetch(API.inviaFeedback, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        showToast('Feedback inviato. Grazie!', 'success');
        resetFeedbackForm();
        // Il feedback appena inviato cambia sia "Da lasciare" (uno in meno)
        // sia "I tuoi feedback" (uno in più): invalida la cache e ricarica.
        dataCache.feedback = null;
        const [assegnazioni, mieiFeedback] = await Promise.all([getWorkoutData(), getFeedbackData()]);
        renderPendingFeedback(assegnazioni, mieiFeedback);
        renderMyFeedbackList(mieiFeedback);
      } else if (res.status === 409) {
        showToast(data?.message ?? 'Hai già lasciato un feedback per questo contenuto.', 'error');
      } else if (res.status === 403) {
        showToast(data?.message ?? 'Puoi lasciare feedback solo su contenuti completati.', 'error');
      } else {
        showToast(data?.message ?? 'Errore durante l\'invio del feedback.', 'error');
      }
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(submitFeedbackBtn, false, 'Invia feedback',
        '<svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><line x1="22" y1="2" x2="11" y2="13"/><polygon points="22 2 15 22 11 13 2 9 22 2"/></svg> Invia feedback');
    }
  }

  function resetFeedbackForm() {
    if (feedbackForm) feedbackForm.reset();
    selectedRating = 0;
    if (ratingInput) updateStarsDisplay(ratingInput.querySelectorAll('.rating-input__star'), 0);
    if (charCount) charCount.textContent = '0';
    if (ratingLabel) {
      ratingLabel.style.color = '';
      ratingLabel.textContent = 'Seleziona una valutazione';
    }
    selectedFeedbackTarget = null;
    if (feedbackFormCard) feedbackFormCard.hidden = true;
  }

  // ===========================================================================
  // 10. TOAST NOTIFICATIONS
  // ===========================================================================

  /**
   * @param {string} message
   * @param {'success'|'error'} type
   */
  function showToast(message, type = 'success') {
    const toast = document.createElement('div');
    toast.className = `toast toast--${type}`;
    toast.setAttribute('role', 'status');

    const iconSvg = type === 'success'
      ? '<svg class="toast__icon" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><polyline points="9 12 11 14 15 10"/></svg>'
      : '<svg class="toast__icon" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><line x1="12" y1="8" x2="12" y2="12"/><line x1="12" y1="16" x2="12.01" y2="16"/></svg>';

    toast.innerHTML = `${iconSvg}<span>${escapeHtml(message)}</span>`;
    toastContainer.appendChild(toast);

    setTimeout(() => {
      toast.classList.add('toast--out');
      toast.addEventListener('animationend', () => toast.remove(), { once: true });
    }, 3500);
  }

  /** Previene injection HTML nei messaggi/markup generati da dati reali. */
  function escapeHtml(str) {
    const div = document.createElement('div');
    div.textContent = str ?? '';
    return div.innerHTML;
  }

  // ===========================================================================
  // 11. UTILITY: STATO LOADING BOTTONI
  // ===========================================================================

  /**
   * @param {HTMLButtonElement} btn
   * @param {boolean} loading
   * @param {string} loadingText
   * @param {string} [restoreHtml]
   */
  function setButtonLoading(btn, loading, loadingText, restoreHtml) {
    if (!btn) return;
    if (loading) {
      btn.dataset.originalHtml = btn.innerHTML;
      btn.textContent = loadingText;
      btn.disabled = true;
    } else {
      btn.innerHTML = restoreHtml ?? btn.dataset.originalHtml ?? loadingText;
      btn.disabled = false;
    }
  }

  // ===========================================================================
  // 12. UTILITY: STATO VUOTO / FORMATTAZIONE
  // ===========================================================================

  /**
   * Sostituisce il contenuto di `container` con un messaggio di stato vuoto
   * onesto ("nessun dato" / "funzionalità non disponibile"), invece di
   * lasciare o mostrare markup demo statico.
   * @param {Element|null} container
   * @param {string} title
   * @param {string} [hint]
   * @param {boolean} [withAccentBar] - true per le card che hanno .card__accent-bar
   */
  function renderEmptyState(container, title, hint, withAccentBar) {
    if (!container) return;
    const bar = withAccentBar ? '<div class="card__accent-bar"></div>' : '';
    container.innerHTML = `${bar}<div class="empty-state">
      <div class="empty-state__title">${escapeHtml(title)}</div>
      ${hint ? `<p class="empty-state__hint">${escapeHtml(hint)}</p>` : ''}
    </div>`;
  }

  /** "YYYY-MM-DD" (o datetime) → "28 giu 2026". Ritorna '—' se assente/non parsabile. */
  function formatDateShort(dateStr) {
    if (!dateStr) return '—';
    const d = new Date(dateStr);
    if (Number.isNaN(d.getTime())) return dateStr;
    return `${d.getDate()} ${MONTH_ABBR_IT[d.getMonth()]} ${d.getFullYear()}`;
  }

  function capitalize(s) {
    return s ? s.charAt(0).toUpperCase() + s.slice(1) : s;
  }

  /**
   * @param {string} id
   * @param {string} value
   * @param {boolean} [isHtml] - true se `value` contiene markup (es. unità di misura)
   */
  function setText(id, value, isHtml) {
    const el = document.getElementById(id);
    if (!el) return;
    if (isHtml) el.innerHTML = value; else el.textContent = value;
  }

  // ===========================================================================
  // 13. DATA LOADING — fetch con cache condivisa tra sezioni
  // ===========================================================================

  /**
   * Helper fetch con gestione errori uniforme.
   * @param {string} url
   * @returns {Promise<any>}
   */
  async function fetchJson(url) {
    const res = await fetch(url, { credentials: 'same-origin' });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    return res.json();
  }

  async function getWorkoutData() {
    if (!dataCache.workout) {
      dataCache.workout = await fetchJson(`${API.storicoWorkout}?idCliente=${currentUser.id}`);
    }
    return dataCache.workout;
  }

  async function getProgressiData() {
    if (!dataCache.progressi) {
      dataCache.progressi = await fetchJson(`${API.storicoProgressi}?idCliente=${currentUser.id}`);
    }
    return dataCache.progressi;
  }

  async function getFeedbackData() {
    if (!dataCache.feedback) {
      dataCache.feedback = await fetchJson(`${API.feedbackMiei}?idCliente=${currentUser.id}`);
    }
    return dataCache.feedback;
  }

  async function getProfiloData() {
    if (!dataCache.profilo) {
      dataCache.profilo = await fetchJson(API.profiloMe);
    }
    return dataCache.profilo;
  }

  /** Lookup 'obiettivi' per la dropdown del form Dati fisici — caricata solo
   *  quando l'utente entra in modalità modifica, non ad ogni visita alla
   *  sezione Profilo (i valori sono statici e usati raramente). */
  async function getObiettiviData() {
    if (!dataCache.obiettivi) {
      dataCache.obiettivi = await fetchJson(API.obiettivi);
    }
    return dataCache.obiettivi;
  }

  /**
   * Carica ed applica al DOM i dati reali per la sezione richiesta, una sola
   * volta per sezione. 'nutrizione' non ha alcun endpoint backend collegato
   * (vedi commento in testa al file): il markup è già uno stato vuoto statico,
   * niente da caricare.
   * @param {string} sectionId
   */
  async function loadSectionData(sectionId) {
    if (loadedSections.has(sectionId)) return;
    loadedSections.add(sectionId);

    try {
      switch (sectionId) {
        case 'allenamenti': await renderAllenamentiSection(); break;
        case 'nutrizione':  await renderNutrizioneSection();  break;
        case 'progressi':   await renderProgressiSection();   break;
        case 'feedback':    await renderFeedbackSection();    break;
        case 'profilo':     await renderProfiloSection();     break;
      }
    } catch (err) {
      console.error(`Errore caricamento sezione "${sectionId}":`, err);
    }
  }

  // ===========================================================================
  // 14. ALLENAMENTI — dati reali da GET /api/workout/storico
  // ===========================================================================

  async function renderAllenamentiSection() {
    const activeCard  = document.getElementById('allenamentiActiveCard');
    const storicoBody = document.getElementById('storicoAssegnazioniBody');

    try {
      const assegnazioni = await getWorkoutData();
      renderActiveProgramCard(activeCard, assegnazioni, true);
      renderAssegnazioniStorico(storicoBody, assegnazioni);
    } catch (err) {
      renderEmptyState(activeCard, 'Impossibile caricare il programma', 'Riprova più tardi.', true);
      if (storicoBody) storicoBody.innerHTML = '<tr><td colspan="4">Impossibile caricare lo storico.</td></tr>';
    }

    await loadAndRenderSessioneOggi();
  }

  // ===========================================================================
  // 14b. SESSIONE DI ALLENAMENTO LIVE — GET /api/workout/sessione-oggi +
  //      POST /api/workout/sessione/{avvia,salva,completa,interrompi}
  //
  // AGGIUNTA: questi 4 endpoint (+ GET sessione-oggi) non erano mai stati
  // cablati (vedi elenco storico in testa a questo file); il tab "Sessione
  // di oggi" era un placeholder statico. A differenza delle altre sezioni,
  // qui il dato non viene cachato in dataCache: ogni azione dell'utente
  // (avvia/salva/completa/interrompi) cambia lo stato sul server, quindi
  // dopo ogni azione si ricarica sempre sessione-oggi da capo.
  // ===========================================================================

  /** Ultima risposta di GET /api/workout/sessione-oggi, per leggere gli
   *  input compilati dall'utente senza un'altra chiamata di rete quando si
   *  salva una singola riga. Non è una cache "stantia": viene sostituita ad
   *  ogni load/azione. */
  let sessioneOggiData = null;

  async function loadAndRenderSessioneOggi() {
    const container = document.getElementById('sessioneOggiContainer');
    if (!container) return;

    try {
      sessioneOggiData = await fetchJson(API.sessioneOggi);
      renderSessioneOggi(container, sessioneOggiData);
    } catch (err) {
      renderEmptyState(container, 'Impossibile caricare la sessione di oggi', 'Riprova più tardi.');
    }
  }

  /** @param {{slots: Array, sessioneAttiva: object|null, eserciziRegistrati: Array}} data */
  function renderSessioneOggi(container, data) {
    const { slots, sessioneAttiva, eserciziRegistrati } = data;

    // Un programma attivo assegnato è un prerequisito per "oggi": lo
    // deduciamo dalla card già caricata da renderActiveProgramCard() invece
    // di rifare la stessa chiamata (getWorkoutData() è già in cache).
    const assegnazioni = dataCache.workout ?? [];
    const haProgrammaAttivo = assegnazioni.some((a) => a.stato === 'attivo');

    if (!slots.length && !sessioneAttiva) {
      if (!haProgrammaAttivo) {
        renderEmptyState(
          container,
          'Nessun programma attivo',
          'Il tuo trainer non ti ha ancora assegnato un programma di allenamento.'
        );
      } else {
        renderEmptyState(
          container,
          'Giorno di riposo',
          'Nessun esercizio pianificato per oggi. Approfitta per recuperare!'
        );
      }
      return;
    }

    const registratiByKey = new Map(
      eserciziRegistrati.map((e) => [`${e.idEsercizio}:${e.ordine}`, e])
    );

    const statoBadge = sessioneAttiva
      ? '<span class="badge badge--green"><span class="badge__dot"></span>In corso</span>'
      : '';

    const azioni = sessioneAttiva
      ? `<div class="session-header__actions">
           <button class="btn btn--secondary btn--sm" id="sessioneInterrompiBtn" type="button">Interrompi</button>
           <button class="btn btn--primary btn--sm" id="sessioneCompletaBtn" type="button">Completa sessione</button>
         </div>`
      : `<div class="session-header__actions">
           <button class="btn btn--primary btn--sm" id="sessioneAvviaBtn" type="button">
             <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polygon points="5 3 19 12 5 21 5 3"/></svg>
             Avvia sessione
           </button>
         </div>`;

    const righeEsercizi = slots.map((slot, idx) => {
      const logged = registratiByKey.get(`${slot.idEsercizio}:${slot.ordine}`);
      const done = !!logged?.completato;

      const logForm = sessioneAttiva ? `
        <div class="session-log-grid" data-slot-idx="${idx}">
          <label class="field">
            <span class="field__label">Serie</span>
            <input class="field__input session-log-input" type="number" min="0" max="50" step="1"
                   data-field="serieEseguite" value="${logged?.serieEseguite ?? 0}">
          </label>
          <label class="field">
            <span class="field__label">Ripetizioni</span>
            <input class="field__input session-log-input" type="text" maxlength="200"
                   data-field="ripetizioniEff" placeholder="es. 10,9,8" value="${escapeHtml(logged?.ripetizioniEff ?? '')}">
          </label>
          <label class="field">
            <span class="field__label">Peso (kg)</span>
            <input class="field__input session-log-input" type="number" min="0" step="0.5"
                   data-field="pesoKgEff" value="${logged?.pesoKgEff ?? ''}">
          </label>
          <label class="field">
            <span class="field__label">Durata (sec)</span>
            <input class="field__input session-log-input" type="number" min="0" step="1"
                   data-field="durataEffSec" value="${logged?.durataEffSec ?? ''}">
          </label>
          <button class="btn btn--secondary btn--sm session-log-save" type="button" data-slot-idx="${idx}">Salva</button>
        </div>` : '';

      return `
        <li class="session-exercise${done ? ' session-exercise--done' : ''}" data-slot-idx="${idx}">
          <div class="session-exercise__head exercise-row" style="border-bottom: none; padding: 0">
            <span class="exercise-row__num">${slot.ordine}</span>
            <div class="exercise-row__info">
              <span class="exercise-row__name">${escapeHtml(slot.nomeEsercizio)}</span>
              <span class="exercise-row__sets">${escapeHtml(formatSlotTarget(slot))}</span>
            </div>
            ${sessioneAttiva ? `<button class="exercise-row__check${done ? ' exercise-row__check--done' : ''}"
                     type="button" data-slot-idx="${idx}" aria-label="Segna come completato" title="Segna come completato">
               <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="3" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polyline points="20 6 9 17 4 12"/></svg>
             </button>` : ''}
          </div>
          ${logForm}
        </li>`;
    }).join('');

    const noteField = sessioneAttiva ? `
      <label class="field session-note-field">
        <span class="field__label">Note sulla sessione (facoltative)</span>
        <textarea class="textarea" id="sessioneNoteInput" maxlength="1000" rows="2"
                  placeholder="Come è andata?">${escapeHtml(sessioneAttiva.noteCliente ?? '')}</textarea>
      </label>` : '';

    container.innerHTML = `
      <article class="card">
        <div class="session-header">
          <div>
            <h2 class="card__title">Allenamento di oggi ${statoBadge}</h2>
            <p class="session-progress">${slots.length} esercizi pianificati</p>
          </div>
          ${azioni}
        </div>
        <ul class="exercise-list">${righeEsercizi}</ul>
        ${noteField}
      </article>`;
  }

  /** "4 x 8-12 rip. @ 40kg · 90s riposo" (o variante a tempo per gli esercizi AMRAP/durata). */
  function formatSlotTarget(slot) {
    const parte = slot.ripetizioni != null
      ? `${slot.serie} x ${slot.ripetizioni} rip.`
      : slot.durataSec != null
        ? `${slot.serie} x ${slot.durataSec}s`
        : `${slot.serie} serie`;
    const peso = slot.pesoKg != null ? ` @ ${slot.pesoKg}kg` : '';
    return `${parte}${peso} · ${slot.riposoSec}s riposo`;
  }

  /** Legge i valori correnti del mini-form di log per lo slot data-slot-idx. */
  function readLogFormValues(slotIdx) {
    const grid = document.querySelector(`.session-log-grid[data-slot-idx="${slotIdx}"]`);
    if (!grid) return {};

    const serieEseguite = parseInt(grid.querySelector('[data-field="serieEseguite"]').value, 10) || 0;
    const ripetizioniEff = grid.querySelector('[data-field="ripetizioniEff"]').value.trim();
    const pesoRaw = grid.querySelector('[data-field="pesoKgEff"]').value;
    const durataRaw = grid.querySelector('[data-field="durataEffSec"]').value;

    const payload = { serieEseguite };
    if (ripetizioniEff) payload.ripetizioniEff = ripetizioniEff;
    if (pesoRaw !== '') payload.pesoKgEff = parseFloat(pesoRaw);
    if (durataRaw !== '') payload.durataEffSec = parseInt(durataRaw, 10);
    return payload;
  }

  /**
   * Invia a POST /api/workout/sessione/salva quanto registrato per uno slot.
   * @param {number} slotIdx  Indice nell'array slots dell'ultima risposta caricata.
   * @param {boolean} [forceCompletato]  Se presente, sovrascrive il flag completato
   *        (usato dal bottone "check" che marca l'esercizio fatto).
   */
  async function salvaEsercizioSessione(slotIdx, forceCompletato) {
    if (!sessioneOggiData?.sessioneAttiva) return;
    const slot = sessioneOggiData.slots[slotIdx];
    if (!slot) return;

    const values = readLogFormValues(slotIdx);
    const registratiByKey = new Map(
      sessioneOggiData.eserciziRegistrati.map((e) => [`${e.idEsercizio}:${e.ordine}`, e])
    );
    const logged = registratiByKey.get(`${slot.idEsercizio}:${slot.ordine}`);
    const completato = forceCompletato ?? !!logged?.completato;

    const payload = {
      idSessione: sessioneOggiData.sessioneAttiva.id,
      idEsercizio: slot.idEsercizio,
      ordine: slot.ordine,
      completato,
      ...values,
    };

    try {
      const res = await fetch(API.sessioneSalva, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Errore durante il salvataggio.', 'error');
        return;
      }

      showToast('Esercizio registrato.', 'success');
      await loadAndRenderSessioneOggi();
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    }
  }

  async function avviaSessioneOggi() {
    const btn = document.getElementById('sessioneAvviaBtn');
    setButtonLoading(btn, true, 'Avvio…');

    try {
      const res = await fetch(API.sessioneAvvia, { method: 'POST', credentials: 'same-origin' });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Impossibile avviare la sessione.', 'error');
        return;
      }

      showToast('Sessione avviata. Buon allenamento!', 'success');
      await loadAndRenderSessioneOggi();
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(btn, false, 'Avvia sessione');
    }
  }

  async function completaSessioneOggi() {
    if (!sessioneOggiData?.sessioneAttiva) return;
    const btn = document.getElementById('sessioneCompletaBtn');
    setButtonLoading(btn, true, 'Salvataggio…');

    const noteInput = document.getElementById('sessioneNoteInput');
    const payload = { idSessione: sessioneOggiData.sessioneAttiva.id };
    if (noteInput && noteInput.value.trim()) payload.noteCliente = noteInput.value.trim();

    try {
      const res = await fetch(API.sessioneCompleta, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Impossibile completare la sessione.', 'error');
        return;
      }

      showToast('Sessione completata. Ottimo lavoro!', 'success');
      // Una sessione completata cambia anche lo storico assegnazioni
      // (num_sessioni_completate): invalidiamo la cache workout condivisa.
      dataCache.workout = null;
      await renderAllenamentiSection();
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(btn, false, 'Completa sessione');
    }
  }

  async function interrompiSessioneOggi() {
    if (!sessioneOggiData?.sessioneAttiva) return;
    if (!window.confirm('Interrompere la sessione corrente? Il progresso registrato resterà salvato.')) return;

    const btn = document.getElementById('sessioneInterrompiBtn');
    setButtonLoading(btn, true, 'Attendere…');

    try {
      const res = await fetch(API.sessioneInterrompi, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ idSessione: sessioneOggiData.sessioneAttiva.id }),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Impossibile interrompere la sessione.', 'error');
        return;
      }

      showToast('Sessione interrotta.', 'success');
      dataCache.workout = null;
      await renderAllenamentiSection();
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(btn, false, 'Interrompi');
    }
  }

  /** Event delegation su #tab-sessione-oggi: il markup interno è
   *  interamente rigenerato ad ogni load, quindi i listener non possono
   *  essere agganciati ai singoli elementi (sparirebbero ad ogni render). */
  function initSessioneOggiActions() {
    const panel = document.getElementById('tab-sessione-oggi');
    if (!panel) return;

    panel.addEventListener('click', (event) => {
      if (event.target.closest('#sessioneAvviaBtn')) {
        avviaSessioneOggi();
        return;
      }
      if (event.target.closest('#sessioneCompletaBtn')) {
        completaSessioneOggi();
        return;
      }
      if (event.target.closest('#sessioneInterrompiBtn')) {
        interrompiSessioneOggi();
        return;
      }
      const saveBtn = event.target.closest('.session-log-save');
      if (saveBtn) {
        salvaEsercizioSessione(parseInt(saveBtn.dataset.slotIdx, 10));
        return;
      }
      const checkBtn = event.target.closest('.exercise-row__check');
      if (checkBtn) {
        const idx = parseInt(checkBtn.dataset.slotIdx, 10);
        const isDone = checkBtn.classList.contains('exercise-row__check--done');
        salvaEsercizioSessione(idx, !isDone);
      }
    });
  }

  /**
   * Popola una card "programma attivo" (usata sia in overview sia in
   * allenamenti) con l'assegnazione che ha stato === 'attivo', o mostra uno
   * stato vuoto se il cliente non ne ha nessuna.
   * @param {Element|null} container
   * @param {Array<object>} assegnazioni
   * @param {boolean} withAccentBar
   */
  function renderActiveProgramCard(container, assegnazioni, withAccentBar) {
    if (!container) return;

    const attivo = assegnazioni.find((a) => a.stato === 'attivo');
    if (!attivo) {
      renderEmptyState(
        container,
        'Nessun programma attivo',
        'Il tuo trainer non ti ha ancora assegnato un programma di allenamento.',
        withAccentBar
      );
      return;
    }

    const periodo = attivo.dataFine
      ? `${formatDateShort(attivo.dataInizio)} – ${formatDateShort(attivo.dataFine)}`
      : `dal ${formatDateShort(attivo.dataInizio)}`;
    const sessioniInfo = attivo.numSessioniCompletate
      ? ` · ${attivo.numSessioniCompletate} sessioni completate`
      : '';
    const bar = withAccentBar ? '<div class="card__accent-bar"></div>' : '';

    container.innerHTML = `${bar}
      <div class="card__header">
        <div>
          <h2 class="card__title">${escapeHtml(attivo.titoloPrograma)}</h2>
          <p class="card__meta">
            <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2"/><circle cx="12" cy="7" r="4"/></svg>
            Trainer: ${escapeHtml(attivo.nomeTrainer)}
          </p>
        </div>
        <span class="badge badge--green"><span class="badge__dot"></span>Attivo</span>
      </div>
      <p class="card__meta" style="margin-top: 6px">${escapeHtml(periodo)}${escapeHtml(sessioniInfo)}</p>
      <div class="card__footer" style="margin-top: var(--space-md)">
        <button class="btn btn--primary btn--sm" data-goto="allenamenti" type="button">
          <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polygon points="5 3 19 12 5 21 5 3"/></svg>
          Vai agli allenamenti
        </button>
      </div>`;

    bindGotoButtons(container);
  }

  /**
   * Tabella "storico assegnazioni" — dati reali per assegnazione di
   * programma (non per singola sessione: quel dettaglio non è ancora
   * esposto dal backend).
   */
  function renderAssegnazioniStorico(tbody, assegnazioni) {
    if (!tbody) return;

    if (!assegnazioni.length) {
      tbody.innerHTML = '<tr><td colspan="4">Nessuna assegnazione trovata.</td></tr>';
      return;
    }

    tbody.innerHTML = assegnazioni.map((a) => {
      const periodo = a.dataFine
        ? `${formatDateShort(a.dataInizio)} – ${formatDateShort(a.dataFine)}`
        : `dal ${formatDateShort(a.dataInizio)}`;
      const badgeClass = STATO_BADGE_CLASS[a.stato] ?? 'gray';
      return `<tr>
        <td>${escapeHtml(a.titoloPrograma)}</td>
        <td>${escapeHtml(a.nomeTrainer)}</td>
        <td>${escapeHtml(periodo)}</td>
        <td><span class="badge badge--${badgeClass}">${escapeHtml(a.stato)}</span></td>
      </tr>`;
    }).join('');
  }

  // ===========================================================================
  // 14c. NUTRIZIONE — GET /api/nutrition/piano-attivo
  //
  // AGGIUNTA: NutritionController::visualizzaPiano()/assegnazioniCliente()
  // erano già completamente implementati (creazione, modifica e assegnazione
  // piani lato Nutrizionista) ma senza alcun endpoint HTTP: la sezione era un
  // placeholder statico. Non esiste una vista "aderenza" (bar-chart che il
  // markup originale prevedeva, vedi .bar-chart in dashboard-cliente.css):
  // lo schema non traccia i pasti effettivamente consumati dal cliente, solo
  // quelli prescritti dal piano — mostrare un'aderenza sarebbe un dato finto.
  // ===========================================================================

  async function getPianoAttivoData() {
    if (!dataCache.pianoAttivo) {
      dataCache.pianoAttivo = await fetchJson(API.pianoAttivo);
    }
    return dataCache.pianoAttivo;
  }

  async function renderNutrizioneSection() {
    const container = document.getElementById('nutrizioneContainer');
    if (!container) return;

    try {
      const data = await getPianoAttivoData();
      renderNutrizione(container, data);
    } catch (err) {
      renderEmptyState(container, 'Impossibile caricare il piano alimentare', 'Riprova più tardi.');
    }
  }

  /** @param {{piano: object, pasti: Array, assegnazione: object}|null} data */
  function renderNutrizione(container, data) {
    if (!data) {
      renderEmptyState(
        container,
        'Nessun piano alimentare attivo',
        'Il tuo nutrizionista non ti ha ancora assegnato un piano alimentare.'
      );
      return;
    }

    const { piano, pasti, assegnazione } = data;
    const badgeClass = STATO_BADGE_CLASS[assegnazione.stato] ?? 'gray';
    const periodo = assegnazione.dataFine
      ? `${formatDateShort(assegnazione.dataInizio)} – ${formatDateShort(assegnazione.dataFine)}`
      : `dal ${formatDateShort(assegnazione.dataInizio)}`;

    const { svg: donutSvg, legend: donutLegend } = renderMacroDonut(piano);

    const target = piano.kcalGiornaliere != null
      ? `Target: ${piano.kcalGiornaliere.toFixed(0)} kcal/giorno`
      : 'Nessun target calorico impostato';

    const mealsHtml = pasti.length
      ? pasti.map(renderPastoAccordion).join('')
      : '<p class="nutrition-meta">Questo piano non ha ancora pasti configurati.</p>';

    container.innerHTML = `
      <article class="card card--accent" style="margin-bottom: var(--space-lg)">
        <div class="card__accent-bar"></div>
        <div class="card__header">
          <div>
            <h2 class="card__title">${escapeHtml(piano.titolo)}</h2>
            <p class="card__meta">
              <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2"/><circle cx="12" cy="7" r="4"/></svg>
              Nutrizionista: ${escapeHtml(piano.nomeNutrizionista)}
            </p>
          </div>
          <span class="badge badge--${badgeClass}"><span class="badge__dot"></span>${escapeHtml(capitalize(assegnazione.stato))}</span>
        </div>
        ${piano.descrizione ? `<p class="card__text" style="margin-top: 6px">${escapeHtml(piano.descrizione)}</p>` : ''}
        <p class="card__meta" style="margin-top: 6px">${escapeHtml(periodo)}</p>
      </article>

      <article class="card" style="margin-bottom: var(--space-lg)">
        <div class="card__header card__header--simple">
          <h2 class="card__title">Macronutrienti</h2>
          <span class="nutrition-meta">${escapeHtml(target)}</span>
        </div>
        <div class="macro-row">
          <div class="donut">${donutSvg}</div>
          <ul class="macro-legend">${donutLegend}</ul>
        </div>
      </article>

      <article class="card">
        <div class="card__header card__header--simple">
          <h2 class="card__title">Pasti</h2>
        </div>
        <div class="meal-list">${mealsHtml}</div>
      </article>`;
  }

  /**
   * Donut a 3 segmenti (proteine/carboidrati/grassi) via stroke-dasharray su
   * <circle> sovrapposti, stesso approccio "SVG disegnato a mano" già usato
   * per il grafico peso (renderWeightChart) — nessuna libreria di charting.
   * Le percentuali sono calcolate sulle kcal derivate da ciascun macro
   * (proteine/carboidrati 4 kcal/g, grassi 9 kcal/g), non sui grammi grezzi.
   * @param {object} piano
   * @returns {{svg: string, legend: string}}
   */
  function renderMacroDonut(piano) {
    const macros = [
      { key: 'proteine',    label: 'Proteine',    grams: piano.proteineGTotali ?? 0,    kcalPerG: 4 },
      { key: 'carboidrati', label: 'Carboidrati', grams: piano.carboidratiGTotali ?? 0, kcalPerG: 4 },
      { key: 'grassi',      label: 'Grassi',       grams: piano.grassiGTotali ?? 0,      kcalPerG: 9 },
    ].map((m) => ({ ...m, kcal: m.grams * m.kcalPerG }));

    const totKcal = macros.reduce((sum, m) => sum + m.kcal, 0);

    if (totKcal <= 0) {
      return {
        svg: '',
        legend: '<li><span class="macro-legend__dot" style="background-color: var(--color-text-3)"></span>Nessun dato nutrizionale disponibile per i pasti di questo piano</li>',
      };
    }

    const R = 52, CX = 70, CY = 70, STROKE = 20;
    const circumference = 2 * Math.PI * R;
    let cumulative = 0;

    const circles = macros.map((m) => {
      const pct = m.kcal / totKcal;
      const dash = (pct * circumference).toFixed(1);
      const gap = (circumference - pct * circumference).toFixed(1);
      const offset = (-cumulative * circumference).toFixed(1);
      cumulative += pct;
      return `<circle class="macro-donut__${m.key}" cx="${CX}" cy="${CY}" r="${R}" fill="none"
                       stroke-width="${STROKE}" stroke-dasharray="${dash} ${gap}" stroke-dashoffset="${offset}"
                       transform="rotate(-90 ${CX} ${CY})" />`;
    }).join('');

    const svg = `<svg width="140" height="140" viewBox="0 0 140 140" role="img" aria-label="Ripartizione macronutrienti">
      ${circles}
      <text x="${CX}" y="${CY - 4}" text-anchor="middle" class="macro-donut__center" font-size="17" font-weight="600">${Math.round(totKcal)}</text>
      <text x="${CX}" y="${CY + 14}" text-anchor="middle" class="macro-donut__center-label" font-size="9">kcal</text>
    </svg>`;

    const legend = macros.map((m) => `
      <li>
        <span class="macro-legend__dot macro-legend__dot--${m.key}"></span>
        ${m.label}: ${m.grams.toFixed(0)}g (${Math.round(m.kcal / totKcal * 100)}%)
      </li>`).join('');

    return { svg, legend };
  }

  /** <details>/<summary> per pasto: nome + kcal in testa, alimenti nel corpo. */
  function renderPastoAccordion(pasto) {
    const foods = pasto.voci.length
      ? pasto.voci.map((v) => `
        <li>
          <span>${escapeHtml(v.nomeAlimento)} · ${v.quantitaG}g${v.note ? ' — ' + escapeHtml(v.note) : ''}</span>
          <span>${Math.round(v.kcalPorzione)} kcal</span>
        </li>`).join('')
      : '<li><span>Nessun alimento inserito</span></li>';

    return `
      <details class="meal">
        <summary class="meal__head">
          <span class="meal__name">${escapeHtml(pasto.nome)}${pasto.orarioSuggerito ? ' · ' + escapeHtml(pasto.orarioSuggerito) : ''}</span>
          <span class="meal__kcal">${Math.round(pasto.kcalPasto)} kcal</span>
        </summary>
        <ul class="meal__foods">${foods}</ul>
      </details>`;
  }

  // ===========================================================================
  // 15. PROGRESSI — dati reali da GET /api/progressi/storico
  // ===========================================================================

  async function renderProgressiSection() {
    const chartWrap = document.getElementById('weightChartWrap');
    const storicoBody = document.getElementById('storicoMisurazioniBody');

    try {
      const storico = await getProgressiData(); // ASC per data (query backend)
      renderProgressiKpis(storico);
      renderWeightChart(storico);
      renderMisurazioniStorico(storico);
    } catch (err) {
      renderEmptyState(chartWrap, 'Impossibile caricare i progressi', 'Riprova più tardi.');
      if (storicoBody) storicoBody.innerHTML = '<tr><td colspan="6">Impossibile caricare lo storico.</td></tr>';
    }
  }

  function renderProgressiKpis(storico) {
    const latest = storico.length ? storico[storico.length - 1] : null;
    const dateLabel = latest ? `Aggiornato al ${formatDateShort(latest.dataMisura)}` : 'Nessuna misurazione';

    setText('kpiPesoValue', latest ? `${latest.pesoKg.toFixed(1)}<span class="kpi-card__unit">kg</span>` : '—', true);
    setText('kpiPesoSub', dateLabel);

    const haGrassa = latest && latest.massaGrassaPct != null;
    setText('kpiGrassaValue', haGrassa ? `${latest.massaGrassaPct.toFixed(1)}<span class="kpi-card__unit">%</span>` : '—', true);
    setText('kpiGrassaSub', haGrassa ? dateLabel : 'Non registrata');

    const haMagra = latest && latest.massaMagraKg != null;
    setText('kpiMagraValue', haMagra ? `${latest.massaMagraKg.toFixed(1)}<span class="kpi-card__unit">kg</span>` : '—', true);
    setText('kpiMagraSub', haMagra ? dateLabel : 'Non registrata');

    const haBmi = latest && latest.bmi != null;
    setText('kpiBmiValue', haBmi ? latest.bmi.toFixed(1) : '—');
    setText('kpiBmiSub', haBmi ? capitalize(latest.classificazioneBmi ?? '') : 'Non disponibile');

    // La card "Peso attuale" nell'overview mostra lo stesso dato.
    setText('ovwPesoValue', latest ? `${latest.pesoKg.toFixed(1)}<span class="kpi-card__unit">kg</span>` : '—', true);
    setText('ovwPesoSub', dateLabel);
  }

  function renderWeightChart(storico) {
    const wrap = document.getElementById('weightChartWrap');
    if (!wrap) return;

    if (storico.length === 0) {
      renderEmptyState(wrap, 'Nessuna misurazione', 'Aggiungi la tua prima misurazione per vedere l\'andamento.');
      return;
    }
    if (storico.length === 1) {
      renderEmptyState(wrap, 'Dati insufficienti', 'Servono almeno 2 misurazioni per disegnare un grafico.');
      return;
    }

    const weights = storico.map((r) => r.pesoKg);
    const min = Math.min(...weights);
    const max = Math.max(...weights);
    const range = max - min || 1;
    const W = 600, H = 200, PAD = 10;

    const points = storico.map((r, i) => {
      const x = (i / (storico.length - 1)) * W;
      const y = PAD + (1 - (r.pesoKg - min) / range) * (H - PAD * 2);
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    });
    const areaPoints = `${points.join(' ')} ${W},${H} 0,${H}`;

    const first = formatDateShort(storico[0].dataMisura);
    const last  = formatDateShort(storico[storico.length - 1].dataMisura);

    wrap.innerHTML = `
      <svg viewBox="0 0 ${W} ${H}" class="line-chart" role="img" aria-label="Andamento peso da ${weights[0]} kg (${escapeHtml(first)}) a ${weights[weights.length - 1]} kg (${escapeHtml(last)})">
        <line x1="0" y1="${H * 0.2}"  x2="${W}" y2="${H * 0.2}"  class="line-chart__grid"/>
        <line x1="0" y1="${H * 0.45}" x2="${W}" y2="${H * 0.45}" class="line-chart__grid"/>
        <line x1="0" y1="${H * 0.7}"  x2="${W}" y2="${H * 0.7}"  class="line-chart__grid"/>
        <line x1="0" y1="${H * 0.95}" x2="${W}" y2="${H * 0.95}" class="line-chart__grid"/>
        <polyline class="line-chart__line" fill="none" points="${points.join(' ')}"/>
        <polygon class="line-chart__area" points="${areaPoints}"/>
      </svg>
      <div class="line-chart__labels">
        <span>${escapeHtml(first)}</span><span>${escapeHtml(last)}</span>
      </div>`;
  }

  function renderMisurazioniStorico(storico) {
    const body = document.getElementById('storicoMisurazioniBody');
    if (!body) return;

    if (!storico.length) {
      body.innerHTML = '<tr><td colspan="6">Nessuna misurazione registrata.</td></tr>';
      return;
    }

    // Più recente in cima (storico arriva ASC dal backend).
    body.innerHTML = [...storico].reverse().map((r) => `
      <tr>
        <td>${escapeHtml(formatDateShort(r.dataMisura))}</td>
        <td>${r.pesoKg.toFixed(1)} kg</td>
        <td>${r.massaGrassaPct != null ? r.massaGrassaPct.toFixed(1) + '%' : '—'}</td>
        <td>${r.massaMagraKg != null ? r.massaMagraKg.toFixed(1) + ' kg' : '—'}</td>
        <td>${r.note ? escapeHtml(r.note) : '—'}</td>
        <td>
          <button type="button" class="row-action-btn" data-delete-progresso="${r.id}"
                  aria-label="Elimina misurazione" title="Elimina misurazione">
            <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor"
                 stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
              <polyline points="3 6 5 6 21 6"/>
              <path d="M19 6l-1 14a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2L5 6"/>
              <path d="M10 11v6"/><path d="M14 11v6"/>
              <path d="M9 6V4a1 1 0 0 1 1-1h4a1 1 0 0 1 1 1v2"/>
            </svg>
          </button>
        </td>
      </tr>`).join('');
  }

  /**
   * AGGIUNTA: elimina una misurazione dallo storico Progressi (icona
   * cestino). RBAC lato server ampliato a "proprietario o Admin" — vedi
   * ProgressController::eliminaProgresso(). Dopo la cancellazione invalida
   * la cache e ridisegna KPI/grafico/tabella con lo storico aggiornato.
   */
  async function eliminaMisurazione(idProgresso) {
    if (!window.confirm('Eliminare questa misurazione? L\'operazione non è reversibile.')) return;

    try {
      const res = await fetch(API.eliminaMisurazione, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ idProgresso }),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Impossibile eliminare la misurazione.', 'error');
        return;
      }

      showToast('Misurazione eliminata.', 'success');
      dataCache.progressi = null;
      await renderProgressiSection();
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    }
  }

  /** Event delegation sulla tabella storico: le righe sono rigenerate ad
   *  ogni render, quindi il listener va agganciato al tbody (stesso
   *  pattern di initSessioneOggiActions). */
  function initProgressiActions() {
    const body = document.getElementById('storicoMisurazioniBody');
    if (!body) return;

    body.addEventListener('click', (event) => {
      const delBtn = event.target.closest('[data-delete-progresso]');
      if (delBtn) {
        eliminaMisurazione(parseInt(delBtn.dataset.deleteProgresso, 10));
      }
    });
  }

  // ===========================================================================
  // 16. FEEDBACK — dati reali da GET /api/feedback/miei + incrocio con storico workout
  // ===========================================================================

  async function renderFeedbackSection() {
    const pendingEl = document.getElementById('pendingFeedbackList');
    const mineEl    = document.getElementById('myFeedbackList');

    try {
      const [assegnazioni, mieiFeedback] = await Promise.all([getWorkoutData(), getFeedbackData()]);
      renderPendingFeedback(assegnazioni, mieiFeedback);
      renderMyFeedbackList(mieiFeedback);
    } catch (err) {
      renderEmptyState(pendingEl, 'Impossibile caricare i dati', 'Riprova più tardi.');
      renderEmptyState(mineEl, 'Impossibile caricare i tuoi feedback', 'Riprova più tardi.');
    }
  }

  /**
   * "Da lasciare": programmi con stato === 'completato' su cui il cliente
   * non ha ancora inviato un feedback (target 'programma').
   */
  function renderPendingFeedback(assegnazioni, mieiFeedback) {
    const container = document.getElementById('pendingFeedbackList');
    if (!container) return;

    const reviewedIds = new Set(
      mieiFeedback.filter((f) => f.target === 'programma').map((f) => f.idTarget)
    );
    const pending = assegnazioni.filter((a) => a.stato === 'completato' && !reviewedIds.has(a.idProgramma));

    if (!pending.length) {
      renderEmptyState(
        container,
        'Nessun contenuto da valutare',
        'I programmi completati su cui non hai ancora lasciato un feedback appariranno qui.'
      );
      if (feedbackFormCard) feedbackFormCard.hidden = true;
      return;
    }

    container.innerHTML = pending.map((a) => `
      <article class="card">
        <div class="card__header card__header--simple">
          <h2 class="card__title">${escapeHtml(a.titoloPrograma)}</h2>
          <span class="badge badge--blue">Programma</span>
        </div>
        <p class="card__meta" style="margin-bottom: var(--space-md)">
          Completato · Trainer ${escapeHtml(a.nomeTrainer)}
        </p>
        <button class="btn btn--secondary btn--sm" type="button"
                data-feedback-target="${a.idProgramma}" data-feedback-title="${escapeHtml(a.titoloPrograma)}">
          Lascia un feedback
        </button>
      </article>`).join('');

    container.querySelectorAll('[data-feedback-target]').forEach((btn) => {
      btn.addEventListener('click', () => {
        selectedFeedbackTarget = {
          idProgramma: parseInt(btn.dataset.feedbackTarget, 10),
          titolo: btn.dataset.feedbackTitle,
        };
        openFeedbackForm();
      });
    });
  }

  function openFeedbackForm() {
    if (!selectedFeedbackTarget || !feedbackFormCard) return;
    if (feedbackFormTarget) feedbackFormTarget.textContent = selectedFeedbackTarget.titolo;
    feedbackFormCard.hidden = false;
    feedbackFormCard.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  /** "I tuoi feedback": lista reale da GET /api/feedback/miei. */
  function renderMyFeedbackList(list) {
    const container = document.getElementById('myFeedbackList');
    if (!container) return;

    if (!list.length) {
      renderEmptyState(container, 'Nessun feedback inviato', 'I feedback che lasci sui tuoi programmi appariranno qui.');
      return;
    }

    container.innerHTML = list.map((f) => `
      <article class="card">
        <div class="card__header card__header--simple">
          <h2 class="card__title">${escapeHtml(f.titoloTarget)}</h2>
          <div class="rating-display" aria-label="Valutazione: ${f.voto} su 5 stelle">${'★'.repeat(f.voto)}${'☆'.repeat(Math.max(0, 5 - f.voto))}</div>
        </div>
        <p class="card__meta" style="margin-bottom: var(--space-sm)">Pubblicato il ${escapeHtml(formatDateShort(f.dataFeedback))}</p>
        ${f.commento ? `<p class="card__text">${escapeHtml(f.commento)}</p>` : ''}
        <div class="card__actions" style="margin-top: var(--space-md)">
          <span class="field__hint">${f.modificabile ? `Modificabile per altri ${f.giorniRimasti} giorni` : 'Non più modificabile'}</span>
        </div>
      </article>`).join('');
  }

  // ===========================================================================
  // 17. OVERVIEW — riusa i dati di workout + progressi
  // ===========================================================================

  async function renderOverview() {
    const programCard = document.getElementById('ovwProgramCard');

    try {
      const assegnazioni = await getWorkoutData();
      renderActiveProgramCard(programCard, assegnazioni, true);
    } catch (err) {
      renderEmptyState(programCard, 'Impossibile caricare il programma', 'Riprova più tardi.', true);
    }

    try {
      const storico = await getProgressiData();
      renderProgressiKpis(storico); // aggiorna anche la card "peso attuale" dell'overview
    } catch (err) {
      // I valori di default "—" restano al loro posto.
    }
  }

  // ===========================================================================
  // 18. SESSIONE — GET /api/auth/session (reale, sostituisce sessionStorage)
  // ===========================================================================

  /**
   * Carica la sessione server-side reale. Se non c'è (401/errore rete),
   * la dashboard non ha senso di esistere senza un utente: si torna al login.
   * @returns {Promise<boolean>} true se la sessione è stata caricata
   */
  async function loadCurrentSession() {
    try {
      const res = await fetch(API.sessioneCorrente, { credentials: 'same-origin' });
      if (!res.ok) {
        window.location.replace('login.html');
        return false;
      }
      currentUser = await res.json();
      return true;
    } catch (_) {
      window.location.replace('login.html');
      return false;
    }
  }

  /** Personalizza saluto e avatar con i dati reali della sessione. */
  function applyUserSession() {
    if (!currentUser) return;

    const displayName = currentUser.nome || currentUser.username || 'Utente';
    if (userNameEl) userNameEl.textContent = capitalize(displayName);

    if (userAvatarEl) {
      const fromNames = `${(currentUser.nome ?? '').charAt(0)}${(currentUser.cognome ?? '').charAt(0)}`.toUpperCase();
      const fallback = currentUser.username ? currentUser.username.slice(0, 2).toUpperCase() : 'U';
      userAvatarEl.textContent = fromNames.trim() || fallback;
    }
  }

  // ===========================================================================
  // 18b. LOGOUT — POST /api/auth/logout (reale)
  //
  // MANCANTE: il link "Esci" navigava direttamente a login.html senza mai
  // chiamare il server. Con SessionManager singleton mono-sessione (un solo
  // utente attivo per l'intero processo) questo lasciava la sessione
  // ancora valida: login.html, con il controllo di sessione esistente
  // corretto (vedi login.js), rimbalzava subito l'utente in dashboard —
  // "uscita" che non usciva mai. handleLogout() chiama il logout reale
  // *prima* di navigare via.
  // ===========================================================================

  async function handleLogout(event) {
    if (event) event.preventDefault();
    try {
      await fetch(API.logout, { method: 'POST', credentials: 'same-origin' });
    } catch (_) {
      // Anche se la chiamata fallisce (rete assente, server giù), l'utente
      // deve comunque poter uscire dalla UI: si naviga al login in ogni caso.
    } finally {
      window.location.href = 'login.html';
    }
  }

  // ===========================================================================
  // 19. DATA ODIERNA (topbar)
  // ===========================================================================

  function setTodayDate() {
    if (!todayDateEl) return;
    const now = new Date();
    const dayName = DAY_NAMES_IT[now.getDay()];
    const day = now.getDate();
    const month = MONTH_NAMES_IT[now.getMonth()];
    const year = now.getFullYear();
    todayDateEl.textContent = `${dayName} ${day} ${month} ${year}`;
  }

  // ===========================================================================
  // 20. NOTIFICHE — nessun backend collegato (placeholder onesto)
  // ===========================================================================

  function initNotifButton() {
    if (!notifBtn) return;

    notifBtn.addEventListener('click', () => {
      showSection('overview');
      if (notifDot) notifDot.hidden = true;
      notifBtn.setAttribute('aria-expanded', 'true');
      const notifCard = document.querySelector('#section-overview .card:last-child');
      if (notifCard) notifCard.scrollIntoView({ behavior: 'smooth', block: 'center' });
    });
  }

  // ===========================================================================
  // 21. NUOVA MISURAZIONE — modal + POST /api/progressi/nuova-misurazione
  //
  // L'endpoint era già cablato lato backend (ProgressController::
  // registraProgresso), mancava solo il form. Il server registra sempre la
  // misurazione alla data odierna (nessun campo data nel DTO): al più una
  // misurazione al giorno per cliente (UNIQUE(id_utente, data_misura) nello
  // schema) — un secondo invio nello stesso giorno risponde con errore.
  // ===========================================================================

  const measureModalOverlay = document.getElementById('measureModalOverlay');
  const measureForm         = document.getElementById('measureForm');
  const measurePeso         = document.getElementById('measurePeso');
  const measureGrassa       = document.getElementById('measureGrassa');
  const measureMagra        = document.getElementById('measureMagra');
  const measureNote         = document.getElementById('measureNote');
  const measureNoteCount    = document.getElementById('measureNoteCount');
  const measureSaveBtn      = document.getElementById('measureSaveBtn');
  const measureCloseBtn     = document.getElementById('measureModalCloseBtn');
  const measureCancelBtn    = document.getElementById('measureCancelBtn');

  const fieldPeso   = document.getElementById('fieldPeso');
  const fieldGrassa = document.getElementById('fieldGrassa');
  const fieldMagra  = document.getElementById('fieldMagra');
  const pesoError   = document.getElementById('pesoError');
  const grassaError = document.getElementById('grassaError');
  const magraError  = document.getElementById('magraError');

  function setMeasureFieldError(fieldEl, errorEl, message) {
    if (fieldEl) fieldEl.classList.add('field--error');
    if (errorEl) errorEl.textContent = message;
  }

  function clearMeasureFieldError(fieldEl, errorEl) {
    if (fieldEl) fieldEl.classList.remove('field--error');
    if (errorEl) errorEl.textContent = '';
  }

  function openMeasureModal() {
    if (!measureModalOverlay) return;
    if (measureForm) measureForm.reset();
    if (measureNoteCount) measureNoteCount.textContent = '0';
    clearMeasureFieldError(fieldPeso, pesoError);
    clearMeasureFieldError(fieldGrassa, grassaError);
    clearMeasureFieldError(fieldMagra, magraError);
    measureModalOverlay.hidden = false;
    if (measurePeso) measurePeso.focus();
  }

  function closeMeasureModal() {
    if (measureModalOverlay) measureModalOverlay.hidden = true;
  }

  /**
   * Validazione client-side, stessi limiti dei CHECK constraint del DB
   * (database/pforce_schema_v2.sql: peso 10-500, massa grassa 0-100%,
   * massa magra 0-400) più il vincolo applicativo massa magra ≤ peso
   * (trigger trg_progressi_before_insert_valori).
   * @returns {boolean}
   */
  function validateMeasureForm() {
    let valid = true;
    clearMeasureFieldError(fieldPeso, pesoError);
    clearMeasureFieldError(fieldGrassa, grassaError);
    clearMeasureFieldError(fieldMagra, magraError);

    const peso = parseFloat(measurePeso.value);
    if (!measurePeso.value || Number.isNaN(peso)) {
      setMeasureFieldError(fieldPeso, pesoError, 'Inserisci il peso.');
      valid = false;
    } else if (peso < 10 || peso > 500) {
      setMeasureFieldError(fieldPeso, pesoError, 'Il peso deve essere tra 10 e 500 kg.');
      valid = false;
    }

    if (measureGrassa.value) {
      const grassa = parseFloat(measureGrassa.value);
      if (Number.isNaN(grassa) || grassa < 0 || grassa > 100) {
        setMeasureFieldError(fieldGrassa, grassaError, 'Inserisci un valore tra 0 e 100%.');
        valid = false;
      }
    }

    if (measureMagra.value) {
      const magra = parseFloat(measureMagra.value);
      if (Number.isNaN(magra) || magra < 0 || magra > 400) {
        setMeasureFieldError(fieldMagra, magraError, 'Inserisci un valore tra 0 e 400 kg.');
        valid = false;
      } else if (!Number.isNaN(peso) && magra > peso) {
        setMeasureFieldError(fieldMagra, magraError, 'La massa magra non può superare il peso totale.');
        valid = false;
      }
    }

    return valid;
  }

  async function handleMeasureSubmit(event) {
    event.preventDefault();
    if (!validateMeasureForm()) return;

    const payload = {
      idCliente: currentUser.id,
      pesoKg: parseFloat(measurePeso.value),
    };
    if (measureGrassa.value) payload.massaGrassaPct = parseFloat(measureGrassa.value);
    if (measureMagra.value) payload.massaMagraKg = parseFloat(measureMagra.value);
    if (measureNote.value.trim()) payload.note = measureNote.value.trim();

    setButtonLoading(measureSaveBtn, true, 'Salvataggio…');

    try {
      const res = await fetch(API.nuovaMisurazione, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Errore durante il salvataggio della misurazione.', 'error');
        return;
      }

      showToast('Misurazione salvata.', 'success');
      closeMeasureModal();

      // Invalida la cache locale e ricarica: aggiorna sempre la card "peso
      // attuale" dell'overview, e anche grafico/tabella se la sezione
      // Progressi è già stata visitata in questa sessione di navigazione.
      dataCache.progressi = null;
      const storico = await getProgressiData();
      renderProgressiKpis(storico);
      if (loadedSections.has('progressi')) {
        renderWeightChart(storico);
        renderMisurazioniStorico(storico);
      }
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(measureSaveBtn, false, 'Salva misurazione',
        '<span class="btn__text">Salva misurazione</span>');
    }
  }

  function initAddMeasureButton() {
    const btn = document.getElementById('addMeasureBtn');
    if (btn) btn.addEventListener('click', openMeasureModal);

    if (measureCloseBtn) measureCloseBtn.addEventListener('click', closeMeasureModal);
    if (measureCancelBtn) measureCancelBtn.addEventListener('click', closeMeasureModal);

    if (measureModalOverlay) {
      measureModalOverlay.addEventListener('click', (event) => {
        if (event.target === measureModalOverlay) closeMeasureModal();
      });
    }

    document.addEventListener('keydown', (event) => {
      if (event.key === 'Escape' && measureModalOverlay && !measureModalOverlay.hidden) {
        closeMeasureModal();
      }
    });

    if (measureForm) measureForm.addEventListener('submit', handleMeasureSubmit);

    if (measureNote && measureNoteCount) {
      measureNote.addEventListener('input', () => {
        measureNoteCount.textContent = String(measureNote.value.length);
      });
    }
  }

  // ===========================================================================
  // 22. PROFILO — GET/POST /api/profilo/*, GET /api/obiettivi,
  //     POST /api/auth/cambia-password
  //
  // La voce sidebar "Profilo" esisteva già ma non portava a nessuna sezione
  // (nessun #section-profilo, nessun endpoint). Ogni card ha una vista di
  // sola lettura e una vista di modifica commutate da JS (stesso .field/
  // .field__input della modale "Nuova misurazione", riusati fuori da un
  // modal). UserController::modificaProfiloCliente() ha vera semantica
  // PATCH (bugfix separato, vedi services/UserController.cpp): le card
  // "Dati fisici" e "Note mediche" possono quindi inviare solo i propri
  // campi senza cancellare gli altri.
  // ===========================================================================

  async function renderProfiloSection() {
    try {
      const profilo = await getProfiloData();
      renderProfiloIdentity(profilo);
      renderProfiloAccountView(profilo);
      renderProfiloFisiciView(profilo);
      renderProfiloNoteView(profilo);
    } catch (err) {
      renderEmptyState(document.getElementById('profiloIdentityCard'),
        'Impossibile caricare il profilo', 'Riprova più tardi.');
      ['profiloAccountCard', 'profiloFisiciCard', 'profiloNoteCard'].forEach((id) => {
        renderEmptyState(document.getElementById(id), 'Impossibile caricare i dati', 'Riprova più tardi.');
      });
    }
  }

  function renderProfiloIdentity(profilo) {
    const container = document.getElementById('profiloIdentityCard');
    if (!container) return;

    const initials = `${(profilo.nome || '').charAt(0)}${(profilo.cognome || '').charAt(0)}`.toUpperCase() || 'U';
    const roleLabel = (currentUser && currentUser.role) ? capitalize(currentUser.role) : 'Cliente';

    container.innerHTML = `
      <div class="profile-identity">
        <div class="profile-identity__main">
          <div class="avatar avatar--lg">${escapeHtml(initials)}</div>
          <div>
            <div class="profile-identity__name">
              <span>${escapeHtml(profilo.nome)} ${escapeHtml(profilo.cognome)}</span>
              <span class="badge badge--red-soft">${escapeHtml(roleLabel)}</span>
            </div>
            <p class="profile-identity__meta">${escapeHtml(profilo.email)} · iscritto dal ${escapeHtml(formatDateShort(profilo.dataRegistrazione))}</p>
          </div>
        </div>
      </div>`;
  }

  // --- Dati account (nome, cognome, username, email) — POST /api/profilo/anagrafica ---

  function renderProfiloAccountView(profilo) {
    const container = document.getElementById('profiloAccountCard');
    if (!container) return;

    container.innerHTML = `
      <div class="card__header card__header--simple">
        <h2 class="card__title">Dati account</h2>
        <button class="btn btn--secondary btn--sm" type="button" id="accEditBtn">Modifica</button>
      </div>
      <div class="profile-rows">
        <div class="profile-row"><span class="profile-row__label">Nome</span><span class="profile-row__value">${escapeHtml(profilo.nome)}</span></div>
        <div class="profile-row"><span class="profile-row__label">Cognome</span><span class="profile-row__value">${escapeHtml(profilo.cognome)}</span></div>
        <div class="profile-row"><span class="profile-row__label">Username</span><span class="profile-row__value">${escapeHtml(profilo.username)}</span></div>
        <div class="profile-row"><span class="profile-row__label">Email</span><span class="profile-row__value">${escapeHtml(profilo.email)}</span></div>
      </div>`;

    document.getElementById('accEditBtn').addEventListener('click', () => renderProfiloAccountEdit(profilo));
  }

  function renderProfiloAccountEdit(profilo) {
    const container = document.getElementById('profiloAccountCard');
    if (!container) return;

    container.innerHTML = `
      <div class="card__header card__header--simple">
        <h2 class="card__title">Dati account</h2>
      </div>
      <form id="accEditForm" novalidate>
        <div class="field" id="fieldAccNome" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="accNome">Nome</label>
          <input class="field__input" type="text" id="accNome" maxlength="100" required />
          <span class="field__error" id="accNomeError" role="alert" aria-live="polite"></span>
        </div>
        <div class="field" id="fieldAccCognome" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="accCognome">Cognome</label>
          <input class="field__input" type="text" id="accCognome" maxlength="100" required />
          <span class="field__error" id="accCognomeError" role="alert" aria-live="polite"></span>
        </div>
        <div class="field" id="fieldAccUsername" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="accUsername">Username</label>
          <input class="field__input" type="text" id="accUsername" minlength="3" maxlength="30" required />
          <span class="field__error" id="accUsernameError" role="alert" aria-live="polite"></span>
        </div>
        <div class="field" id="fieldAccEmail" style="margin-bottom: var(--space-md)">
          <label class="field__label" for="accEmail">Email</label>
          <input class="field__input" type="email" id="accEmail" required />
          <span class="field__error" id="accEmailError" role="alert" aria-live="polite"></span>
        </div>
        <div class="modal__actions" style="padding: 0">
          <button class="btn btn--secondary btn--sm" type="button" id="accCancelBtn">Annulla</button>
          <button class="btn btn--primary btn--sm" type="submit" id="accSaveBtn"><span class="btn__text">Salva</span></button>
        </div>
      </form>`;

    document.getElementById('accNome').value     = profilo.nome ?? '';
    document.getElementById('accCognome').value  = profilo.cognome ?? '';
    document.getElementById('accUsername').value = profilo.username ?? '';
    document.getElementById('accEmail').value    = profilo.email ?? '';

    document.getElementById('accCancelBtn').addEventListener('click', () => renderProfiloAccountView(profilo));
    document.getElementById('accEditForm').addEventListener('submit', (event) => handleProfiloAccountSubmit(event, profilo));
  }

  function setFieldError(fieldId, errorId, message) {
    const field = document.getElementById(fieldId);
    const error = document.getElementById(errorId);
    if (field) field.classList.toggle('field--error', !!message);
    if (error) error.textContent = message || '';
    return !message;
  }

  async function handleProfiloAccountSubmit(event, profilo) {
    event.preventDefault();

    const nome     = document.getElementById('accNome').value.trim();
    const cognome  = document.getElementById('accCognome').value.trim();
    const username = document.getElementById('accUsername').value.trim();
    const email    = document.getElementById('accEmail').value.trim();

    let valid = true;
    valid = setFieldError('fieldAccNome', 'accNomeError',
      nome ? '' : 'Il nome non può essere vuoto.') && valid;
    valid = setFieldError('fieldAccCognome', 'accCognomeError',
      cognome ? '' : 'Il cognome non può essere vuoto.') && valid;
    valid = setFieldError('fieldAccUsername', 'accUsernameError',
      username.length >= 3 ? '' : 'Lo username deve avere almeno 3 caratteri.') && valid;
    valid = setFieldError('fieldAccEmail', 'accEmailError',
      /^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email) ? '' : 'Inserisci un indirizzo email valido.') && valid;
    if (!valid) return;

    const saveBtn = document.getElementById('accSaveBtn');
    setButtonLoading(saveBtn, true, 'Salvataggio…');

    try {
      const res = await fetch(API.profiloAnagrafica, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ nome, cognome, username, email }),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Errore durante il salvataggio.', 'error');
        return;
      }

      showToast('Dati account aggiornati.', 'success');
      dataCache.profilo = null;
      const fresh = await getProfiloData();
      renderProfiloIdentity(fresh);
      renderProfiloAccountView(fresh);

      // Il nome potrebbe essere cambiato: aggiorna anche saluto e iniziali in topbar.
      if (currentUser) {
        currentUser.nome = fresh.nome;
        currentUser.cognome = fresh.cognome;
        applyUserSession();
      }
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(saveBtn, false, 'Salva', '<span class="btn__text">Salva</span>');
    }
  }

  // --- Dati fisici (data nascita, sesso, altezza, peso, obiettivo) — POST /api/profilo/dati-fisici ---

  function renderProfiloFisiciView(profilo) {
    const container = document.getElementById('profiloFisiciCard');
    if (!container) return;

    container.innerHTML = `
      <div class="card__header card__header--simple">
        <h2 class="card__title">Dati fisici</h2>
        <button class="btn btn--secondary btn--sm" type="button" id="fisEditBtn">Modifica</button>
      </div>
      <div class="profile-rows">
        <div class="profile-row"><span class="profile-row__label">Data di nascita</span><span class="profile-row__value">${profilo.dataNascita ? escapeHtml(formatDateShort(profilo.dataNascita)) : '—'}</span></div>
        <div class="profile-row"><span class="profile-row__label">Sesso</span><span class="profile-row__value">${profilo.sesso ? escapeHtml(capitalize(profilo.sesso)) : '—'}</span></div>
        <div class="profile-row"><span class="profile-row__label">Altezza</span><span class="profile-row__value">${profilo.altezzaCm != null ? profilo.altezzaCm.toFixed(0) + ' cm' : '—'}</span></div>
        <div class="profile-row"><span class="profile-row__label">Peso iniziale</span><span class="profile-row__value">${profilo.pesoInizialeKg != null ? profilo.pesoInizialeKg.toFixed(1) + ' kg' : '—'}</span></div>
        <div class="profile-row"><span class="profile-row__label">Obiettivo</span><span class="profile-row__value">${profilo.nomeObiettivo ? escapeHtml(profilo.nomeObiettivo) : '—'}</span></div>
      </div>`;

    document.getElementById('fisEditBtn').addEventListener('click', () => openProfiloFisiciEdit(profilo));
  }

  async function openProfiloFisiciEdit(profilo) {
    let obiettivi = [];
    try {
      obiettivi = await getObiettiviData();
    } catch (_) {
      // La dropdown resta con la sola opzione vuota: l'utente può comunque
      // salvare gli altri campi, semplicemente non può cambiare l'obiettivo
      // finché /api/obiettivi non torna disponibile.
    }
    renderProfiloFisiciEdit(profilo, obiettivi);
  }

  function renderProfiloFisiciEdit(profilo, obiettivi) {
    const container = document.getElementById('profiloFisiciCard');
    if (!container) return;

    const optionsHtml = obiettivi.map((o) =>
      `<option value="${o.id}">${escapeHtml(o.nome)}</option>`).join('');

    container.innerHTML = `
      <div class="card__header card__header--simple">
        <h2 class="card__title">Dati fisici</h2>
      </div>
      <form id="fisEditForm" novalidate>
        <div class="field" id="fieldFisData" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="fisDataNascita">Data di nascita</label>
          <input class="field__input" type="date" id="fisDataNascita" />
          <span class="field__error" id="fisDataError" role="alert" aria-live="polite"></span>
        </div>
        <div class="field" id="fieldFisSesso" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="fisSesso">Sesso</label>
          <select class="field__input" id="fisSesso">
            <option value="">Preferisco non specificare</option>
            <option value="M">M</option>
            <option value="F">F</option>
            <option value="altro">Altro</option>
          </select>
        </div>
        <div class="field" id="fieldFisAltezza" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="fisAltezza">Altezza (cm)</label>
          <input class="field__input" type="number" id="fisAltezza" min="50" max="250" step="1" placeholder="opzionale" />
          <span class="field__error" id="fisAltezzaError" role="alert" aria-live="polite"></span>
        </div>
        <div class="field" id="fieldFisPeso" style="margin-bottom: var(--space-sm)">
          <label class="field__label" for="fisPeso">Peso iniziale (kg)</label>
          <input class="field__input" type="number" id="fisPeso" min="20" max="500" step="0.1" placeholder="opzionale" />
          <span class="field__error" id="fisPesoError" role="alert" aria-live="polite"></span>
        </div>
        <div class="field" id="fieldFisObiettivo" style="margin-bottom: var(--space-md)">
          <label class="field__label" for="fisObiettivo">Obiettivo</label>
          <select class="field__input" id="fisObiettivo">
            <option value="">Nessun obiettivo specifico</option>
            ${optionsHtml}
          </select>
        </div>
        <div class="modal__actions" style="padding: 0">
          <button class="btn btn--secondary btn--sm" type="button" id="fisCancelBtn">Annulla</button>
          <button class="btn btn--primary btn--sm" type="submit" id="fisSaveBtn"><span class="btn__text">Salva</span></button>
        </div>
      </form>`;

    document.getElementById('fisDataNascita').value = profilo.dataNascita ?? '';
    document.getElementById('fisSesso').value       = profilo.sesso ?? '';
    document.getElementById('fisAltezza').value     = profilo.altezzaCm ?? '';
    document.getElementById('fisPeso').value        = profilo.pesoInizialeKg ?? '';
    document.getElementById('fisObiettivo').value   = profilo.idObiettivo != null ? String(profilo.idObiettivo) : '';

    document.getElementById('fisCancelBtn').addEventListener('click', () => renderProfiloFisiciView(profilo));
    document.getElementById('fisEditForm').addEventListener('submit', (event) => handleProfiloFisiciSubmit(event, profilo));
  }

  async function handleProfiloFisiciSubmit(event, profilo) {
    event.preventDefault();

    const dataNascita    = document.getElementById('fisDataNascita').value;
    const sesso          = document.getElementById('fisSesso').value;
    const altezzaRaw     = document.getElementById('fisAltezza').value;
    const pesoRaw        = document.getElementById('fisPeso').value;
    const idObiettivoRaw = document.getElementById('fisObiettivo').value;

    let valid = true;

    const oggi = new Date(); oggi.setHours(0, 0, 0, 0);
    valid = setFieldError('fieldFisData', 'fisDataError',
      (dataNascita && new Date(dataNascita) > oggi) ? 'La data di nascita non può essere nel futuro.' : '') && valid;

    let altezza = null;
    if (altezzaRaw !== '') {
      altezza = parseFloat(altezzaRaw);
      valid = setFieldError('fieldFisAltezza', 'fisAltezzaError',
        (!Number.isNaN(altezza) && altezza >= 50 && altezza <= 250) ? '' : 'Inserisci un valore tra 50 e 250 cm.') && valid;
    } else {
      setFieldError('fieldFisAltezza', 'fisAltezzaError', '');
    }

    let peso = null;
    if (pesoRaw !== '') {
      peso = parseFloat(pesoRaw);
      valid = setFieldError('fieldFisPeso', 'fisPesoError',
        (!Number.isNaN(peso) && peso >= 20 && peso <= 500) ? '' : 'Inserisci un valore tra 20 e 500 kg.') && valid;
    } else {
      setFieldError('fieldFisPeso', 'fisPesoError', '');
    }

    if (!valid) return;

    const payload = {};
    if (dataNascita) payload.dataNascita = dataNascita;
    if (sesso) payload.sesso = sesso;
    if (altezza !== null) payload.altezzaCm = altezza;
    if (peso !== null) payload.pesoInizialeKg = peso;
    if (idObiettivoRaw) payload.idObiettivo = parseInt(idObiettivoRaw, 10);

    const saveBtn = document.getElementById('fisSaveBtn');
    setButtonLoading(saveBtn, true, 'Salvataggio…');

    try {
      const res = await fetch(API.profiloDatiFisici, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Errore durante il salvataggio.', 'error');
        return;
      }

      showToast('Dati fisici aggiornati.', 'success');
      dataCache.profilo = null;
      const fresh = await getProfiloData();
      renderProfiloFisiciView(fresh);
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(saveBtn, false, 'Salva', '<span class="btn__text">Salva</span>');
    }
  }

  // --- Note mediche — POST /api/profilo/dati-fisici (solo campo noteMediche) ---

  function renderProfiloNoteView(profilo) {
    const container = document.getElementById('profiloNoteCard');
    if (!container) return;

    container.innerHTML = `
      <div class="card__header card__header--simple">
        <h2 class="card__title">Note mediche</h2>
        <button class="btn btn--secondary btn--sm" type="button" id="noteEditBtn">Modifica</button>
      </div>
      <p class="field__hint" style="font-size: 0.8125rem; color: var(--color-text-2)">
        ${profilo.noteMediche ? escapeHtml(profilo.noteMediche) : 'Nessuna nota medica registrata.'}
      </p>`;

    document.getElementById('noteEditBtn').addEventListener('click', () => renderProfiloNoteEdit(profilo));
  }

  function renderProfiloNoteEdit(profilo) {
    const container = document.getElementById('profiloNoteCard');
    if (!container) return;

    container.innerHTML = `
      <div class="card__header card__header--simple">
        <h2 class="card__title">Note mediche</h2>
      </div>
      <form id="noteEditForm" novalidate>
        <textarea class="textarea" id="noteMedicheInput" maxlength="2000" rows="4"
                  placeholder="Allergie, infortuni pregressi, condizioni da segnalare al trainer…"></textarea>
        <div class="textarea-counter"><span id="noteMedicheCount">0</span>/2000</div>
        <div class="modal__actions" style="padding: 0; margin-top: var(--space-sm)">
          <button class="btn btn--secondary btn--sm" type="button" id="noteCancelBtn">Annulla</button>
          <button class="btn btn--primary btn--sm" type="submit" id="noteSaveBtn"><span class="btn__text">Salva</span></button>
        </div>
      </form>`;

    const textarea = document.getElementById('noteMedicheInput');
    textarea.value = profilo.noteMediche ?? '';
    document.getElementById('noteMedicheCount').textContent = String(textarea.value.length);
    textarea.addEventListener('input', () => {
      document.getElementById('noteMedicheCount').textContent = String(textarea.value.length);
    });

    document.getElementById('noteCancelBtn').addEventListener('click', () => renderProfiloNoteView(profilo));
    document.getElementById('noteEditForm').addEventListener('submit', (event) => handleProfiloNoteSubmit(event, profilo));
  }

  async function handleProfiloNoteSubmit(event, profilo) {
    event.preventDefault();
    const note = document.getElementById('noteMedicheInput').value.trim();

    const saveBtn = document.getElementById('noteSaveBtn');
    setButtonLoading(saveBtn, true, 'Salvataggio…');

    try {
      const res = await fetch(API.profiloDatiFisici, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ noteMediche: note }),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        showToast(data?.message ?? 'Errore durante il salvataggio.', 'error');
        return;
      }

      showToast('Note mediche aggiornate.', 'success');
      dataCache.profilo = null;
      const fresh = await getProfiloData();
      renderProfiloNoteView(fresh);
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(saveBtn, false, 'Salva', '<span class="btn__text">Salva</span>');
    }
  }

  // --- Sicurezza: cambio password — POST /api/auth/cambia-password ---

  const passwordModalOverlay = document.getElementById('passwordModalOverlay');
  const passwordForm         = document.getElementById('passwordForm');
  const pwdAttuale            = document.getElementById('pwdAttuale');
  const pwdNuova              = document.getElementById('pwdNuova');
  const pwdConferma           = document.getElementById('pwdConferma');
  const passwordSaveBtn      = document.getElementById('passwordSaveBtn');
  const passwordModalCloseBtn = document.getElementById('passwordModalCloseBtn');
  const passwordCancelBtn    = document.getElementById('passwordCancelBtn');
  const changePasswordBtn    = document.getElementById('changePasswordBtn');

  function openPasswordModal() {
    if (!passwordModalOverlay) return;
    if (passwordForm) passwordForm.reset();
    ['fieldPwdAttuale', 'fieldPwdNuova', 'fieldPwdConferma'].forEach((id) => {
      const f = document.getElementById(id);
      if (f) f.classList.remove('field--error');
    });
    ['pwdAttualeError', 'pwdNuovaError', 'pwdConfermaError'].forEach((id) => {
      const e = document.getElementById(id);
      if (e) e.textContent = '';
    });
    passwordModalOverlay.hidden = false;
    if (pwdAttuale) pwdAttuale.focus();
  }

  function closePasswordModal() {
    if (passwordModalOverlay) passwordModalOverlay.hidden = true;
  }

  async function handlePasswordSubmit(event) {
    event.preventDefault();

    const passwordAttuale  = pwdAttuale.value;
    const nuovaPassword    = pwdNuova.value;
    const confermaPassword = pwdConferma.value;

    let valid = true;
    valid = setFieldError('fieldPwdAttuale', 'pwdAttualeError',
      passwordAttuale ? '' : 'Inserisci la password attuale.') && valid;
    valid = setFieldError('fieldPwdNuova', 'pwdNuovaError',
      nuovaPassword.length >= 8 ? '' : 'La nuova password deve avere almeno 8 caratteri.') && valid;
    valid = setFieldError('fieldPwdConferma', 'pwdConfermaError',
      nuovaPassword === confermaPassword ? '' : 'Le password non coincidono.') && valid;
    if (!valid) return;

    setButtonLoading(passwordSaveBtn, true, 'Salvataggio…');

    try {
      const res = await fetch(API.cambiaPassword, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ passwordAttuale, nuovaPassword, confermaPassword }),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (!res.ok) {
        // La password attuale errata è l'esito più comune: la mostriamo
        // inline sul campo invece che solo come toast generico.
        if (res.status === 400 && /password attuale/i.test(data?.message ?? '')) {
          setFieldError('fieldPwdAttuale', 'pwdAttualeError', data.message);
        } else {
          showToast(data?.message ?? 'Errore durante il cambio password.', 'error');
        }
        return;
      }

      showToast('Password aggiornata.', 'success');
      closePasswordModal();
    } catch (_) {
      showToast('Impossibile contattare il server. Riprova.', 'error');
    } finally {
      setButtonLoading(passwordSaveBtn, false, 'Cambia password',
        '<span class="btn__text">Cambia password</span>');
    }
  }

  function initChangePasswordButton() {
    if (changePasswordBtn) changePasswordBtn.addEventListener('click', openPasswordModal);
    if (passwordModalCloseBtn) passwordModalCloseBtn.addEventListener('click', closePasswordModal);
    if (passwordCancelBtn) passwordCancelBtn.addEventListener('click', closePasswordModal);

    if (passwordModalOverlay) {
      passwordModalOverlay.addEventListener('click', (event) => {
        if (event.target === passwordModalOverlay) closePasswordModal();
      });
    }

    document.addEventListener('keydown', (event) => {
      if (event.key === 'Escape' && passwordModalOverlay && !passwordModalOverlay.hidden) {
        closePasswordModal();
      }
    });

    if (passwordForm) passwordForm.addEventListener('submit', handlePasswordSubmit);
  }

  // ===========================================================================
  // 23. INIZIALIZZAZIONE
  // ===========================================================================

  async function init() {
    setTodayDate();

    const hasSession = await loadCurrentSession();
    if (!hasSession) return; // redirect verso login.html già in corso

    applyUserSession();

    initSidebarNavigation();
    initMobileSidebar();
    initTabs();
    initRatingInput();
    initFeedbackCharCounter();
    initNotifButton();
    initAddMeasureButton();
    initChangePasswordButton();
    initSessioneOggiActions();
    initProgressiActions();

    if (logoutLink) {
      logoutLink.addEventListener('click', handleLogout);
    }

    if (feedbackForm) {
      feedbackForm.addEventListener('submit', handleFeedbackSubmit);
    }

    // L'overview è già visibile di default (non passa da showSection()),
    // quindi va caricata esplicitamente qui.
    loadedSections.add('overview');
    await renderOverview();

    // Se initSidebarNavigation ha attivato una sezione diversa via deep-link
    // (#progressi, #feedback, ...) i suoi dati sono già in caricamento; questa
    // chiamata è idempotente (loadedSections) quindi è sicura in ogni caso.
    loadSectionData(activeSection);
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
