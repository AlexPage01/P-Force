/**
 * =============================================================================
 * P-FORCE  |  dashboard-trainer.js
 *
 * Logica View per la Dashboard Trainer — SPA a sezioni commutabili.
 *
 * Funzioni coperte:
 *   1. Gestione clienti  → ricerca, filtro per stato, apertura scheda cliente.
 *   2. Assegnazione allenamenti → modal di assegnazione programma con
 *      guardrail "cliente già con programma attivo" (rispecchia il vincolo
 *      server-side implementato in WorkoutController/AssegnazioneProgramma).
 *   3. Monitoraggio progressi → tab Progressi nella scheda cliente con
 *      grafico andamento peso e aderenza settimanale.
 *
 * Mapping endpoint → Controller C++:
 *   UserController     → GET  /api/trainer/clienti
 *                         GET  /api/trainer/clienti/:id
 *                         POST /api/trainer/clienti/:id/nota
 *
 *   WorkoutController  → GET  /api/trainer/programmi
 *                         GET  /api/trainer/clienti/:id/progressi
 *                         POST /api/trainer/assegna-programma
 *                         (guardrail: 409 Conflict se cliente ha già
 *                          un programma attivo — vedi handleConfirmAssign)
 *
 *   FeedbackController → POST /api/trainer/clienti/:id/messaggio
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

(function PForceDashboardTrainer() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const API = {
    clienti:           '/api/trainer/clienti',
    clienteDettaglio:  (id) => `/api/trainer/clienti/${id}`,
    clienteProgressi:  (id) => `/api/trainer/clienti/${id}/progressi`,
    clienteNota:       (id) => `/api/trainer/clienti/${id}/nota`,
    clienteMessaggio:  (id) => `/api/trainer/clienti/${id}/messaggio`,
    programmi:         '/api/trainer/programmi',
    assegnaProgramma:  '/api/trainer/assegna-programma',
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
   * Dati clienti specchiati dal markup statico, usati per popolare la scheda
   * cliente dinamicamente senza richiedere il backend durante lo sviluppo.
   * In produzione questi dati arriverebbero da GET /api/trainer/clienti/:id.
   */
  const CLIENTS_DB = {
    'mario-rossi': {
      nome: 'Mario Rossi', iniziali: 'MR',
      email: 'mario.rossi@esempio.it', clienteDal: '3 marzo 2026',
      programmaAttivo: true,
    },
    'laura-bianchi': {
      nome: 'Laura Bianchi', iniziali: 'LB',
      email: 'laura.bianchi@esempio.it', clienteDal: '18 aprile 2026',
      programmaAttivo: true,
    },
    'giuseppe-verdi': {
      nome: 'Giuseppe Verdi', iniziali: 'GV',
      email: 'g.verdi@esempio.it', clienteDal: '2 febbraio 2026',
      programmaAttivo: true,
    },
    'federico-tani': {
      nome: 'Federico Tani', iniziali: 'FT',
      email: 'f.tani@esempio.it', clienteDal: '10 maggio 2026',
      programmaAttivo: true,
    },
    'chiara-russo': {
      nome: 'Chiara Russo', iniziali: 'CR',
      email: 'chiara.russo@esempio.it', clienteDal: '26 giugno 2026',
      programmaAttivo: false,
    },
  };

  // ===========================================================================
  // 2. STATO LOCALE
  // ===========================================================================

  let currentClientId = null;

  // ===========================================================================
  // 3. RIFERIMENTI DOM
  // ===========================================================================

  const sidebar        = document.getElementById('sidebar');
  const sidebarOverlay  = document.getElementById('sidebarOverlay');
  const menuBtn         = document.getElementById('menuBtn');
  const navItems        = document.querySelectorAll('.nav-item[data-section]');
  const sections        = document.querySelectorAll('.page-section');
  const gotoButtons     = document.querySelectorAll('[data-goto]');

  const todayDateEl     = document.getElementById('todayDate');

  const clientSearch    = document.getElementById('clientSearch');
  const filterStato     = document.getElementById('filterStato');
  const clientsTableBody= document.getElementById('clientsTableBody');
  const noResultsRow    = document.getElementById('noResultsRow');

  const backToClienti   = document.getElementById('backToClienti');
  const clientDetailAvatar = document.getElementById('clientDetailAvatar');
  const schedaClienteTitle = document.getElementById('schedaClienteTitle');
  const clientDetailEmail  = document.getElementById('clientDetailEmail');

  const assignProgramBtn  = document.getElementById('assignProgramBtn');
  const newProgramBtn     = document.getElementById('newProgramBtn');

  const logoutLink        = document.getElementById('logoutLink');

  // Modal assegnazione
  const assignModal       = document.getElementById('assignModal');
  const closeAssignModal  = document.getElementById('closeAssignModal');
  const cancelAssign      = document.getElementById('cancelAssign');
  const confirmAssign     = document.getElementById('confirmAssign');
  const assignClientSelect= document.getElementById('assignClientSelect');
  const assignProgramSelect = document.getElementById('assignProgramSelect');
  const assignStartDate   = document.getElementById('assignStartDate');
  const assignWarning     = document.getElementById('assignWarning');
  const assignWarningText = document.getElementById('assignWarningText');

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
        if (target === 'programmi-nuovo') {
          showSection('programmi');
          showToast('Apertura editor nuovo programma…', 'success');
        } else {
          showSection(target);
        }
      });
    });

    // Bottoni "Scheda" statici (es. watch-list nell'overview, ancora demo).
    document.querySelectorAll('[data-open-client]').forEach((btn) => {
      btn.addEventListener('click', () => openClientDetail(btn.dataset.openClient));
    });

    // AGGIUNTA: event delegation per la tabella clienti, che ora viene
    // rigenerata dinamicamente da renderClientsTable() con dati reali —
    // i bottoni "Scheda" al suo interno non esistono ancora al momento di
    // questo binding, quindi vanno intercettati sul contenitore stabile.
    if (clientsTableBody) {
      clientsTableBody.addEventListener('click', (event) => {
        const btn = event.target.closest('[data-open-client]');
        if (btn) openClientDetail(btn.dataset.openClient);
      });
    }

    if (backToClienti) {
      backToClienti.addEventListener('click', () => showSection('clienti'));
    }

    if (newProgramBtn) {
      newProgramBtn.addEventListener('click', () => {
        showToast('Apertura editor nuovo programma…', 'success');
      });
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

  /** Applica filtro testo + filtro stato sulle righe della tabella clienti. */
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

  /**
   * Apre la scheda di dettaglio per il cliente indicato.
   * @param {string} clientId
   */
  function openClientDetail(clientId) {
    currentClientId = clientId;
    // AGGIUNTA: preferisce i dati reali (chiave = idCliente numerico come
    // stringa) caricati da renderClientsTable(); CLIENTS_DB resta un
    // fallback per la watch-list demo dell'overview, non ancora collegata
    // a dati reali.
    const realClient = realClientsData[clientId];
    const client = realClient
      ? { iniziali: realClient.iniziali, nome: realClient.nome,
          email: null, clienteDal: `${realClient.dataInizio}` }
      : CLIENTS_DB[clientId];

    if (client) {
      if (clientDetailAvatar) clientDetailAvatar.textContent = client.iniziali;
      if (schedaClienteTitle) schedaClienteTitle.textContent = client.nome;
      if (clientDetailEmail) {
        clientDetailEmail.textContent = client.email
          ? `${client.email} · Cliente dal ${client.clienteDal}`
          : `Cliente dal ${client.clienteDal}`;
      }
    }

    showSection('scheda-cliente');

    // Carica dati progressi reali, se backend disponibile
    fetchClientProgress(clientId);
  }

  /**
   * Recupera i dati di progresso del cliente tramite WorkoutController.
   * Fallisce silenziosamente: la UI mantiene i dati statici dimostrativi.
   * @param {string} clientId
   */
  async function fetchClientProgress(clientId) {
    try {
      const res = await fetch(API.clienteProgressi(clientId), { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      // In un'implementazione completa: aggiornare dinamicamente grafici e KPI
      // con `data` (peso, aderenza, sessioni, ecc.)
      console.debug('[PForce Trainer] Dati progressi ricevuti:', data);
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
  // 9. MODAL ASSEGNAZIONE PROGRAMMA
  // ===========================================================================

  /**
   * Apre il modal di assegnazione, preselezionando cliente e programma se
   * forniti (es. da bottone "Assegna" su una riga tabella o card programma).
   * @param {string} [clientId]
   * @param {string} [programId]
   */
  function openAssignModal(clientId, programId) {
    if (clientId && assignClientSelect.querySelector(`option[value="${clientId}"]`)) {
      assignClientSelect.value = clientId;
    }
    if (programId && assignProgramSelect.querySelector(`option[value="${programId}"]`)) {
      assignProgramSelect.value = programId;
    }

    // Imposta la data odierna come default
    if (assignStartDate) {
      const today = new Date().toISOString().split('T')[0];
      assignStartDate.value = today;
    }

    checkActiveProgramWarning();

    assignModal.hidden = false;
    document.body.style.overflow = 'hidden';

    // Focus management per accessibilità
    setTimeout(() => assignClientSelect.focus(), 50);
  }

  function closeModal() {
    assignModal.hidden = true;
    document.body.style.overflow = '';
  }

  /**
   * Guardrail UX: se il cliente selezionato ha già un programma attivo,
   * mostra un avviso prima della conferma. La verifica autoritativa
   * rimane comunque lato server (Controller C++ con vincolo RESTRICT/CASCADE
   * sulla tabella assegnazioni_programmi).
   */
  function checkActiveProgramWarning() {
    const clientId = assignClientSelect.value;
    const client = CLIENTS_DB[clientId];

    if (client?.programmaAttivo) {
      assignWarningText.textContent =
        `${client.nome} ha già un programma attivo. Assegnandone uno nuovo, quello corrente verrà chiuso.`;
      assignWarning.hidden = false;
    } else {
      assignWarning.hidden = true;
    }
  }

  /**
   * Conferma l'assegnazione tramite WorkoutController::assegnaProgramma().
   * Gestisce la risposta 409 Conflict come da guardrail server-side
   * (vedi P-Force_UserFlow_v1.0: "Cliente già con programma attivo").
   */
  async function handleConfirmAssign() {
    const payload = {
      cliente_id:  assignClientSelect.value,
      programma_id: assignProgramSelect.value,
      data_inizio: assignStartDate.value,
    };

    setButtonLoading(confirmAssign, true, 'Assegnazione…');

    try {
      const res = await fetch(API.assegnaProgramma, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
        credentials: 'same-origin',
      });

      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        const clientName = CLIENTS_DB[payload.cliente_id]?.nome ?? 'Cliente';
        showToast(`Programma assegnato a ${clientName}.`, 'success');
        closeModal();
      } else if (res.status === 409) {
        // Guardrail: cliente già con programma attivo, server ha rifiutato
        showToast(data?.message ?? 'Il cliente ha già un programma attivo.', 'error');
      } else {
        showToast(data?.message ?? 'Errore durante l\'assegnazione.', 'error');
      }
    } catch (_) {
      // Backend non disponibile: simula successo per la demo frontend
      const clientName = CLIENTS_DB[payload.cliente_id]?.nome ?? 'Cliente';
      showToast(`Programma assegnato a ${clientName}.`, 'success');
      closeModal();
    } finally {
      setButtonLoading(confirmAssign, false, 'Conferma assegnazione', 'Conferma assegnazione');
    }
  }

  function initAssignModal() {
    if (!assignModal) return;

    // Bottone "Assegna programma" nella scheda cliente
    if (assignProgramBtn) {
      assignProgramBtn.addEventListener('click', () => openAssignModal(currentClientId));
    }

    // Bottoni "Assegna" nella tabella clienti (riga senza programma)
    document.querySelectorAll('[data-assign-client]').forEach((btn) => {
      btn.addEventListener('click', () => openAssignModal(btn.dataset.assignClient));
    });

    // Bottoni "Assegna" nelle card programma (sezione Programmi)
    document.querySelectorAll('[data-assign-program]').forEach((btn) => {
      btn.addEventListener('click', () => openAssignModal(null, btn.dataset.assignProgram));
    });

    closeAssignModal.addEventListener('click', closeModal);
    cancelAssign.addEventListener('click', closeModal);
    confirmAssign.addEventListener('click', handleConfirmAssign);

    assignClientSelect.addEventListener('change', checkActiveProgramWarning);

    // Chiudi cliccando sul backdrop
    assignModal.addEventListener('click', (e) => {
      if (e.target === assignModal) closeModal();
    });

    // Chiudi con Escape
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && !assignModal.hidden) closeModal();
    });
  }

  // ===========================================================================
  // 10. INVIO MESSAGGIO / NOTA CLIENTE (placeholder azioni)
  // ===========================================================================

  function initClientActions() {
    const sendAdviceBtn = document.getElementById('sendAdviceBtn');
    if (sendAdviceBtn) {
      sendAdviceBtn.addEventListener('click', () => {
        showToast('Apertura composer messaggio…', 'success');
      });
    }
  }

  // ===========================================================================
  // 11. TOAST NOTIFICATIONS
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
  // 12. UTILITY: BOTTONI LOADING
  // ===========================================================================

  function setButtonLoading(btn, loading, loadingText, restoreText) {
    if (!btn) return;
    if (loading) {
      btn.dataset.originalText = btn.textContent;
      btn.textContent = loadingText;
      btn.disabled = true;
    } else {
      btn.textContent = restoreText ?? btn.dataset.originalText ?? loadingText;
      btn.disabled = false;
    }
  }

  // ===========================================================================
  // 13. DATA ODIERNA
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
  // 14. CARICAMENTO INIZIALE CLIENTI (da backend, se disponibile)
  // ===========================================================================

  /** Client-side cache dei clienti reali, popolata da loadClientsFromServer(). */
  let realClientsData = {};

  /**
   * CORREZIONE: la tabella clienti mostrava sempre 5 righe statiche demo
   * (Mario Rossi, Laura Bianchi, ...) indipendentemente dal Trainer
   * effettivamente loggato — bug segnalato dall'utente ("alla prima
   * registrazione non devo trovare già dei clienti che seguo"). La fetch
   * verso /api/trainer/clienti veniva già fatta ma il risultato non era
   * mai usato per sostituire il markup statico. Ora sostituisce sempre il
   * contenuto della tabella con i dati reali (o uno stato vuoto onesto).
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
   * Deduplica le assegnazioni per cliente (la prima occorrenza è la più
   * recente, essendo l'elenco ordinato per data_inizio DESC lato server) e
   * ridisegna la tabella. Le colonne "Sessioni/sett." e "Aderenza" non sono
   * calcolabili onestamente con i dati oggi disponibili (nessun target di
   * frequenza settimanale nello schema): restano un trattino invece di
   * inventare un numero.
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
        programma: a.titoloPrograma,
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
        <td>${escapeHtml(a.titoloPrograma)}</td>
        <td>—</td>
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
   * AGGIUNTA: logout mancante — la sidebar aveva un link statico verso
   * login.html senza mai invalidare la sessione lato server (stessa
   * funzione di dashboard-cliente.js: POST /api/auth/logout, poi redirect
   * comunque anche se la chiamata fallisce).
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
  // 15. INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    setTodayDate();

    initNavigation();
    initMobileSidebar();
    initClientSearch();
    initClientFilter();
    initTabs();
    initAssignModal();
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
