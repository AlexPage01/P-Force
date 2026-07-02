/**
 * =============================================================================
 * P-FORCE  |  dashboard-nutrizionista.js
 *
 * Logica View per la Dashboard Nutrizionista — SPA a sezioni commutabili.
 *
 * Funzioni coperte:
 *   1. Piani alimentari → lista piani, wizard creazione (con validazione
 *      somma macronutrienti = 100%), assegnazione piano a cliente con
 *      guardrail "cliente già con piano attivo".
 *   2. Monitoraggio adesione → tab Adesione nella scheda cliente con
 *      grafico aderenza, confronto macro reali vs target, registro pasti.
 *   3. Consigli → invio consigli personalizzati e storico con stato lettura.
 *
 * Mapping endpoint → Controller C++:
 *   UserController       → GET  /api/nutrizionista/clienti
 *                           GET  /api/nutrizionista/clienti/:id
 *                           POST /api/nutrizionista/clienti/:id/nota
 *
 *   NutritionController  → GET  /api/nutrizionista/piani
 *                           GET  /api/nutrizionista/clienti/:id/aderenza
 *                           POST /api/nutrizionista/assegna-piano
 *                           (guardrail: 409 Conflict se cliente ha già
 *                            un piano attivo)
 *                           POST /api/nutrizionista/piani  (creazione piano)
 *
 *   FeedbackController   → POST /api/nutrizionista/consigli/invia
 *                           GET  /api/nutrizionista/consigli/storico
 *
 * Tutte le chiamate fetch falliscono silenziosamente sui dati statici del
 * markup se il backend non è collegato, per consentire sviluppo frontend
 * standalone.
 *
 * Pattern: IIFE, ES2020.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceDashboardNutrizionista() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const API = {
    clienti:           '/api/nutrizionista/clienti',
    clienteDettaglio:  (id) => `/api/nutrizionista/clienti/${id}`,
    clienteAderenza:   (id) => `/api/nutrizionista/clienti/${id}/aderenza`,
    clienteNota:       (id) => `/api/nutrizionista/clienti/${id}/nota`,
    piani:             '/api/nutrizionista/piani',
    assegnaPiano:      '/api/nutrizionista/assegna-piano',
    inviaConsiglio:    '/api/nutrizionista/consigli/invia',
    storicoConsigli:   '/api/nutrizionista/consigli/storico',
    logout:            '/api/auth/logout',
  };

  const MOBILE_BREAKPOINT = 960;

  const MONTH_NAMES_IT = [
    'gennaio', 'febbraio', 'marzo', 'aprile', 'maggio', 'giugno',
    'luglio', 'agosto', 'settembre', 'ottobre', 'novembre', 'dicembre',
  ];
  const DAY_NAMES_IT = [
    'Domenica', 'Lunedì', 'Martedì', 'Mercoledì', 'Giovedì', 'Venerdì', 'Sabato',
  ];

  /**
   * Dati clienti specchiati dal markup statico, per popolare la scheda
   * cliente dinamicamente senza richiedere il backend durante lo sviluppo.
   */
  const CLIENTS_DB = {
    'mario-rossi': {
      nome: 'Mario Rossi', iniziali: 'MR',
      email: 'mario.rossi@esempio.it', pianoLabel: 'Piano Massa 3500 kcal',
      pianoAttivo: true,
    },
    'laura-bianchi': {
      nome: 'Laura Bianchi', iniziali: 'LB',
      email: 'laura.bianchi@esempio.it', pianoLabel: 'Deficit 1600 kcal',
      pianoAttivo: true,
    },
    'giuseppe-verdi': {
      nome: 'Giuseppe Verdi', iniziali: 'GV',
      email: 'g.verdi@esempio.it', pianoLabel: 'Mantenimento 2700 kcal',
      pianoAttivo: true,
    },
    'federico-tani': {
      nome: 'Federico Tani', iniziali: 'FT',
      email: 'f.tani@esempio.it', pianoLabel: 'Piano Massa 3200 kcal',
      pianoAttivo: true,
    },
    'chiara-russo': {
      nome: 'Chiara Russo', iniziali: 'CR',
      email: 'chiara.russo@esempio.it', pianoLabel: 'Nessun piano',
      pianoAttivo: false,
    },
  };

  // ===========================================================================
  // 2. STATO LOCALE
  // ===========================================================================

  let currentClientId = null;

  // ===========================================================================
  // 3. RIFERIMENTI DOM
  // ===========================================================================

  const sidebar         = document.getElementById('sidebar');
  const sidebarOverlay   = document.getElementById('sidebarOverlay');
  const menuBtn          = document.getElementById('menuBtn');
  const navItems         = document.querySelectorAll('.nav-item[data-section]');
  const sections         = document.querySelectorAll('.page-section');
  const gotoButtons      = document.querySelectorAll('[data-goto]');

  const todayDateEl      = document.getElementById('todayDate');

  const clientSearch     = document.getElementById('clientSearch');
  const filterStato      = document.getElementById('filterStato');
  const clientsTableBody = document.getElementById('clientsTableBody');
  const noResultsRow     = document.getElementById('noResultsRow');

  const backToClienti       = document.getElementById('backToClienti');
  const clientDetailAvatar  = document.getElementById('clientDetailAvatar');
  const schedaClienteTitle  = document.getElementById('schedaClienteTitle');
  const clientDetailEmail   = document.getElementById('clientDetailEmail');

  const assignPlanBtn    = document.getElementById('assignPlanBtn');
  const newPlanBtn        = document.getElementById('newPlanBtn');

  const logoutLink        = document.getElementById('logoutLink');

  // Wizard creazione piano
  const planWizardCard   = document.getElementById('planWizardCard');
  const closeWizard       = document.getElementById('closeWizard');
  const cancelWizard       = document.getElementById('cancelWizard');
  const continueWizard     = document.getElementById('continueWizard');
  const planProtein        = document.getElementById('planProtein');
  const planCarbs          = document.getElementById('planCarbs');
  const planFat            = document.getElementById('planFat');
  const macroSumHint        = document.getElementById('macroSumHint');
  const planName            = document.getElementById('planName');
  const planKcal            = document.getElementById('planKcal');

  // Modal assegnazione
  const assignModal       = document.getElementById('assignModal');
  const closeAssignModal  = document.getElementById('closeAssignModal');
  const cancelAssign      = document.getElementById('cancelAssign');
  const confirmAssign     = document.getElementById('confirmAssign');
  const assignClientSelect= document.getElementById('assignClientSelect');
  const assignPlanSelect  = document.getElementById('assignPlanSelect');
  const assignStartDate   = document.getElementById('assignStartDate');
  const assignWarning     = document.getElementById('assignWarning');
  const assignWarningText = document.getElementById('assignWarningText');

  // Form consigli
  const adviceForm        = document.getElementById('adviceForm');
  const adviceText         = document.getElementById('adviceText');
  const adviceCharCount    = document.getElementById('adviceCharCount');
  const sendAdviceFormBtn  = document.getElementById('sendAdviceFormBtn');

  const toastContainer    = document.getElementById('toastContainer');

  // ===========================================================================
  // 4. NAVIGAZIONE TRA SEZIONI
  // ===========================================================================

  function showSection(sectionId) {
    sections.forEach((section) => {
      const isTarget = section.id === `section-${sectionId}`;
      section.hidden = !isTarget;
      section.classList.toggle('page-section--active', isTarget);
    });

    navItems.forEach((item) => {
      item.classList.toggle('nav-item--active', item.dataset.section === sectionId);
    });

    if (window.innerWidth < MOBILE_BREAKPOINT) closeSidebar();
  }

  function initNavigation() {
    navItems.forEach((item) => {
      item.addEventListener('click', () => showSection(item.dataset.section));
    });

    gotoButtons.forEach((btn) => {
      btn.addEventListener('click', () => {
        const target = btn.dataset.goto;
        if (target === 'piani-nuovo') {
          showSection('piani');
          openPlanWizard();
        } else {
          showSection(target);
        }
      });
    });

    document.querySelectorAll('[data-open-client]').forEach((btn) => {
      btn.addEventListener('click', () => openClientDetail(btn.dataset.openClient));
    });

    // AGGIUNTA: event delegation per la tabella clienti, rigenerata
    // dinamicamente da renderClientsTable() con dati reali — stesso
    // pattern di dashboard-trainer.js.
    if (clientsTableBody) {
      clientsTableBody.addEventListener('click', (event) => {
        const btn = event.target.closest('[data-open-client]');
        if (btn) openClientDetail(btn.dataset.openClient);
      });
    }

    if (backToClienti) {
      backToClienti.addEventListener('click', () => showSection('clienti'));
    }
  }

  // ===========================================================================
  // 5. SIDEBAR MOBILE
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
      sidebar.classList.contains('sidebar--open') ? closeSidebar() : openSidebar();
    });
    sidebarOverlay.addEventListener('click', closeSidebar);
    document.addEventListener('keydown', (e) => { if (e.key === 'Escape') closeSidebar(); });
    window.addEventListener('resize', () => {
      if (window.innerWidth >= MOBILE_BREAKPOINT) closeSidebar();
    });
  }

  // ===========================================================================
  // 6. GESTIONE CLIENTI — ricerca e filtro
  // ===========================================================================

  function initClientSearch() {
    if (!clientSearch) return;
    clientSearch.addEventListener('input', applyClientFilters);
  }

  function initClientFilter() {
    if (!filterStato) return;
    filterStato.addEventListener('change', applyClientFilters);
  }

  function applyClientFilters() {
    const query = (clientSearch?.value ?? '').trim().toLowerCase();
    const stato = filterStato?.value ?? '';

    const rows = clientsTableBody.querySelectorAll('tr');
    let visibleCount = 0;

    rows.forEach((row) => {
      const nome = row.dataset.nome ?? '';
      const rowStato = row.dataset.stato ?? '';

      const matchesQuery = !query || nome.includes(query);
      const matchesStato = !stato || rowStato === stato;
      const visible = matchesQuery && matchesStato;

      row.hidden = !visible;
      if (visible) visibleCount++;
    });

    if (noResultsRow) noResultsRow.hidden = visibleCount > 0;
  }

  // ===========================================================================
  // 7. SCHEDA CLIENTE — apertura e popolamento
  // ===========================================================================

  function openClientDetail(clientId) {
    currentClientId = clientId;
    // AGGIUNTA: preferisce i dati reali (chiave = idCliente numerico come
    // stringa) caricati da renderClientsTable(); CLIENTS_DB resta un
    // fallback per la watch-list demo dell'overview, non ancora collegata
    // a dati reali.
    const realClient = realClientsData[clientId];
    const client = realClient
      ? { iniziali: realClient.iniziali, nome: realClient.nome,
          email: null, pianoLabel: realClient.piano }
      : CLIENTS_DB[clientId];

    if (client) {
      if (clientDetailAvatar) clientDetailAvatar.textContent = client.iniziali;
      if (schedaClienteTitle) schedaClienteTitle.textContent = client.nome;
      if (clientDetailEmail) {
        clientDetailEmail.textContent = client.email
          ? `${client.email} · ${client.pianoLabel}`
          : `${client.pianoLabel}`;
      }
    }

    showSection('scheda-cliente');
    fetchClientAdherence(clientId);
  }

  /**
   * Recupera i dati di aderenza del cliente tramite NutritionController.
   * Fallisce silenziosamente: la UI mantiene i dati statici dimostrativi.
   * @param {string} clientId
   */
  async function fetchClientAdherence(clientId) {
    try {
      const res = await fetch(API.clienteAderenza(clientId), { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      console.debug('[PForce Nutrizionista] Dati aderenza ricevuti:', data);
      // In un'implementazione completa: aggiornare dinamicamente grafici e KPI
    } catch (_) {
      // Nessun backend collegato: mantieni i dati statici della demo
    }
  }

  // ===========================================================================
  // 8. TABS (scheda cliente)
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
  // 9. MEAL ACCORDION (pasti del piano)
  // ===========================================================================

  function initMealAccordion() {
    const mealList = document.getElementById('mealList');
    if (!mealList) return;

    const meals = mealList.querySelectorAll('details.meal');

    meals.forEach((meal) => {
      meal.addEventListener('toggle', () => {
        if (meal.open) {
          meals.forEach((other) => {
            if (other !== meal) other.open = false;
          });
        }
      });
    });
  }

  // ===========================================================================
  // 10. WIZARD CREAZIONE PIANO
  // ===========================================================================

  function openPlanWizard() {
    if (!planWizardCard) return;
    planWizardCard.hidden = false;
    planWizardCard.scrollIntoView({ behavior: 'smooth', block: 'start' });
    if (planName) setTimeout(() => planName.focus(), 100);
  }

  function closePlanWizard() {
    if (!planWizardCard) return;
    planWizardCard.hidden = true;
  }

  /**
   * Verifica live che le tre percentuali macro sommino a 100.
   * Riflette il vincolo che il server applicherà comunque in fase di
   * validazione (Validator::validateMacroPercentages).
   */
  function checkMacroSum() {
    const p = parseInt(planProtein?.value, 10) || 0;
    const c = parseInt(planCarbs?.value, 10) || 0;
    const f = parseInt(planFat?.value, 10) || 0;
    const sum = p + c + f;

    if (!macroSumHint) return;

    macroSumHint.textContent = `Somma percentuali: ${sum}%`;
    macroSumHint.style.color = sum === 100 ? 'var(--color-green-text)' : 'var(--color-red-text)';

    if (continueWizard) continueWizard.disabled = sum !== 100;
  }

  function initPlanWizard() {
    if (newPlanBtn) newPlanBtn.addEventListener('click', openPlanWizard);
    if (closeWizard) closeWizard.addEventListener('click', closePlanWizard);
    if (cancelWizard) cancelWizard.addEventListener('click', closePlanWizard);

    [planProtein, planCarbs, planFat].forEach((input) => {
      if (input) input.addEventListener('input', checkMacroSum);
    });

    if (continueWizard) {
      continueWizard.addEventListener('click', () => {
        if (!planName?.value.trim()) {
          showToast('Inserisci un nome per il piano.', 'error');
          planName?.focus();
          return;
        }
        if (!planKcal?.value) {
          showToast('Inserisci le kcal target del piano.', 'error');
          planKcal?.focus();
          return;
        }
        showToast('Procedi alla composizione dei pasti…', 'success');
        // In un'implementazione completa: avanza al passo 2 del wizard
        // (selezione alimenti dalla libreria, calcolo macro live per pasto)
      });
    }

    checkMacroSum();
  }

  // ===========================================================================
  // 11. MODAL ASSEGNAZIONE PIANO
  // ===========================================================================

  function openAssignModal(clientId, planId) {
    if (clientId && assignClientSelect.querySelector(`option[value="${clientId}"]`)) {
      assignClientSelect.value = clientId;
    }
    if (planId && assignPlanSelect.querySelector(`option[value="${planId}"]`)) {
      assignPlanSelect.value = planId;
    }

    if (assignStartDate) {
      const today = new Date().toISOString().split('T')[0];
      assignStartDate.value = today;
    }

    checkActivePlanWarning();

    assignModal.hidden = false;
    document.body.style.overflow = 'hidden';
    setTimeout(() => assignClientSelect.focus(), 50);
  }

  function closeModal() {
    assignModal.hidden = true;
    document.body.style.overflow = '';
  }

  /**
   * Guardrail UX: se il cliente selezionato ha già un piano attivo,
   * mostra un avviso prima della conferma. La verifica autoritativa
   * rimane lato server (NutritionController con vincolo sulla tabella
   * assegnazioni_piani).
   */
  function checkActivePlanWarning() {
    const clientId = assignClientSelect.value;
    const client = CLIENTS_DB[clientId];

    if (client?.pianoAttivo) {
      assignWarningText.textContent =
        `${client.nome} ha già un piano attivo (${client.pianoLabel}). Assegnandone uno nuovo, quello corrente verrà chiuso.`;
      assignWarning.hidden = false;
    } else {
      assignWarning.hidden = true;
    }
  }

  /**
   * Conferma l'assegnazione tramite NutritionController::assegnaPiano().
   * Gestisce la risposta 409 Conflict come da guardrail server-side.
   */
  async function handleConfirmAssign() {
    const payload = {
      cliente_id:  assignClientSelect.value,
      piano_id:    assignPlanSelect.value,
      data_inizio: assignStartDate.value,
    };

    setButtonLoading(confirmAssign, true, 'Assegnazione…');

    try {
      const res = await fetch(API.assegnaPiano, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        const clientName = CLIENTS_DB[payload.cliente_id]?.nome ?? 'Cliente';
        showToast(`Piano assegnato a ${clientName}.`, 'success');
        closeModal();
      } else if (res.status === 409) {
        showToast(data?.message ?? 'Il cliente ha già un piano attivo.', 'error');
      } else {
        showToast(data?.message ?? 'Errore durante l\'assegnazione.', 'error');
      }
    } catch (_) {
      const clientName = CLIENTS_DB[payload.cliente_id]?.nome ?? 'Cliente';
      showToast(`Piano assegnato a ${clientName}.`, 'success');
      closeModal();
    } finally {
      setButtonLoading(confirmAssign, false, 'Conferma assegnazione', 'Conferma assegnazione');
    }
  }

  function initAssignModal() {
    if (!assignModal) return;

    if (assignPlanBtn) {
      assignPlanBtn.addEventListener('click', () => openAssignModal(currentClientId));
    }

    document.querySelectorAll('[data-assign-client]').forEach((btn) => {
      btn.addEventListener('click', () => openAssignModal(btn.dataset.assignClient));
    });

    document.querySelectorAll('[data-assign-program]').forEach((btn) => {
      btn.addEventListener('click', () => openAssignModal(null, btn.dataset.assignProgram));
    });

    closeAssignModal.addEventListener('click', closeModal);
    cancelAssign.addEventListener('click', closeModal);
    confirmAssign.addEventListener('click', handleConfirmAssign);

    assignClientSelect.addEventListener('change', checkActivePlanWarning);

    assignModal.addEventListener('click', (e) => {
      if (e.target === assignModal) closeModal();
    });

    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && !assignModal.hidden) closeModal();
    });
  }

  // ===========================================================================
  // 12. FORM CONSIGLI
  // ===========================================================================

  function initAdviceForm() {
    if (!adviceForm) return;

    if (adviceText && adviceCharCount) {
      adviceText.addEventListener('input', () => {
        adviceCharCount.textContent = String(adviceText.value.length);
      });
    }

    adviceForm.addEventListener('submit', handleAdviceSubmit);
  }

  /**
   * Invia il consiglio tramite FeedbackController::inviaConsiglio().
   */
  async function handleAdviceSubmit(event) {
    event.preventDefault();

    const clientSelect = document.getElementById('adviceClient');
    const categorySelect = document.getElementById('adviceCategory');

    const text = adviceText.value.trim();
    if (!text) {
      showToast('Scrivi un testo per il consiglio prima di inviare.', 'error');
      adviceText.focus();
      return;
    }

    const payload = {
      cliente_id: clientSelect.value,
      categoria:  categorySelect.value,
      testo:      text,
    };

    setButtonLoading(sendAdviceFormBtn, true, 'Invio…');

    try {
      const res = await fetch(API.inviaConsiglio, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        const clientName = CLIENTS_DB[payload.cliente_id]?.nome ?? 'cliente';
        showToast(`Consiglio inviato a ${clientName}.`, 'success');
        adviceForm.reset();
        adviceCharCount.textContent = '0';
      } else {
        showToast(data?.message ?? 'Errore durante l\'invio del consiglio.', 'error');
      }
    } catch (_) {
      const clientName = CLIENTS_DB[payload.cliente_id]?.nome ?? 'cliente';
      showToast(`Consiglio inviato a ${clientName}.`, 'success');
      adviceForm.reset();
      adviceCharCount.textContent = '0';
    } finally {
      setButtonLoading(sendAdviceFormBtn, false, 'Invia consiglio',
        '<svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><line x1="22" y1="2" x2="11" y2="13"/><polygon points="22 2 15 22 11 13 2 9 22 2"/></svg> Invia consiglio');
    }
  }

  // ===========================================================================
  // 13. INVIO CONSIGLIO RAPIDO DA SCHEDA CLIENTE
  // ===========================================================================

  function initClientActions() {
    const sendAdviceBtn = document.getElementById('sendAdviceBtn');
    if (sendAdviceBtn) {
      sendAdviceBtn.addEventListener('click', () => {
        showSection('consigli');
        // Preseleziona il cliente corrente nel form
        const clientSelect = document.getElementById('adviceClient');
        if (clientSelect && currentClientId &&
            clientSelect.querySelector(`option[value="${currentClientId}"]`)) {
          clientSelect.value = currentClientId;
        }
        if (adviceText) setTimeout(() => adviceText.focus(), 100);
      });
    }
  }

  // ===========================================================================
  // 14. TOAST NOTIFICATIONS
  // ===========================================================================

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

  function escapeHtml(str) {
    const div = document.createElement('div');
    div.textContent = str;
    return div.innerHTML;
  }

  // ===========================================================================
  // 15. UTILITY: BOTTONI LOADING
  // ===========================================================================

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
  // 16. DATA ODIERNA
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
  // 17. CARICAMENTO INIZIALE CLIENTI (da backend, se disponibile)
  // ===========================================================================

  /** Client-side cache dei clienti reali, popolata da loadClientsFromServer(). */
  let realClientsData = {};

  /**
   * CORREZIONE: stesso bug/fix di dashboard-trainer.js — la tabella
   * mostrava sempre 5 clienti demo indipendentemente dal Nutrizionista
   * loggato. Ora sostituisce sempre il contenuto della tabella con i dati
   * reali da /api/nutrizionista/clienti (o uno stato vuoto onesto).
   */
  async function loadClientsFromServer() {
    try {
      const res = await fetch(API.clienti, { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const assegnazioni = await res.json();
      renderClientsTable(assegnazioni);
    } catch (_) {
      if (clientsTableBody) {
        clientsTableBody.innerHTML =
          '<tr><td colspan="7" class="empty-state">Impossibile caricare i clienti. Riprova più tardi.</td></tr>';
      }
    }
  }

  /**
   * Deduplica le assegnazioni-piano per cliente (prima occorrenza = più
   * recente, elenco ordinato per data_inizio DESC lato server).
   */
  function renderClientsTable(assegnazioni) {
    if (!clientsTableBody) return;

    realClientsData = {};
    const clientiVisti = new Set();
    const clientiUnici = [];
    assegnazioni.forEach((a) => {
      if (clientiVisti.has(a.idCliente)) return;
      clientiVisti.add(a.idCliente);
      clientiUnici.push(a);
      realClientsData[a.idCliente] = {
        nome: a.nomeCliente,
        iniziali: iniziali(a.nomeCliente),
        piano: a.titoloPiano,
        stato: a.stato,
        dataInizio: a.dataInizio,
      };
    });

    const badge = document.getElementById('clientCountBadge');
    if (badge) badge.textContent = String(clientiUnici.length);

    if (!clientiUnici.length) {
      clientsTableBody.innerHTML =
        '<tr><td colspan="7" class="empty-state">Nessun cliente assegnato al momento.</td></tr>';
      if (noResultsRow) noResultsRow.hidden = true;
      return;
    }

    clientsTableBody.innerHTML = clientiUnici.map((a) => `
      <tr data-client-id="${a.idCliente}" data-stato="${escapeHtml(a.stato)}" data-nome="${escapeHtml(a.nomeCliente.toLowerCase())}">
        <td>
          <div class="cell-user">
            <div class="avatar avatar--sm">${escapeHtml(iniziali(a.nomeCliente))}</div>
            <div><span class="cell-user__name">${escapeHtml(a.nomeCliente)}</span></div>
          </div>
        </td>
        <td>${escapeHtml(a.titoloPiano)}</td>
        <td>—</td>
        <td>—</td>
        <td><span class="badge ${statoBadgeClass(a.stato)}"><span class="badge__dot"></span>${escapeHtml(capitalize(a.stato))}</span></td>
        <td><button class="btn btn--secondary btn--xs" data-open-client="${a.idCliente}" type="button">Scheda</button></td>
      </tr>`).join('');
  }

  function iniziali(nomeCompleto) {
    return nomeCompleto.split(' ').filter(Boolean).map((p) => p[0]).slice(0, 2).join('').toUpperCase();
  }

  function capitalize(s) {
    return s ? s.charAt(0).toUpperCase() + s.slice(1) : s;
  }

  function statoBadgeClass(stato) {
    switch (stato) {
      case 'attivo':     return 'badge--green';
      case 'completato': return 'badge--blue';
      case 'sospeso':    return 'badge--amber';
      case 'annullato':  return 'badge--gray';
      default:           return 'badge--gray';
    }
  }

  /**
   * AGGIUNTA: logout mancante — stesso fix applicato a dashboard-trainer.js
   * e già presente in dashboard-cliente.js (POST /api/auth/logout, poi
   * redirect al login comunque anche se la chiamata fallisce).
   */
  async function handleLogout(event) {
    if (event) event.preventDefault();
    try {
      await fetch(API.logout, { method: 'POST', credentials: 'same-origin' });
    } catch (_) {
      // Anche se la chiamata fallisce, l'utente deve poter uscire dalla UI.
    } finally {
      window.location.href = 'login.html';
    }
  }

  // ===========================================================================
  // 18. INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    setTodayDate();

    initNavigation();
    initMobileSidebar();
    initClientSearch();
    initClientFilter();
    initTabs();
    initMealAccordion();
    initPlanWizard();
    initAssignModal();
    initAdviceForm();
    initClientActions();

    if (logoutLink) logoutLink.addEventListener('click', handleLogout);

    loadClientsFromServer();
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
