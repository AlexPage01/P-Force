/**
 * =============================================================================
 * P-FORCE  |  exercise-search.js
 *
 * Modulo "Ricerca Esercizi" — libreria filtrata della tabella `esercizi`,
 * pensato per essere usato dal Trainer in fase di composizione di un
 * Workout (tab "Scheda completa" / editor programma) ma riusabile ovunque
 * serva sfogliare la libreria esercizi (es. anche dal Cliente in sola
 * lettura, per consultare istruzioni/video di un esercizio assegnato).
 *
 * ─── RUOLO ARCHITETTURALE (MVC — View layer) ─────────────────────────────────
 *   Puro View: nessun calcolo di dominio. Filtra e renderizza oggetti
 *   coerenti con il Model `pforce::Exercise` (vedi models/Exercise.h):
 *   ogni card rappresenta un record `esercizi` arricchito con i muscoli
 *   coinvolti (tabella ponte `esercizio_muscoli`, già JOINata dal DAO).
 *
 * ─── ENDPOINT BACKEND ATTESO ──────────────────────────────────────────────────
 *   GET /api/esercizi/ricerca?categoria=&livello=&muscolo=&q=&pubblico=true
 *
 *   Risposta attesa (array, struttura 1:1 con Exercise + MuscleEntry[]):
 *   [
 *     {
 *       "id": 14,
 *       "nome": "Squat con bilanciere",
 *       "descrizione": "Esercizio multiarticolare per il treno inferiore...",
 *       "livelloDifficolta": "INTERMEDIO",     // PRINCIPIANTE | INTERMEDIO | AVANZATO
 *       "categoria": "Forza",                  // denormalizzato (JOIN categorie_esercizi)
 *       "durataStimataSec": 45,
 *       "calorieStimate": 0.45,
 *       "videoUrl": null,
 *       "muscoli": [
 *         { "idMuscolo": 6, "nomeMuscolo": "Quadricipiti", "tipo": "PRIMARIO" },
 *         { "idMuscolo": 8, "nomeMuscolo": "Glutei",       "tipo": "SECONDARIO" }
 *       ]
 *     },
 *     ...
 *   ]
 *
 *   Le liste valori dei tre filtri (categoria, livello, gruppo muscolare)
 *   sono note a priori e cablate in questo modulo: provengono dalle tabelle
 *   lookup `categorie_esercizi` e `muscoli` (vedi pforce_seed.sql) e
 *   dall'enum `LivelloDifficolta` (Exercise.h) — non cambiano a runtime,
 *   quindi non serve un endpoint dedicato per popolarle. Se in futuro le
 *   categorie/muscoli diventassero gestibili da Admin (CRUD dinamico),
 *   sarà sufficiente sostituire buildFilterOptions() con un fetch a
 *   GET /api/categorie-esercizi e GET /api/muscoli.
 *
 * ─── STRATEGIA DI FILTRAGGIO ──────────────────────────────────────────────────
 *   Per reattività massima e per restare coerenti col pattern "fallback
 *   dati statici" già usato nel resto del progetto, il modulo carica
 *   l'intera libreria esercizi UNA volta (o il dataset demo se il backend
 *   non risponde) e applica i filtri interamente lato client. È una scelta
 *   ragionevole per una libreria esercizi (qualche centinaio di righe al
 *   più), in linea con la natura di "catalogo" del dato.
 *
 * Pattern: IIFE, ES2020, nessuna dipendenza esterna.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceExerciseSearch() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  const ENDPOINT_RICERCA = '/api/esercizi/ricerca';

  /** Debounce per la ricerca testuale, per non rifiltrare ad ogni keypress. */
  const SEARCH_DEBOUNCE_MS = 220;

  /**
   * Categorie esercizio — da tabella lookup `categorie_esercizi`
   * (pforce_seed.sql). Ordine identico al seed.
   */
  const CATEGORIE = [
    'Forza', 'Cardio', 'HIIT', 'Mobilità / Stretching',
    'Calisthenics', 'Funzionale', 'Isometria',
  ];

  /**
   * Livelli di difficoltà — da enum class LivelloDifficolta (Exercise.h).
   * Il `value` corrisponde esattamente al nome dell'enum lato C++/JSON;
   * `label` è la stringa restituita da Exercise::livelloToString().
   */
  const LIVELLI = [
    { value: 'PRINCIPIANTE', label: 'Principiante' },
    { value: 'INTERMEDIO',   label: 'Intermedio'   },
    { value: 'AVANZATO',     label: 'Avanzato'     },
  ];

  /**
   * Gruppi muscolari — da tabella lookup `muscoli` (pforce_seed.sql).
   * Ordine identico al seed.
   */
  const MUSCOLI = [
    'Pettorali', 'Dorsali', 'Spalle', 'Bicipiti', 'Tricipiti',
    'Quadricipiti', 'Femorali', 'Glutei', 'Polpacci', 'Addominali',
    'Lombari', 'Avambracci', 'Trapezio', 'Deltoide Anteriore', 'Deltoide Posteriore',
  ];

  /** Mappa livello → classe badge colore, coerente con lo stile del progetto. */
  const LIVELLO_BADGE_CLASS = {
    PRINCIPIANTE: 'badge--green',
    INTERMEDIO:   'badge--amber',
    AVANZATO:     'badge--red-soft',
  };

  // ===========================================================================
  // 2. STATO LOCALE
  // ===========================================================================

  /** @type {Array<object>|null} Catalogo completo, caricato una sola volta. */
  let catalogoCompleto = null;

  /** Filtri correntemente attivi. */
  const filtriAttivi = {
    categoria: '',   // '' = tutte
    livello: '',     // '' = tutti
    muscolo: '',     // '' = tutti
    query: '',       // ricerca testuale libera sul nome
  };

  let searchDebounceTimer = null;

  /** Riferimenti DOM, risolti in init(). */
  const dom = {};

  // ===========================================================================
  // 3. DATA FETCHING + FALLBACK DEMO
  // ===========================================================================

  /**
   * Carica il catalogo esercizi dal backend una sola volta. Se l'endpoint
   * non risponde, ricade su un piccolo dataset demo realistico — stesso
   * pattern difensivo già adottato in tutti gli altri moduli del progetto.
   * @returns {Promise<Array<object>>}
   */
  async function fetchCatalogo() {
    if (catalogoCompleto) return catalogoCompleto;

    try {
      const res = await fetch(ENDPOINT_RICERCA, { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      if (!Array.isArray(data) || data.length === 0) throw new Error('Payload vuoto');
      catalogoCompleto = data;
    } catch (_) {
      catalogoCompleto = buildDemoCatalogo();
    }
    return catalogoCompleto;
  }

  /**
   * Dataset dimostrativo — copre tutte e 7 le categorie, i 3 livelli e
   * una selezione rappresentativa di gruppi muscolari, così la demo dei
   * filtri è significativa anche senza backend collegato.
   */
  function buildDemoCatalogo() {
    return [
      {
        id: 1, nome: 'Squat con bilanciere',
        descrizione: 'Esercizio multiarticolare fondamentale per il treno inferiore.',
        livelloDifficolta: 'INTERMEDIO', categoria: 'Forza',
        durataStimataSec: 45, calorieStimate: 0.45, videoUrl: null,
        muscoli: [
          { idMuscolo: 6, nomeMuscolo: 'Quadricipiti', tipo: 'PRIMARIO' },
          { idMuscolo: 8, nomeMuscolo: 'Glutei', tipo: 'SECONDARIO' },
          { idMuscolo: 11, nomeMuscolo: 'Lombari', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 2, nome: 'Stacco da terra rumeno',
        descrizione: 'Variante a gamba quasi tesa, focus su catena posteriore.',
        livelloDifficolta: 'AVANZATO', categoria: 'Forza',
        durataStimataSec: 50, calorieStimate: 0.5, videoUrl: null,
        muscoli: [
          { idMuscolo: 7, nomeMuscolo: 'Femorali', tipo: 'PRIMARIO' },
          { idMuscolo: 8, nomeMuscolo: 'Glutei', tipo: 'PRIMARIO' },
        ],
      },
      {
        id: 3, nome: 'Push-up',
        descrizione: 'Flessione classica a corpo libero per il petto.',
        livelloDifficolta: 'PRINCIPIANTE', categoria: 'Calisthenics',
        durataStimataSec: 30, calorieStimate: 0.3, videoUrl: null,
        muscoli: [
          { idMuscolo: 1, nomeMuscolo: 'Pettorali', tipo: 'PRIMARIO' },
          { idMuscolo: 5, nomeMuscolo: 'Tricipiti', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 4, nome: 'Trazioni alla sbarra',
        descrizione: 'Esercizio a corpo libero per la schiena, presa prona.',
        livelloDifficolta: 'AVANZATO', categoria: 'Calisthenics',
        durataStimataSec: 35, calorieStimate: 0.4, videoUrl: null,
        muscoli: [
          { idMuscolo: 2, nomeMuscolo: 'Dorsali', tipo: 'PRIMARIO' },
          { idMuscolo: 4, nomeMuscolo: 'Bicipiti', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 5, nome: 'Burpees',
        descrizione: 'Esercizio total body ad alta intensità.',
        livelloDifficolta: 'INTERMEDIO', categoria: 'HIIT',
        durataStimataSec: 25, calorieStimate: 0.6, videoUrl: null,
        muscoli: [
          { idMuscolo: 1, nomeMuscolo: 'Pettorali', tipo: 'SECONDARIO' },
          { idMuscolo: 6, nomeMuscolo: 'Quadricipiti', tipo: 'PRIMARIO' },
        ],
      },
      {
        id: 6, nome: 'Corsa su tapis roulant',
        descrizione: 'Cardio continuo a intensità moderata.',
        livelloDifficolta: 'PRINCIPIANTE', categoria: 'Cardio',
        durataStimataSec: 1200, calorieStimate: 9.5, videoUrl: null,
        muscoli: [
          { idMuscolo: 6, nomeMuscolo: 'Quadricipiti', tipo: 'PRIMARIO' },
          { idMuscolo: 9, nomeMuscolo: 'Polpacci', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 7, nome: 'Plank',
        descrizione: 'Tenuta isometrica per il core.',
        livelloDifficolta: 'PRINCIPIANTE', categoria: 'Isometria',
        durataStimataSec: 60, calorieStimate: 0.2, videoUrl: null,
        muscoli: [
          { idMuscolo: 10, nomeMuscolo: 'Addominali', tipo: 'PRIMARIO' },
          { idMuscolo: 11, nomeMuscolo: 'Lombari', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 8, nome: 'Mobilità anca — squat profondo',
        descrizione: 'Sequenza di mobilità per migliorare il range articolare dell\'anca.',
        livelloDifficolta: 'PRINCIPIANTE', categoria: 'Mobilità / Stretching',
        durataStimataSec: 90, calorieStimate: 0.1, videoUrl: null,
        muscoli: [
          { idMuscolo: 8, nomeMuscolo: 'Glutei', tipo: 'SECONDARIO' },
          { idMuscolo: 7, nomeMuscolo: 'Femorali', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 9, nome: 'Kettlebell swing',
        descrizione: 'Movimento balistico per anca e catena posteriore.',
        livelloDifficolta: 'INTERMEDIO', categoria: 'Funzionale',
        durataStimataSec: 40, calorieStimate: 0.55, videoUrl: null,
        muscoli: [
          { idMuscolo: 8, nomeMuscolo: 'Glutei', tipo: 'PRIMARIO' },
          { idMuscolo: 11, nomeMuscolo: 'Lombari', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 10, nome: 'Military press',
        descrizione: 'Spinta sopra la testa per le spalle, in piedi.',
        livelloDifficolta: 'INTERMEDIO', categoria: 'Forza',
        durataStimataSec: 40, calorieStimate: 0.35, videoUrl: null,
        muscoli: [
          { idMuscolo: 3, nomeMuscolo: 'Spalle', tipo: 'PRIMARIO' },
          { idMuscolo: 5, nomeMuscolo: 'Tricipiti', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 11, nome: 'Curl bicipiti manubri',
        descrizione: 'Esercizio di isolamento per il bicipite brachiale.',
        livelloDifficolta: 'PRINCIPIANTE', categoria: 'Forza',
        durataStimataSec: 30, calorieStimate: 0.2, videoUrl: null,
        muscoli: [
          { idMuscolo: 4, nomeMuscolo: 'Bicipiti', tipo: 'PRIMARIO' },
          { idMuscolo: 12, nomeMuscolo: 'Avambracci', tipo: 'SECONDARIO' },
        ],
      },
      {
        id: 12, nome: 'Calf raise in piedi',
        descrizione: 'Isolamento per i polpacci, esecuzione monopodalica o bipodalica.',
        livelloDifficolta: 'PRINCIPIANTE', categoria: 'Forza',
        durataStimataSec: 25, calorieStimate: 0.15, videoUrl: null,
        muscoli: [
          { idMuscolo: 9, nomeMuscolo: 'Polpacci', tipo: 'PRIMARIO' },
        ],
      },
    ];
  }

  // ===========================================================================
  // 4. COSTRUZIONE DEI FILTRI (popolamento dropdown/chips)
  // ===========================================================================

  /** Popola i tre <select> dei filtri con le opzioni note (categoria/livello/muscolo). */
  function buildFilterOptions() {
    if (dom.filterCategoria) {
      dom.filterCategoria.innerHTML =
        '<option value="">Tutte le categorie</option>' +
        CATEGORIE.map((c) => `<option value="${escapeHtml(c)}">${escapeHtml(c)}</option>`).join('');
    }

    if (dom.filterLivello) {
      dom.filterLivello.innerHTML =
        '<option value="">Tutti i livelli</option>' +
        LIVELLI.map((l) => `<option value="${l.value}">${escapeHtml(l.label)}</option>`).join('');
    }

    if (dom.filterMuscolo) {
      dom.filterMuscolo.innerHTML =
        '<option value="">Tutti i gruppi muscolari</option>' +
        MUSCOLI.map((m) => `<option value="${escapeHtml(m)}">${escapeHtml(m)}</option>`).join('');
    }
  }

  // ===========================================================================
  // 5. LOGICA DI FILTRAGGIO
  // ===========================================================================

  /**
   * Applica i filtri correnti (categoria, livello, muscolo, query testuale)
   * al catalogo completo. Tutti i filtri sono in AND fra loro; il filtro
   * muscolo verifica la presenza in QUALSIASI ruolo (primario o secondario),
   * perché dal punto di vista del Trainer "interessa il quadricipite" a
   * prescindere da quanto sia coinvolto in primo o secondo piano.
   * @param {Array<object>} catalogo
   * @returns {Array<object>}
   */
  function applicaFiltri(catalogo) {
    const query = filtriAttivi.query.trim().toLowerCase();

    return catalogo.filter((es) => {
      if (filtriAttivi.categoria && es.categoria !== filtriAttivi.categoria) return false;
      if (filtriAttivi.livello && es.livelloDifficolta !== filtriAttivi.livello) return false;

      if (filtriAttivi.muscolo) {
        const coinvolge = (es.muscoli || []).some((m) => m.nomeMuscolo === filtriAttivi.muscolo);
        if (!coinvolge) return false;
      }

      if (query && !es.nome.toLowerCase().includes(query)) return false;

      return true;
    });
  }

  // ===========================================================================
  // 6. RENDERING
  // ===========================================================================

  /** Esegue il ciclo completo: filtra il catalogo e ridisegna la grid + contatore. */
  function renderRisultati() {
    if (!catalogoCompleto) return;
    const risultati = applicaFiltri(catalogoCompleto);

    renderContatore(risultati.length, catalogoCompleto.length);
    renderGrid(risultati);
    renderActiveFilterChips();
  }

  /** Aggiorna il testo "N di M esercizi" sopra la griglia risultati. */
  function renderContatore(nVisibili, nTotali) {
    if (!dom.resultsCount) return;
    dom.resultsCount.textContent = nVisibili === nTotali
      ? `${nTotali} esercizi`
      : `${nVisibili} di ${nTotali} esercizi`;
  }

  /** Renderizza la griglia di card esercizio, o lo stato vuoto se nessun match. */
  function renderGrid(risultati) {
    if (!dom.resultsGrid) return;

    if (risultati.length === 0) {
      dom.resultsGrid.innerHTML = '';
      dom.emptyState?.removeAttribute('hidden');
      return;
    }
    dom.emptyState?.setAttribute('hidden', '');

    dom.resultsGrid.innerHTML = risultati.map(buildExerciseCardHtml).join('');
  }

  /**
   * Costruisce il markup di una singola card esercizio.
   * @param {object} es
   */
  function buildExerciseCardHtml(es) {
    const livelloInfo = LIVELLI.find((l) => l.value === es.livelloDifficolta);
    const livelloLabel = livelloInfo ? livelloInfo.label : es.livelloDifficolta;
    const badgeClass = LIVELLO_BADGE_CLASS[es.livelloDifficolta] || 'badge--gray';

    const muscoliPrimari = (es.muscoli || []).filter((m) => m.tipo === 'PRIMARIO');
    const muscoliSecondari = (es.muscoli || []).filter((m) => m.tipo === 'SECONDARIO');

    const chipsPrimari = muscoliPrimari
      .map((m) => `<span class="muscle-chip muscle-chip--primario">${escapeHtml(m.nomeMuscolo)}</span>`)
      .join('');
    const chipsSecondari = muscoliSecondari
      .map((m) => `<span class="muscle-chip muscle-chip--secondario">${escapeHtml(m.nomeMuscolo)}</span>`)
      .join('');

    const durataLabel = formatDurata(es.durataStimataSec);

    return `
      <article class="exercise-card" data-exercise-id="${es.id}" tabindex="0" role="button"
               aria-label="Dettagli esercizio ${escapeHtml(es.nome)}">
        <div class="exercise-card__header">
          <h3 class="exercise-card__name">${escapeHtml(es.nome)}</h3>
          <span class="badge ${badgeClass}">${escapeHtml(livelloLabel)}</span>
        </div>
        <p class="exercise-card__desc">${escapeHtml(es.descrizione || '')}</p>
        <div class="exercise-card__meta">
          <span class="exercise-card__meta-item">
            <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="12" cy="12" r="10"/><polyline points="12 6 12 12 16 14"/></svg>
            ${durataLabel}
          </span>
          <span class="exercise-card__meta-item">
            <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M6 4v16M18 4v16M3 8h3M18 8h3M3 16h3M18 16h3"/></svg>
            ${escapeHtml(es.categoria)}
          </span>
        </div>
        <div class="exercise-card__muscles">
          ${chipsPrimari}${chipsSecondari}
        </div>
      </article>
    `;
  }

  /** Formatta la durata stimata (secondi) in modo leggibile: "45s" o "20 min". */
  function formatDurata(sec) {
    if (!sec || sec <= 0) return '—';
    if (sec < 90) return `${sec}s`;
    return `${Math.round(sec / 60)} min`;
  }

  /**
   * Renderizza le "chip" dei filtri attivi sopra la griglia, ciascuna con
   * una × per rimuovere singolarmente quel filtro — UX più rapida del
   * dover riaprire ogni singolo <select>.
   */
  function renderActiveFilterChips() {
    if (!dom.activeFiltersWrap) return;

    const chips = [];
    if (filtriAttivi.categoria) {
      chips.push({ key: 'categoria', label: filtriAttivi.categoria });
    }
    if (filtriAttivi.livello) {
      const info = LIVELLI.find((l) => l.value === filtriAttivi.livello);
      chips.push({ key: 'livello', label: info ? info.label : filtriAttivi.livello });
    }
    if (filtriAttivi.muscolo) {
      chips.push({ key: 'muscolo', label: filtriAttivi.muscolo });
    }

    if (chips.length === 0) {
      dom.activeFiltersWrap.innerHTML = '';
      dom.activeFiltersWrap.setAttribute('hidden', '');
      return;
    }
    dom.activeFiltersWrap.removeAttribute('hidden');

    dom.activeFiltersWrap.innerHTML = chips.map((chip) => `
      <button class="filter-chip" type="button" data-remove-filter="${chip.key}">
        ${escapeHtml(chip.label)}
        <svg width="11" height="11" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" aria-hidden="true"><line x1="18" y1="6" x2="6" y2="18"/><line x1="6" y1="6" x2="18" y2="18"/></svg>
      </button>
    `).join('') + `
      <button class="filter-chip filter-chip--clear-all" type="button" id="clearAllFiltersBtn">
        Cancella tutti i filtri
      </button>
    `;
  }

  /** Escape minimale per evitare injection HTML da dati esterni (nome/descrizione esercizio). */
  function escapeHtml(str) {
    const div = document.createElement('div');
    div.textContent = str ?? '';
    return div.innerHTML;
  }

  // ===========================================================================
  // 7. BINDING EVENTI
  // ===========================================================================

  function bindEvents() {
    dom.filterCategoria?.addEventListener('change', () => {
      filtriAttivi.categoria = dom.filterCategoria.value;
      renderRisultati();
    });

    dom.filterLivello?.addEventListener('change', () => {
      filtriAttivi.livello = dom.filterLivello.value;
      renderRisultati();
    });

    dom.filterMuscolo?.addEventListener('change', () => {
      filtriAttivi.muscolo = dom.filterMuscolo.value;
      renderRisultati();
    });

    dom.searchInput?.addEventListener('input', () => {
      clearTimeout(searchDebounceTimer);
      searchDebounceTimer = window.setTimeout(() => {
        filtriAttivi.query = dom.searchInput.value;
        renderRisultati();
      }, SEARCH_DEBOUNCE_MS);
    });

    dom.resetFiltersBtn?.addEventListener('click', resetTuttiIFiltri);

    // Rimozione filtro singolo o "cancella tutti" tramite le chip generate
    // dinamicamente in renderActiveFilterChips() — delega di evento perché
    // i bottoni vengono ricreati ad ogni render.
    dom.activeFiltersWrap?.addEventListener('click', (ev) => {
      const clearAllBtn = ev.target.closest('#clearAllFiltersBtn');
      if (clearAllBtn) {
        resetTuttiIFiltri();
        return;
      }
      const chipBtn = ev.target.closest('[data-remove-filter]');
      if (!chipBtn) return;
      const key = chipBtn.dataset.removeFilter;
      filtriAttivi[key] = '';
      syncFilterControlsToState();
      renderRisultati();
    });

    // Apertura "dettaglio esercizio" (placeholder): emette un evento custom
    // così la pagina ospitante può decidere cosa fare (apertura modale,
    // aggiunta diretta al programma in costruzione dal Trainer, ecc.)
    // senza che questo modulo debba conoscere quel contesto.
    dom.resultsGrid?.addEventListener('click', (ev) => {
      const card = ev.target.closest('.exercise-card');
      if (!card) return;
      dispatchExerciseSelected(card.dataset.exerciseId);
    });
    dom.resultsGrid?.addEventListener('keydown', (ev) => {
      if (ev.key !== 'Enter' && ev.key !== ' ') return;
      const card = ev.target.closest('.exercise-card');
      if (!card) return;
      ev.preventDefault();
      dispatchExerciseSelected(card.dataset.exerciseId);
    });
  }

  /** Notifica all'esterno la selezione di un esercizio, senza presumere il contesto d'uso. */
  function dispatchExerciseSelected(idEsercizio) {
    const es = catalogoCompleto?.find((e) => String(e.id) === String(idEsercizio));
    if (!es) return;
    document.dispatchEvent(new CustomEvent('pforce:exercise-selected', { detail: es }));
  }

  /** Azzera tutti i filtri attivi (select, input testo) e ridisegna. */
  function resetTuttiIFiltri() {
    filtriAttivi.categoria = '';
    filtriAttivi.livello = '';
    filtriAttivi.muscolo = '';
    filtriAttivi.query = '';
    syncFilterControlsToState();
    renderRisultati();
  }

  /** Riallinea i controlli DOM (select/input) allo stato `filtriAttivi`, es. dopo rimozione via chip. */
  function syncFilterControlsToState() {
    if (dom.filterCategoria) dom.filterCategoria.value = filtriAttivi.categoria;
    if (dom.filterLivello) dom.filterLivello.value = filtriAttivi.livello;
    if (dom.filterMuscolo) dom.filterMuscolo.value = filtriAttivi.muscolo;
    if (dom.searchInput) dom.searchInput.value = filtriAttivi.query;
  }

  // ===========================================================================
  // 8. INIZIALIZZAZIONE
  // ===========================================================================

  let initialized = false;

  function resolveDom() {
    dom.root              = document.getElementById('exerciseSearchModule');
    dom.searchInput        = document.getElementById('exerciseSearchInput');
    dom.filterCategoria    = document.getElementById('exerciseFilterCategoria');
    dom.filterLivello      = document.getElementById('exerciseFilterLivello');
    dom.filterMuscolo      = document.getElementById('exerciseFilterMuscolo');
    dom.resetFiltersBtn    = document.getElementById('exerciseResetFiltersBtn');
    dom.activeFiltersWrap  = document.getElementById('exerciseActiveFilters');
    dom.resultsCount        = document.getElementById('exerciseResultsCount');
    dom.resultsGrid         = document.getElementById('exerciseResultsGrid');
    dom.emptyState          = document.getElementById('exerciseEmptyState');
  }

  async function init() {
    if (initialized) return;
    initialized = true;

    resolveDom();
    if (!dom.root) return; // modulo non presente in questa pagina: no-op sicuro

    buildFilterOptions();
    bindEvents();

    dom.resultsGrid?.setAttribute('aria-busy', 'true');
    await fetchCatalogo();
    dom.resultsGrid?.removeAttribute('aria-busy');

    renderRisultati();
  }

  document.addEventListener('DOMContentLoaded', init);

  // API pubblica: permette ad altri moduli di forzare init (lazy loading
  // dietro tab, stesso pattern di progress-charts.js) o di applicare un
  // filtro programmaticamente (es. "Trainer clicca su 'Forza' da un'altra
  // pagina" → preseleziona quella categoria all'apertura del modulo).
  window.PForceExerciseSearch = {
    init,
    refresh: () => {
      catalogoCompleto = null;
      return fetchCatalogo().then(renderRisultati);
    },
    setFilter: (key, value) => {
      if (!(key in filtriAttivi)) return;
      filtriAttivi[key] = value;
      syncFilterControlsToState();
      renderRisultati();
    },
  };

})();
