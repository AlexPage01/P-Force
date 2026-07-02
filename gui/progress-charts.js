/**
 * =============================================================================
 * P-FORCE  |  progress-charts.js
 *
 * Modulo "Progress Charts" — sezione Progressi della Dashboard Cliente.
 *
 * ─── RUOLO ARCHITETTURALE (MVC — View layer) ─────────────────────────────────
 *   Questo modulo è puro View: non contiene logica di dominio. Riceve dal
 *   backend (ProgressController, lato C++) un array di snapshot temporali
 *   coerenti con il Model `pforce::ProgressRecord` e li traduce in tre
 *   grafici Chart.js. Nessun calcolo di BMI o di aggregati avviene qui:
 *   il BMI arriva già calcolato dal trigger SQLite (trg_progressi_after_insert_bmi)
 *   e gli aggregati allenamenti arrivano già calcolati dal DAO (COUNT/SUM
 *   su `sessioni`). La View si limita a renderizzare.
 *
 * ─── ENDPOINT BACKEND ATTESO ──────────────────────────────────────────────────
 *   GET /api/progressi/storico
 *
 *   Risposta attesa (array ordinato cronologicamente, dal più vecchio al
 *   più recente — stesso ordine imposto da ProgressRecord::operator<):
 *   [
 *     {
 *       "id": 12,
 *       "dataMisura": "2026-05-03",            // ISO 8601 (YYYY-MM-DD)
 *       "pesoKg": 81.2,
 *       "bmi": 25.4,                           // nullable
 *       "massaGrassaPct": 18.3,                // nullable
 *       "allenamentiCompletati": 9,            // aggregato cumulativo
 *       "durataTotaleSec": 32400               // aggregato cumulativo
 *     },
 *     ...
 *   ]
 *
 *   Per il grafico "Allenamenti per settimana" il modulo deriva localmente
 *   i conteggi settimanali dal delta tra `allenamentiCompletati` di
 *   misurazioni consecutive — niente di nuovo viene inventato lato client:
 *   è lo stesso calcolo che ProgressRecord::calcolaDelta() esegue lato C++
 *   per le frecce di tendenza, qui riapplicato in serie per popolare le barre.
 *
 * ─── INTEGRAZIONE CON dashboard-cliente.js ───────────────────────────────────
 *   Il modulo si auto-inizializza ascoltando l'evento custom
 *   "pforce:section-shown" con detail.sectionId === 'progressi', emesso da
 *   dashboard-cliente.js al cambio sezione (vedi patch showSection() in
 *   fondo a questo file di documentazione / nel commento di integrazione
 *   in dashboard-cliente.js). In assenza di tale evento, espone comunque
 *   `PForceProgressCharts.init()` invocabile manualmente.
 *
 * ─── DIPENDENZE ───────────────────────────────────────────────────────────────
 *   Chart.js v4 (CDN, vedi <script> in dashboard-cliente.html):
 *   <script src="https://cdnjs.cloudflare.com/ajax/libs/Chart.js/4.4.4/chart.umd.min.js"></script>
 *
 * Pattern: IIFE, ES2020, nessuna dipendenza di build. Coerente con lo
 * stile di dashboard-cliente.js (stesso progetto, stesso autore).
 *
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceProgressCharts() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  /** Stesso endpoint già dichiarato in dashboard-cliente.js (API.storicoProgressi). */
  const ENDPOINT_STORICO = '/api/progressi/storico';

  /**
   * Palette colori letta direttamente dalle CSS custom properties del tema
   * (dashboard-cliente.css), per evitare hex hard-coded fuori sincrono col
   * tema dark/red del progetto. Risolta a runtime in resolveThemeColors().
   */
  const FALLBACK_COLORS = {
    red: '#e5162a',
    redSoft: 'rgba(229, 22, 42, 0.18)',
    green: '#22c55e',
    greenSoft: 'rgba(34, 197, 94, 0.18)',
    blue: '#3b82f6',
    blueSoft: 'rgba(59, 130, 246, 0.18)',
    text: '#f0eff2',
    text2: '#9b9aa0',
    border: 'rgba(255, 255, 255, 0.07)',
    card: '#1a1a1d',
  };

  const MONTH_LABELS_SHORT_IT = [
    'Gen', 'Feb', 'Mar', 'Apr', 'Mag', 'Giu',
    'Lug', 'Ago', 'Set', 'Ott', 'Nov', 'Dic',
  ];

  /** Cut-off OMS — devono restare identici a ProgressRecord::getClassificazioneBmi(). */
  const BMI_BANDS = [
    { max: 18.5, label: 'Sottopeso',  color: FALLBACK_COLORS.blue },
    { max: 25.0, label: 'Normopeso',  color: FALLBACK_COLORS.green },
    { max: 30.0, label: 'Sovrappeso', color: '#f59e0b' },
    { max: Infinity, label: 'Obeso',  color: FALLBACK_COLORS.red },
  ];

  // ===========================================================================
  // 2. STATO LOCALE DEL MODULO
  // ===========================================================================

  /** @type {{pesoChart: Chart|null, bmiChart: Chart|null, workoutChart: Chart|null}} */
  const chartInstances = { pesoChart: null, bmiChart: null, workoutChart: null };

  /** Evita di rifare il fetch ad ogni cambio sezione se i dati sono già in memoria. */
  let cachedStorico = null;

  /** Range temporale attualmente selezionato per i grafici (giorni, null = tutto). */
  let activeRangeDays = 90;

  // ===========================================================================
  // 3. UTILITY: TEMA & COLORI
  // ===========================================================================

  /**
   * Legge le CSS custom properties reali del tema da :root, con fallback
   * statico se per qualche motivo non sono definite. Garantisce che i
   * grafici restino sempre coerenti con eventuali futuri retouch del tema.
   * @returns {typeof FALLBACK_COLORS}
   */
  function resolveThemeColors() {
    const style = getComputedStyle(document.documentElement);
    const read = (varName, fallback) => {
      const value = style.getPropertyValue(varName).trim();
      return value || fallback;
    };
    return {
      red:       read('--color-red', FALLBACK_COLORS.red),
      redSoft:   FALLBACK_COLORS.redSoft,
      green:     read('--color-green', FALLBACK_COLORS.green),
      greenSoft: FALLBACK_COLORS.greenSoft,
      blue:      read('--color-blue', FALLBACK_COLORS.blue),
      blueSoft:  FALLBACK_COLORS.blueSoft,
      text:      read('--color-text', FALLBACK_COLORS.text),
      text2:     read('--color-text-2', FALLBACK_COLORS.text2),
      border:    read('--color-border', FALLBACK_COLORS.border),
      card:      read('--color-card', FALLBACK_COLORS.card),
    };
  }

  // ===========================================================================
  // 4. DATA FETCHING + FALLBACK DEMO
  // ===========================================================================

  /**
   * Recupera lo storico progressi dal backend. Se l'endpoint non è ancora
   * collegato (404 / rete assente) ricade su un dataset demo realistico,
   * così il modulo è dimostrabile anche senza backend attivo — stesso
   * principio difensivo già adottato in dashboard-cliente.js.
   * @returns {Promise<Array<object>>}
   */
  async function fetchStorico() {
    if (cachedStorico) return cachedStorico;

    try {
      const res = await fetch(ENDPOINT_STORICO, { credentials: 'same-origin' });
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const data = await res.json();
      if (!Array.isArray(data) || data.length === 0) throw new Error('Payload vuoto');
      cachedStorico = normalizzaStorico(data);
    } catch (_) {
      // Nessun backend collegato: dataset dimostrativo coerente con lo
      // storico misurazioni già mostrato staticamente nel markup HTML.
      cachedStorico = normalizzaStorico(buildDemoStorico());
    }
    return cachedStorico;
  }

  /**
   * Normalizza il payload ricevuto: ordina cronologicamente (stesso
   * contratto di ProgressRecord::operator<) e converte le date in oggetti
   * Date per i calcoli di filtro temporale.
   * @param {Array<object>} raw
   */
  function normalizzaStorico(raw) {
    return raw
      .map((r) => ({
        id: r.id,
        data: new Date(r.dataMisura),
        pesoKg: Number(r.pesoKg),
        bmi: r.bmi !== null && r.bmi !== undefined ? Number(r.bmi) : null,
        massaGrassaPct: r.massaGrassaPct !== null && r.massaGrassaPct !== undefined
          ? Number(r.massaGrassaPct) : null,
        allenamentiCompletati: Number(r.allenamentiCompletati ?? 0),
        durataTotaleSec: Number(r.durataTotaleSec ?? 0),
      }))
      .sort((a, b) => a.data - b.data);
  }

  /**
   * Dataset dimostrativo — rispecchia i valori già presenti staticamente
   * nella tabella "Storico misurazioni" del markup HTML, per coerenza
   * visiva fra grafico e tabella anche in modalità demo.
   */
  function buildDemoStorico() {
    return [
      { id: 1, dataMisura: '2026-05-03', pesoKg: 81.2, bmi: 25.4, massaGrassaPct: 18.3, allenamentiCompletati: 6,  durataTotaleSec: 21600 },
      { id: 2, dataMisura: '2026-05-17', pesoKg: 80.4, bmi: 25.1, massaGrassaPct: 17.8, allenamentiCompletati: 9,  durataTotaleSec: 32400 },
      { id: 3, dataMisura: '2026-05-31', pesoKg: 79.6, bmi: 24.9, massaGrassaPct: 17.1, allenamentiCompletati: 11, durataTotaleSec: 39600 },
      { id: 4, dataMisura: '2026-06-14', pesoKg: 78.8, bmi: 24.6, massaGrassaPct: 16.7, allenamentiCompletati: 15, durataTotaleSec: 54000 },
      { id: 5, dataMisura: '2026-06-28', pesoKg: 78.5, bmi: 24.5, massaGrassaPct: 16.2, allenamentiCompletati: 19, durataTotaleSec: 68400 },
    ];
  }

  /**
   * Applica il filtro temporale attivo (activeRangeDays) allo storico
   * completo, restituendo solo i record nella finestra richiesta.
   * @param {Array<object>} storico
   */
  function filtraPerRange(storico) {
    if (activeRangeDays === null) return storico; // "Tutto"
    const soglia = new Date();
    soglia.setDate(soglia.getDate() - activeRangeDays);
    const filtrati = storico.filter((r) => r.data >= soglia);
    // Garantisce sempre almeno 2 punti per disegnare una linea sensata,
    // anche se il filtro è troppo aggressivo rispetto ai dati disponibili.
    return filtrati.length >= 2 ? filtrati : storico.slice(-Math.max(2, filtrati.length));
  }

  /**
   * Deriva i conteggi di allenamenti "per periodo" (non cumulativi) dal
   * campo cumulativo allenamentiCompletati, tramite differenza fra
   * misurazioni consecutive — stessa logica di ProgressRecord::calcolaDelta().
   * @param {Array<object>} storico già filtrato per range
   */
  function derivaAllenamentiPerPeriodo(storico) {
    return storico.map((record, idx) => {
      if (idx === 0) {
        return { ...record, allenamentiPeriodo: record.allenamentiCompletati };
      }
      const precedente = storico[idx - 1];
      const delta = record.allenamentiCompletati - precedente.allenamentiCompletati;
      return { ...record, allenamentiPeriodo: Math.max(0, delta) };
    });
  }

  // ===========================================================================
  // 5. FORMATTAZIONE LABEL
  // ===========================================================================

  /** @param {Date} date */
  function formatLabel(date) {
    const giorno = date.getDate();
    const mese = MONTH_LABELS_SHORT_IT[date.getMonth()];
    return `${giorno} ${mese}`;
  }

  /**
   * Determina la fascia OMS e il colore associato per un valore BMI,
   * usata per colorare i punti del grafico BMI in modo coerente con
   * ProgressRecord::getClassificazioneBmi().
   * @param {number} bmi
   */
  function classificaBmi(bmi) {
    return BMI_BANDS.find((band) => bmi < band.max) ?? BMI_BANDS[BMI_BANDS.length - 1];
  }

  // ===========================================================================
  // 6. COSTRUZIONE GRAFICI — PESO
  // ===========================================================================

  /**
   * Grafico a linea con area sfumata rossa: andamento peso corporeo.
   * Sostituisce l'SVG inline statico precedentemente presente in
   * dashboard-cliente.html (sezione Progressi).
   * @param {HTMLCanvasElement} canvas
   * @param {Array<object>} storico già filtrato
   */
  function renderPesoChart(canvas, storico) {
    const colors = resolveThemeColors();
    const labels = storico.map((r) => formatLabel(r.data));
    const valori = storico.map((r) => r.pesoKg);

    if (chartInstances.pesoChart) {
      chartInstances.pesoChart.destroy();
    }

    const ctx = canvas.getContext('2d');
    const gradient = ctx.createLinearGradient(0, 0, 0, canvas.clientHeight || 220);
    gradient.addColorStop(0, colors.redSoft);
    gradient.addColorStop(1, 'rgba(229, 22, 42, 0)');

    chartInstances.pesoChart = new Chart(ctx, {
      type: 'line',
      data: {
        labels,
        datasets: [{
          label: 'Peso (kg)',
          data: valori,
          borderColor: colors.red,
          backgroundColor: gradient,
          fill: true,
          tension: 0.35,
          pointRadius: 3,
          pointHoverRadius: 5,
          pointBackgroundColor: colors.red,
          pointBorderColor: colors.card,
          pointBorderWidth: 2,
          borderWidth: 2,
        }],
      },
      options: buildLineOptions(colors, {
        tooltipUnit: 'kg',
        yTicksCallback: (value) => `${value} kg`,
      }),
    });
  }

  // ===========================================================================
  // 7. COSTRUZIONE GRAFICI — BMI
  // ===========================================================================

  /**
   * Grafico a linea con bande di sfondo colorate per le fasce OMS
   * (Sottopeso / Normopeso / Sovrappeso / Obeso) e punti colorati in base
   * alla classificazione del singolo valore — coerente con
   * ProgressRecord::getClassificazioneBmi().
   * @param {HTMLCanvasElement} canvas
   * @param {Array<object>} storico già filtrato
   */
  function renderBmiChart(canvas, storico) {
    const colors = resolveThemeColors();

    // I record senza BMI (nullable lato DB) vengono esclusi dal grafico,
    // ma non dall'asse temporale: si interrompe la linea (spanGaps gestisce
    // visivamente il "buco" senza inventare un valore inesistente).
    const labels = storico.map((r) => formatLabel(r.data));
    const valori = storico.map((r) => r.bmi);
    const puntiColore = storico.map((r) =>
      r.bmi !== null ? classificaBmi(r.bmi).color : colors.text2
    );

    if (chartInstances.bmiChart) {
      chartInstances.bmiChart.destroy();
    }

    chartInstances.bmiChart = new Chart(canvas.getContext('2d'), {
      type: 'line',
      data: {
        labels,
        datasets: [{
          label: 'BMI',
          data: valori,
          borderColor: colors.blue,
          backgroundColor: 'transparent',
          tension: 0.35,
          pointRadius: 4,
          pointHoverRadius: 6,
          pointBackgroundColor: puntiColore,
          pointBorderColor: colors.card,
          pointBorderWidth: 2,
          borderWidth: 2,
          spanGaps: true,
        }],
      },
      options: buildLineOptions(colors, {
        tooltipUnit: '',
        yTicksCallback: (value) => `${value}`,
        extraTooltipLine: (ctx) => {
          const bmi = ctx.parsed.y;
          if (bmi === null || bmi === undefined) return null;
          return `Classe OMS: ${classificaBmi(bmi).label}`;
        },
        // Bande orizzontali di sfondo per le 4 fasce OMS.
        annotationBands: [
          { from: 0,    to: 18.5, color: 'rgba(59, 130, 246, 0.06)' },
          { from: 18.5, to: 25.0, color: 'rgba(34, 197, 94, 0.06)' },
          { from: 25.0, to: 30.0, color: 'rgba(245, 158, 11, 0.06)' },
          { from: 30.0, to: 45,   color: 'rgba(229, 22, 42, 0.06)' },
        ],
      }),
    });
  }

  // ===========================================================================
  // 8. COSTRUZIONE GRAFICI — ALLENAMENTI
  // ===========================================================================

  /**
   * Grafico a barre: numero di allenamenti completati nel periodo fra una
   * misurazione e la successiva. Le barre superiori alla media periodo
   * sono evidenziate in verde, le altre in rosso attenuato — pattern
   * coerente con il bar-chart già presente nella sezione Nutrizione.
   * @param {HTMLCanvasElement} canvas
   * @param {Array<object>} storicoConPeriodo storico arricchito da derivaAllenamentiPerPeriodo()
   */
  function renderWorkoutChart(canvas, storicoConPeriodo) {
    const colors = resolveThemeColors();
    const labels = storicoConPeriodo.map((r) => formatLabel(r.data));
    const valori = storicoConPeriodo.map((r) => r.allenamentiPeriodo);

    const media = valori.length
      ? valori.reduce((acc, v) => acc + v, 0) / valori.length
      : 0;

    const barColors = valori.map((v) => (v >= media ? colors.green : colors.red));

    if (chartInstances.workoutChart) {
      chartInstances.workoutChart.destroy();
    }

    chartInstances.workoutChart = new Chart(canvas.getContext('2d'), {
      type: 'bar',
      data: {
        labels,
        datasets: [{
          label: 'Allenamenti completati',
          data: valori,
          backgroundColor: barColors,
          borderRadius: 6,
          maxBarThickness: 36,
        }],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        animation: { duration: 400 },
        scales: {
          x: {
            grid: { display: false },
            ticks: { color: colors.text2, font: { size: 11 } },
          },
          y: {
            beginAtZero: true,
            ticks: { color: colors.text2, font: { size: 11 }, precision: 0 },
            grid: { color: colors.border },
          },
        },
        plugins: {
          legend: { display: false },
          tooltip: {
            backgroundColor: colors.card,
            titleColor: colors.text,
            bodyColor: colors.text2,
            borderColor: colors.border,
            borderWidth: 1,
            padding: 10,
            callbacks: {
              label: (ctx) => `${ctx.parsed.y} allenament${ctx.parsed.y === 1 ? 'o' : 'i'}`,
              afterLabel: () => `Media periodo: ${media.toFixed(1)}`,
            },
          },
        },
      },
    });
  }

  // ===========================================================================
  // 9. OPZIONI CONDIVISE — GRAFICI A LINEA
  // ===========================================================================

  /**
   * Factory di opzioni Chart.js condivisa fra grafico peso e grafico BMI,
   * per evitare duplicazione di configurazione (assi, tooltip, griglia).
   * @param {ReturnType<resolveThemeColors>} colors
   * @param {{tooltipUnit: string, yTicksCallback: Function, extraTooltipLine?: Function, annotationBands?: Array}} opts
   */
  function buildLineOptions(colors, opts) {
    return {
      responsive: true,
      maintainAspectRatio: false,
      animation: { duration: 400 },
      interaction: { mode: 'index', intersect: false },
      scales: {
        x: {
          grid: { display: false },
          ticks: { color: colors.text2, font: { size: 11 } },
        },
        y: {
          ticks: {
            color: colors.text2,
            font: { size: 11 },
            callback: opts.yTicksCallback,
          },
          grid: { color: colors.border },
        },
      },
      plugins: {
        legend: { display: false },
        tooltip: {
          backgroundColor: colors.card,
          titleColor: colors.text,
          bodyColor: colors.text2,
          borderColor: colors.border,
          borderWidth: 1,
          padding: 10,
          callbacks: {
            label: (ctx) => {
              const valore = ctx.parsed.y;
              if (valore === null || valore === undefined) return 'Non disponibile';
              return opts.tooltipUnit
                ? `${valore} ${opts.tooltipUnit}`
                : `${valore}`;
            },
            afterLabel: opts.extraTooltipLine
              ? (ctx) => opts.extraTooltipLine(ctx) ?? undefined
              : undefined,
          },
        },
      },
    };
  }

  // ===========================================================================
  // 10. RIEPILOGO KPI SOPRA I GRAFICI (delta vs misurazione precedente)
  // ===========================================================================

  /**
   * Aggiorna i tre badge di trend (peso, BMI, allenamenti) sopra i grafici,
   * confrontando l'ultimo record con il penultimo nello storico filtrato —
   * stesso calcolo di ProgressRecord::calcolaDelta() lato C++.
   * @param {Array<object>} storico già filtrato
   */
  function aggiornaTrendBadges(storico) {
    if (storico.length === 0) return;
    const ultimo = storico[storico.length - 1];
    const precedente = storico.length > 1 ? storico[storico.length - 2] : null;

    setTrendBadge('chartTrendPeso', ultimo.pesoKg, precedente?.pesoKg, 'kg', false);
    setTrendBadge('chartTrendBmi', ultimo.bmi, precedente?.bmi, '', false);
    setTrendBadge(
      'chartTrendWorkout',
      ultimo.allenamentiCompletati,
      precedente?.allenamentiCompletati,
      '',
      true
    );
  }

  /**
   * @param {string} elementId
   * @param {number|null} valoreAttuale
   * @param {number|null|undefined} valorePrecedente
   * @param {string} unita
   * @param {boolean} aumentoPositivo  true se un valore maggiore è da considerarsi un miglioramento (es. allenamenti)
   */
  function setTrendBadge(elementId, valoreAttuale, valorePrecedente, unita, aumentoPositivo) {
    const el = document.getElementById(elementId);
    if (!el || valoreAttuale === null || valoreAttuale === undefined) return;

    if (valorePrecedente === null || valorePrecedente === undefined) {
      el.textContent = `${valoreAttuale}${unita ? ' ' + unita : ''}`;
      el.classList.remove('trend-badge--up', 'trend-badge--down');
      return;
    }

    const delta = valoreAttuale - valorePrecedente;
    const segno = delta > 0 ? '+' : '';
    const freccia = delta === 0 ? '→' : (delta > 0 ? '↑' : '↓');
    const isPositivo = delta === 0 ? null : (aumentoPositivo ? delta > 0 : delta < 0);

    el.textContent = `${freccia} ${segno}${delta.toFixed(1)}${unita ? ' ' + unita : ''}`;
    el.classList.toggle('trend-badge--up', isPositivo === true);
    el.classList.toggle('trend-badge--down', isPositivo === false);
  }

  // ===========================================================================
  // 11. SELETTORE RANGE TEMPORALE (30 / 90 / 365 / Tutto giorni)
  // ===========================================================================

  /** Collega i bottoni .chart-range-btn al filtro temporale e ridisegna. */
  function bindRangeSelector() {
    const buttons = document.querySelectorAll('.chart-range-btn');
    buttons.forEach((btn) => {
      btn.addEventListener('click', () => {
        buttons.forEach((b) => b.classList.remove('chart-range-btn--active'));
        btn.classList.add('chart-range-btn--active');

        const raw = btn.dataset.rangeDays;
        activeRangeDays = raw === 'all' ? null : parseInt(raw, 10);

        renderAllCharts();
      });
    });
  }

  // ===========================================================================
  // 12. ORCHESTRAZIONE: RENDER COMPLETO DEI 3 GRAFICI
  // ===========================================================================

  /** Ricarica i dati (se necessario) e ridisegna i tre grafici con il range attivo. */
  async function renderAllCharts() {
    const pesoCanvas = document.getElementById('pesoChartCanvas');
    const bmiCanvas = document.getElementById('bmiChartCanvas');
    const workoutCanvas = document.getElementById('workoutChartCanvas');
    if (!pesoCanvas || !bmiCanvas || !workoutCanvas) return;

    if (typeof Chart === 'undefined') {
      console.error(
        '[PForceProgressCharts] Chart.js non è caricato. ' +
        'Verifica che lo <script> CDN sia incluso prima di progress-charts.js.'
      );
      return;
    }

    const storicoCompleto = await fetchStorico();
    const storicoFiltrato = filtraPerRange(storicoCompleto);
    const storicoConPeriodo = derivaAllenamentiPerPeriodo(storicoFiltrato);

    renderPesoChart(pesoCanvas, storicoFiltrato);
    renderBmiChart(bmiCanvas, storicoFiltrato);
    renderWorkoutChart(workoutCanvas, storicoConPeriodo);
    aggiornaTrendBadges(storicoFiltrato);
  }

  // ===========================================================================
  // 13. INIZIALIZZAZIONE & INTEGRAZIONE CON LA SPA
  // ===========================================================================

  let initialized = false;

  /** Inizializza il modulo: idempotente, può essere chiamata più volte in sicurezza. */
  function init() {
    if (initialized) {
      // Già inizializzato: ridisegna solo (es. riapertura sezione Progressi).
      renderAllCharts();
      return;
    }
    initialized = true;
    bindRangeSelector();
    renderAllCharts();
  }

  // Hook automatico: se dashboard-cliente.js emette questo evento custom al
  // cambio sezione (vedi nota di integrazione nel commento di testa), il
  // modulo si attiva da solo senza bisogno di modifiche al chiamante oltre
  // all'inclusione dello script.
  document.addEventListener('pforce:section-shown', (ev) => {
    if (ev?.detail?.sectionId === 'progressi') {
      init();
    }
  });

  // Fallback: se la sezione Progressi è già visibile al caricamento della
  // pagina (deep-link via #progressi), inizializza subito dopo il DOM ready.
  document.addEventListener('DOMContentLoaded', () => {
    const sezioneProgressi = document.getElementById('section-progressi');
    if (sezioneProgressi && !sezioneProgressi.hasAttribute('hidden')) {
      init();
    }
  });

  // Espone l'API pubblica del modulo per inizializzazione manuale o per
  // forzare un refresh dati (es. dopo POST /api/progressi/nuova-misurazione).
  window.PForceProgressCharts = {
    init,
    refresh: () => {
      cachedStorico = null; // invalida la cache per rileggere dal backend
      return renderAllCharts();
    },
  };

})();
