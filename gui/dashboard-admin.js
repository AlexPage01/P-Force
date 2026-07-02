/**
 * =============================================================================
 * P-FORCE  |  dashboard-admin.js
 *
 * Logica View per la Dashboard Admin — SPA a sezioni commutabili.
 *
 * NOTA DI SCOPE: il ruolo Admin è documentato come EXT-09, fuori scope per
 * la v1.0 universitaria. Questo file implementa lo scaffold frontend
 * coerente con la classe Admin.h/.cpp già presente nel modello OOP
 * (UtenteSnapshot, StatReport, livelloPrivilegio_).
 *
 * Funzioni coperte:
 *   1. Gestione utenti → ricerca, filtro per ruolo/stato, scheda utente
 *      con azioni amministrative: cambio ruolo, disabilita/abilita account
 *      (con guardrail "assegnazioni attive"), reset password temporanea.
 *   2. Statistiche piattaforma → KPI globali, distribuzione utenti,
 *      crescita, aderenza media per ruolo professionista.
 *
 * Mapping endpoint → Admin.h (Controller/Service layer):
 *   GET  /api/admin/utenti                  → Admin::getUtentiSnapshot(filtro)
 *   GET  /api/admin/utenti/:id               → dettaglio singolo utente
 *   POST /api/admin/utenti/:id/ruolo         → Admin::cambiaRuolo(id, ruolo)
 *   POST /api/admin/utenti/:id/disabilita    → Admin::disabilitaAccount(id)
 *                                               (guardrail: 409 se assegnazioni attive)
 *   POST /api/admin/utenti/:id/abilita       → Admin::abilitaAccount(id)
 *   POST /api/admin/utenti/:id/reset-password→ Admin::generaPasswordTemporanea()
 *   GET  /api/admin/statistiche              → Admin::getStatisticheGlobali()
 *                                               (struct StatReport)
 *
 * Privilegio richiesto (Admin::hasPrivilegio):
 *   Livello 1 — sola lettura (utenti, statistiche, log)
 *   Livello 2 — gestione account (disabilita, abilita, cambia ruolo)
 *   Livello 3 — operazioni critiche (reset password, backup, log completo)
 *   Questa demo assume sessione con livello 3 (Super Admin).
 *
 * Tutte le chiamate fetch falliscono silenziosamente sui dati statici del
 * markup se il backend non è collegato.
 *
 * Pattern: IIFE, ES2020.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceDashboardAdmin() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const API = {
    utenti:            '/api/admin/utenti',
    utenteDettaglio:   (id) => `/api/admin/utenti/${id}`,
    cambiaRuolo:       (id) => `/api/admin/utenti/${id}/ruolo`,
    disabilitaAccount: (id) => `/api/admin/utenti/${id}/disabilita`,
    abilitaAccount:    (id) => `/api/admin/utenti/${id}/abilita`,
    resetPassword:     (id) => `/api/admin/utenti/${id}/reset-password`,
    statistiche:       '/api/admin/statistiche',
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
   * Dati utenti specchiati dal markup statico (UtenteSnapshot lato C++),
   * usati per popolare la scheda utente dinamicamente in fase di sviluppo
   * frontend senza richiedere il backend.
   */
  const USERS_DB = {
    '42': {
      nome: 'Marco Bianchi', iniziali: 'MB', email: 'marco@pforce.it',
      ruolo: 'trainer', stato: 'attivo', registrato: '12/01/2025', ultimoAccesso: 'Ieri',
      assegnazioniAttive: true,
      extra: { label: 'Programmi creati', value: '8', sub: '12 clienti assegnati' },
    },
    '17': {
      nome: 'Mario Rossi', iniziali: 'MR', email: 'mario.rossi@esempio.it',
      ruolo: 'cliente', stato: 'attivo', registrato: '03/03/2026', ultimoAccesso: 'Oggi',
      assegnazioniAttive: true,
      extra: { label: 'Programma attivo', value: '1', sub: 'Full Body 3x' },
    },
    '8': {
      nome: 'Sara Bianchi', iniziali: 'SB', email: 'sara.bianchi@pforce.it',
      ruolo: 'nutrizionista', stato: 'attivo', registrato: '28/11/2024', ultimoAccesso: '2 ore fa',
      assegnazioniAttive: true,
      extra: { label: 'Piani creati', value: '14', sub: '8 clienti assegnati' },
    },
    '63': {
      nome: 'Elena Conti', iniziali: 'EC', email: 'elena.conti@esempio.it',
      ruolo: 'cliente', stato: 'disabilitato', registrato: '15/09/2025', ultimoAccesso: '22 giorni fa',
      assegnazioniAttive: false,
      extra: { label: 'Programma attivo', value: '0', sub: 'Nessuno' },
    },
    '91': {
      nome: 'Chiara Russo', iniziali: 'CR', email: 'chiara.russo@esempio.it',
      ruolo: 'cliente', stato: 'attivo', registrato: '26/06/2026', ultimoAccesso: 'Mai effettuato',
      assegnazioniAttive: false,
      extra: { label: 'Programma attivo', value: '0', sub: 'Nessuno' },
    },
  };

  const ROLE_LABELS = {
    cliente: 'Cliente',
    trainer: 'Trainer',
    nutrizionista: 'Nutrizionista',
  };

  const ROLE_BADGE_CLASS = {
    cliente: 'badge--gray',
    trainer: 'badge--blue',
    nutrizionista: 'badge--amber',
  };

  // ===========================================================================
  // 2. STATO LOCALE
  // ===========================================================================

  let currentUserId = null;

  /** Callback da eseguire alla conferma del modal generico. */
  let pendingConfirmAction = null;

  // ===========================================================================
  // 3. RIFERIMENTI DOM
  // ===========================================================================

  const sidebar         = document.getElementById('sidebar');
  const sidebarOverlay   = document.getElementById('sidebarOverlay');
  const menuBtn          = document.getElementById('menuBtn');
  const navItems         = document.querySelectorAll('.nav-item[data-section]');
  const sections         = document.querySelectorAll('.page-section');

  const todayDateEl      = document.getElementById('todayDate');

  const closeScopeBanner = document.getElementById('closeScopeBanner');
  const scopeBanner       = document.querySelector('.scope-banner');

  const userSearch       = document.getElementById('userSearch');
  const filterRuolo      = document.getElementById('filterRuolo');
  const filterStato      = document.getElementById('filterStato');
  const usersTableBody   = document.getElementById('usersTableBody');
  const noResultsRow     = document.getElementById('noResultsRow');

  const backToUtenti       = document.getElementById('backToUtenti');
  const userDetailAvatar   = document.getElementById('userDetailAvatar');
  const schedaUtenteTitle  = document.getElementById('schedaUtenteTitle');
  const userDetailId       = document.getElementById('userDetailId');
  const userDetailEmail    = document.getElementById('userDetailEmail');
  const userDetailStatus   = document.getElementById('userDetailStatus');
  const userDetailRole     = document.getElementById('userDetailRole');
  const userDetailRegDate  = document.getElementById('userDetailRegDate');
  const userDetailLastLogin= document.getElementById('userDetailLastLogin');
  const userDetailExtraLabel = document.getElementById('userDetailExtraLabel');
  const userDetailExtraValue = document.getElementById('userDetailExtraValue');
  const userDetailExtraSub   = document.getElementById('userDetailExtraSub');
  const activeAssignmentsWarning = document.getElementById('activeAssignmentsWarning');

  const changeRoleSelect  = document.getElementById('changeRoleSelect');
  const changeRoleBtn     = document.getElementById('changeRoleBtn');
  const toggleAccountBtn  = document.getElementById('toggleAccountBtn');
  const resetPasswordBtn  = document.getElementById('resetPasswordBtn');

  // Modal conferma
  const confirmModal      = document.getElementById('confirmModal');
  const confirmModalText  = document.getElementById('confirmModalText');
  const closeConfirmModal = document.getElementById('closeConfirmModal');
  const cancelConfirm     = document.getElementById('cancelConfirm');
  const confirmActionBtn  = document.getElementById('confirmActionBtn');

  // Modal password temporanea
  const tempPasswordModal     = document.getElementById('tempPasswordModal');
  const tempPasswordValue     = document.getElementById('tempPasswordValue');
  const closeTempPasswordModal= document.getElementById('closeTempPasswordModal');
  const closeTempPasswordBtn  = document.getElementById('closeTempPasswordBtn');
  const copyTempPassword      = document.getElementById('copyTempPassword');

  const exportStatsBtn    = document.getElementById('exportStatsBtn');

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

    document.querySelectorAll('[data-open-user]').forEach((btn) => {
      btn.addEventListener('click', () => openUserDetail(btn.dataset.openUser));
    });

    if (backToUtenti) {
      backToUtenti.addEventListener('click', () => showSection('utenti'));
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
  // 6. SCOPE BANNER (chiudibile, persiste in sessionStorage)
  // ===========================================================================

  function initScopeBanner() {
    if (!scopeBanner) return;

    try {
      if (sessionStorage.getItem('pf_admin_scope_dismissed') === '1') {
        scopeBanner.hidden = true;
      }
    } catch (_) { /* sessionStorage non disponibile: banner resta visibile */ }

    if (closeScopeBanner) {
      closeScopeBanner.addEventListener('click', () => {
        scopeBanner.hidden = true;
        try { sessionStorage.setItem('pf_admin_scope_dismissed', '1'); } catch (_) {}
      });
    }
  }

  // ===========================================================================
  // 7. GESTIONE UTENTI — ricerca e filtri
  // ===========================================================================

  function initUserFilters() {
    if (userSearch) userSearch.addEventListener('input', applyUserFilters);
    if (filterRuolo) filterRuolo.addEventListener('change', applyUserFilters);
    if (filterStato) filterStato.addEventListener('change', applyUserFilters);
  }

  function applyUserFilters() {
    const query = (userSearch?.value ?? '').trim().toLowerCase();
    const ruolo = filterRuolo?.value ?? '';
    const stato = filterStato?.value ?? '';

    const rows = usersTableBody.querySelectorAll('tr');
    let visibleCount = 0;

    rows.forEach((row) => {
      const nome = row.dataset.nome ?? '';
      const rowRuolo = row.dataset.ruolo ?? '';
      const rowStato = row.dataset.stato ?? '';

      const matchesQuery = !query || nome.includes(query);
      const matchesRuolo = !ruolo || rowRuolo === ruolo;
      const matchesStato = !stato || rowStato === stato;
      const visible = matchesQuery && matchesRuolo && matchesStato;

      row.hidden = !visible;
      if (visible) visibleCount++;
    });

    if (noResultsRow) noResultsRow.hidden = visibleCount > 0;
  }

  // ===========================================================================
  // 8. SCHEDA UTENTE — apertura e popolamento
  // ===========================================================================

  function openUserDetail(userId) {
    currentUserId = userId;
    const user = USERS_DB[userId];
    if (!user) return;

    if (userDetailAvatar) userDetailAvatar.textContent = user.iniziali;
    if (schedaUtenteTitle) schedaUtenteTitle.textContent = user.nome;
    if (userDetailId) userDetailId.textContent = userId;
    if (userDetailEmail) userDetailEmail.textContent = user.email;
    if (userDetailRole) userDetailRole.textContent = ROLE_LABELS[user.ruolo] ?? user.ruolo;
    if (userDetailRegDate) userDetailRegDate.textContent = user.registrato;
    if (userDetailLastLogin) userDetailLastLogin.textContent = user.ultimoAccesso;

    if (userDetailExtraLabel) userDetailExtraLabel.textContent = user.extra.label;
    if (userDetailExtraValue) userDetailExtraValue.textContent = user.extra.value;
    if (userDetailExtraSub) userDetailExtraSub.textContent = user.extra.sub;

    updateStatusBadge(user.stato);
    updateToggleAccountButton(user.stato);

    if (changeRoleSelect) changeRoleSelect.value = user.ruolo;

    // Guardrail: mostra avviso solo se ci sono assegnazioni attive
    if (activeAssignmentsWarning) {
      activeAssignmentsWarning.hidden = !user.assegnazioniAttive;
    }

    showSection('scheda-utente');
  }

  function updateStatusBadge(stato) {
    if (!userDetailStatus) return;
    const isActive = stato === 'attivo';
    userDetailStatus.className = `badge badge--lg ${isActive ? 'badge--green' : 'badge--red-soft'}`;
    userDetailStatus.innerHTML = `<span class="badge__dot"></span>${isActive ? 'Attivo' : 'Disabilitato'}`;
  }

  function updateToggleAccountButton(stato) {
    if (!toggleAccountBtn) return;
    const isActive = stato === 'attivo';
    toggleAccountBtn.className = `btn btn--sm ${isActive ? 'btn--danger' : 'btn--secondary'}`;
    toggleAccountBtn.innerHTML = isActive
      ? '<svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="12" cy="12" r="10"/><line x1="4.93" y1="4.93" x2="19.07" y2="19.07"/></svg> Disabilita account'
      : '<svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polyline points="20 6 9 17 4 12"/></svg> Riabilita account';
  }

  // ===========================================================================
  // 9. AZIONE: CAMBIO RUOLO
  // ===========================================================================

  function initChangeRole() {
    if (!changeRoleBtn) return;

    changeRoleBtn.addEventListener('click', () => {
      const newRole = changeRoleSelect.value;
      const user = USERS_DB[currentUserId];
      if (!user) return;

      if (newRole === user.ruolo) {
        showToast('Il ruolo selezionato è già quello attuale.', 'error');
        return;
      }

      openConfirmModal(
        `Confermi il cambio ruolo di ${user.nome} da ${ROLE_LABELS[user.ruolo]} a ${ROLE_LABELS[newRole]}? L'utente dovrà effettuare nuovamente il login per applicare le nuove autorizzazioni.`,
        () => executeChangeRole(currentUserId, newRole)
      );
    });
  }

  /**
   * Esegue il cambio ruolo tramite Admin::cambiaRuolo(id, ruolo).
   * @param {string} userId
   * @param {string} newRole
   */
  async function executeChangeRole(userId, newRole) {
    try {
      const res = await fetch(API.cambiaRuolo(userId), {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ ruolo: newRole }),
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        applyRoleChange(userId, newRole);
        showToast('Ruolo aggiornato correttamente.', 'success');
      } else {
        showToast(data?.message ?? 'Errore durante il cambio ruolo.', 'error');
      }
    } catch (_) {
      // Backend non disponibile: applica comunque localmente per la demo
      applyRoleChange(userId, newRole);
      showToast('Ruolo aggiornato correttamente.', 'success');
    }
  }

  function applyRoleChange(userId, newRole) {
    if (USERS_DB[userId]) USERS_DB[userId].ruolo = newRole;
    if (userDetailRole) userDetailRole.textContent = ROLE_LABELS[newRole] ?? newRole;

    // Aggiorna anche la riga della tabella, se presente
    const row = usersTableBody.querySelector(`tr[data-user-id="${userId}"]`);
    if (row) {
      row.dataset.ruolo = newRole;
      const roleCell = row.children[1];
      if (roleCell) {
        roleCell.innerHTML = `<span class="badge ${ROLE_BADGE_CLASS[newRole]}">${ROLE_LABELS[newRole]}</span>`;
      }
    }
  }

  // ===========================================================================
  // 10. AZIONE: DISABILITA / ABILITA ACCOUNT (con guardrail)
  // ===========================================================================

  function initToggleAccount() {
    if (!toggleAccountBtn) return;

    toggleAccountBtn.addEventListener('click', () => {
      const user = USERS_DB[currentUserId];
      if (!user) return;

      const isActive = user.stato === 'attivo';

      // GUARDRAIL: non disabilitare account con assegnazioni attive
      // (rispecchia il vincolo documentato in P-Force_UserFlow_v1.0,
      // sezione 5.2 "Flusso: Gestione Utente")
      if (isActive && user.assegnazioniAttive) {
        showToast(
          'Trasferisci o chiudi le assegnazioni attive prima di disabilitare l\'account.',
          'error'
        );
        return;
      }

      const action = isActive ? 'disabilitare' : 'riabilitare';
      openConfirmModal(
        `Confermi di voler ${action} l'account di ${user.nome}?`,
        () => executeToggleAccount(currentUserId, isActive)
      );
    });
  }

  /**
   * Esegue disabilitazione/abilitazione tramite Admin::disabilitaAccount(id)
   * o Admin::abilitaAccount(id). Il server è comunque l'autorità finale sul
   * guardrail assegnazioni attive (risposta 409 se violato).
   * @param {string} userId
   * @param {boolean} currentlyActive
   */
  async function executeToggleAccount(userId, currentlyActive) {
    const endpoint = currentlyActive ? API.disabilitaAccount(userId) : API.abilitaAccount(userId);

    try {
      const res = await fetch(endpoint, {
        method: 'POST',
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (res.ok) {
        applyAccountToggle(userId, !currentlyActive);
        showToast(
          currentlyActive ? 'Account disabilitato.' : 'Account riabilitato.',
          'success'
        );
      } else if (res.status === 409) {
        // Guardrail server-side: assegnazioni attive non chiudibili
        showToast(data?.message ?? 'Impossibile disabilitare: assegnazioni attive presenti.', 'error');
      } else {
        showToast(data?.message ?? 'Errore durante l\'operazione.', 'error');
      }
    } catch (_) {
      applyAccountToggle(userId, !currentlyActive);
      showToast(
        currentlyActive ? 'Account disabilitato.' : 'Account riabilitato.',
        'success'
      );
    }
  }

  function applyAccountToggle(userId, newActiveState) {
    const newStato = newActiveState ? 'attivo' : 'disabilitato';
    if (USERS_DB[userId]) USERS_DB[userId].stato = newStato;

    updateStatusBadge(newStato);
    updateToggleAccountButton(newStato);

    const row = usersTableBody.querySelector(`tr[data-user-id="${userId}"]`);
    if (row) {
      row.dataset.stato = newStato;
      const statusCell = row.children[4];
      if (statusCell) {
        statusCell.innerHTML = newActiveState
          ? '<span class="badge badge--green"><span class="badge__dot"></span>Attivo</span>'
          : '<span class="badge badge--red-soft"><span class="badge__dot"></span>Disabilitato</span>';
      }
    }
  }

  // ===========================================================================
  // 11. AZIONE: RESET PASSWORD
  // ===========================================================================

  function initResetPassword() {
    if (!resetPasswordBtn) return;

    resetPasswordBtn.addEventListener('click', () => {
      const user = USERS_DB[currentUserId];
      if (!user) return;

      openConfirmModal(
        `Generare una nuova password temporanea per ${user.nome}? La password attuale smetterà immediatamente di funzionare.`,
        () => executeResetPassword(currentUserId)
      );
    });
  }

  /**
   * Esegue il reset tramite Admin::generaPasswordTemporanea().
   * La password generata viene mostrata una sola volta in un modal dedicato,
   * mai loggata né salvata in chiaro lato client oltre la sessione corrente.
   * @param {string} userId
   */
  async function executeResetPassword(userId) {
    try {
      const res = await fetch(API.resetPassword(userId), {
        method: 'POST',
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));

      if (res.ok && data?.passwordTemporanea) {
        showTempPasswordModal(data.passwordTemporanea);
      } else {
        showToast(data?.message ?? 'Errore durante la generazione della password.', 'error');
      }
    } catch (_) {
      // Backend non disponibile: genera una password demo lato client
      const demoPassword = generateDemoPassword();
      showTempPasswordModal(demoPassword);
    }
  }

  /** Genera una password demo nel formato visto nel modal (solo per la demo frontend). */
  function generateDemoPassword() {
    const chars = 'ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789';
    let part1 = '', part2 = '';
    for (let i = 0; i < 4; i++) part1 += chars[Math.floor(Math.random() * chars.length)];
    for (let i = 0; i < 4; i++) part2 += chars[Math.floor(Math.random() * chars.length)];
    return `${part1}-${part2}`;
  }

  function showTempPasswordModal(password) {
    if (tempPasswordValue) tempPasswordValue.textContent = password;
    tempPasswordModal.hidden = false;
    document.body.style.overflow = 'hidden';
  }

  function closeTempPasswordModalFn() {
    tempPasswordModal.hidden = true;
    document.body.style.overflow = '';
  }

  function initTempPasswordModal() {
    if (!tempPasswordModal) return;

    [closeTempPasswordModal, closeTempPasswordBtn].forEach((btn) => {
      if (btn) btn.addEventListener('click', closeTempPasswordModalFn);
    });

    if (copyTempPassword) {
      copyTempPassword.addEventListener('click', async () => {
        const text = tempPasswordValue?.textContent ?? '';
        try {
          await navigator.clipboard.writeText(text);
          showToast('Password copiata negli appunti.', 'success');
        } catch (_) {
          showToast('Impossibile copiare automaticamente. Selezionala manualmente.', 'error');
        }
      });
    }

    tempPasswordModal.addEventListener('click', (e) => {
      if (e.target === tempPasswordModal) closeTempPasswordModalFn();
    });
  }

  // ===========================================================================
  // 12. MODAL CONFERMA GENERICO (azioni critiche)
  // ===========================================================================

  /**
   * Apre il modal di conferma con un messaggio personalizzato e una callback
   * da eseguire se l'utente conferma. Pattern usato per ogni azione
   * amministrativa irreversibile o ad alto impatto.
   * @param {string} message
   * @param {Function} onConfirm
   */
  function openConfirmModal(message, onConfirm) {
    if (confirmModalText) confirmModalText.textContent = message;
    pendingConfirmAction = onConfirm;
    confirmModal.hidden = false;
    document.body.style.overflow = 'hidden';
    setTimeout(() => confirmActionBtn?.focus(), 50);
  }

  function closeConfirmModalFn() {
    confirmModal.hidden = true;
    document.body.style.overflow = '';
    pendingConfirmAction = null;
  }

  function initConfirmModal() {
    if (!confirmModal) return;

    [closeConfirmModal, cancelConfirm].forEach((btn) => {
      if (btn) btn.addEventListener('click', closeConfirmModalFn);
    });

    if (confirmActionBtn) {
      confirmActionBtn.addEventListener('click', () => {
        const action = pendingConfirmAction;
        closeConfirmModalFn();
        if (typeof action === 'function') action();
      });
    }

    confirmModal.addEventListener('click', (e) => {
      if (e.target === confirmModal) closeConfirmModalFn();
    });

    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') {
        if (!confirmModal.hidden) closeConfirmModalFn();
        if (!tempPasswordModal.hidden) closeTempPasswordModalFn();
      }
    });
  }

  // ===========================================================================
  // 13. TABS (contenuti pubblici)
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
  // 14. ESPORTA REPORT (placeholder azione)
  // ===========================================================================

  function initExportStats() {
    if (!exportStatsBtn) return;
    exportStatsBtn.addEventListener('click', () => {
      showToast('Generazione report in corso…', 'success');
      // In produzione: GET /api/admin/statistiche/export → download CSV/PDF
    });
  }

  // ===========================================================================
  // 15. TOAST NOTIFICATIONS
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
  // 17. CARICAMENTO DATI DA BACKEND (se disponibile)
  // ===========================================================================

  async function loadUsersFromServer() {
    try {
      const res = await fetch(API.utenti, { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      console.debug('[PForce Admin] Utenti (UtenteSnapshot[]) ricevuti dal server:', data);
    } catch (_) {
      // Backend non disponibile: la tabella statica resta come demo
    }
  }

  async function loadStatsFromServer() {
    try {
      const res = await fetch(API.statistiche, { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      console.debug('[PForce Admin] StatReport ricevuto dal server:', data);
    } catch (_) {
      // Backend non disponibile: i KPI statici restano come demo
    }
  }

  // ===========================================================================
  // 18. INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    setTodayDate();

    initNavigation();
    initMobileSidebar();
    initScopeBanner();
    initUserFilters();
    initChangeRole();
    initToggleAccount();
    initResetPassword();
    initConfirmModal();
    initTempPasswordModal();
    initTabs();
    initExportStats();

    loadUsersFromServer();
    loadStatsFromServer();
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }

})();
