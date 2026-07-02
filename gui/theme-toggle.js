/**
 * =============================================================================
 * P-FORCE  |  theme-toggle.js
 *
 * Modulo "Dark Mode" — gestisce i cambi di tema successivi al caricamento
 * iniziale della pagina (lo stato INIZIALE è già impostato in modo
 * sincrono e anti-FOUC da theme-init.js, che va incluso separatamente
 * PRIMA dei fogli di stile — vedi quel file per i dettagli).
 *
 * ─── RUOLO ARCHITETTURALE (View layer) ───────────────────────────────────────
 *   Puro stato di presentazione client-side: la preferenza di tema non è
 *   un dato di dominio P-Force (non esiste una colonna `tema_preferito`
 *   in `utenti` né alcun Model/Controller coinvolto). È analogo alle
 *   preferenze di "ricordami" già gestite localmente in login.js — non
 *   richiede persistenza server-side né round-trip di rete.
 *
 * ─── PERSISTENZA: localStorage, non sessionStorage ───────────────────────────
 *   Requisito esplicito "persistenza al riavvio": localStorage sopravvive
 *   alla chiusura del browser/dispositivo (a differenza di sessionStorage,
 *   già usato altrove nel progetto per stato di sessione effimero come il
 *   cronometro di workout-timer.js, che intenzionalmente NON deve
 *   sopravvivere oltre la tab corrente). La preferenza di tema è invece
 *   per definizione un'impostazione persistente dell'utente su quel
 *   browser, quindi localStorage è la scelta corretta.
 *
 * ─── SUPPORTO MULTI-TOGGLE ────────────────────────────────────────────────────
 *   Una pagina può avere più di un controllo toggle (es. uno nella sidebar
 *   desktop e uno nel drawer mobile): questo modulo li individua tutti
 *   tramite la classe .theme-toggle e li mantiene sincronizzati fra loro
 *   e con lo stato corrente, anche quando il tema cambia da un'altra tab
 *   del browser (vedi listener su 'storage' nella sezione 5).
 *
 * Pattern: IIFE, ES2020, nessuna dipendenza esterna.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForceThemeToggle() {

  // ===========================================================================
  // 1. COSTANTI
  // ===========================================================================

  /** Stessa chiave usata da theme-init.js — deve restare identica fra i due file. */
  const STORAGE_KEY = 'pforce-theme';

  const THEMES = { DARK: 'dark', LIGHT: 'light' };

  // ===========================================================================
  // 2. LETTURA / SCRITTURA STATO
  // ===========================================================================

  /** @returns {'dark'|'light'} Il tema attualmente applicato al documento. */
  function getTemaCorrente() {
    const attr = document.documentElement.getAttribute('data-theme');
    return attr === THEMES.LIGHT ? THEMES.LIGHT : THEMES.DARK;
  }

  /**
   * Applica un tema al documento e lo persiste in localStorage.
   * @param {'dark'|'light'} tema
   */
  function applicaTema(tema) {
    document.documentElement.setAttribute('data-theme', tema);
    try {
      localStorage.setItem(STORAGE_KEY, tema);
    } catch (_) {
      // localStorage non disponibile: il tema resta comunque applicato
      // per la sessione corrente, semplicemente non sopravvivrà a un
      // riavvio del browser. Degradazione silenziosa, non bloccante.
    }
    aggiornaTuttiIToggle(tema);
    aggiornaMetaThemeColor(tema);
  }

  /** Inverte il tema corrente (dark/light) — azione del click sul toggle. */
  function inverteTema() {
    const nuovoTema = getTemaCorrente() === THEMES.DARK ? THEMES.LIGHT : THEMES.DARK;
    applicaTema(nuovoTema);
  }

  // ===========================================================================
  // 3. SINCRONIZZAZIONE UI (eventuali più toggle nella stessa pagina)
  // ===========================================================================

  /** Aggiorna lo stato aria-checked di tutti i controlli .theme-toggle presenti. */
  function aggiornaTuttiIToggle(tema) {
    document.querySelectorAll('.theme-toggle').forEach((toggle) => {
      toggle.setAttribute('aria-checked', String(tema === THEMES.LIGHT));
      toggle.setAttribute(
        'aria-label',
        tema === THEMES.LIGHT ? 'Passa al tema scuro' : 'Passa al tema chiaro'
      );
    });
  }

  /**
   * Allinea <meta name="theme-color"> al tema attivo, se presente in pagina:
   * controlla il colore della barra di stato/cornice del browser su mobile
   * (Android Chrome, iOS Safari in PWA), per coerenza visiva totale anche
   * fuori dal viewport della pagina stessa.
   */
  function aggiornaMetaThemeColor(tema) {
    const meta = document.querySelector('meta[name="theme-color"]');
    if (!meta) return;
    meta.setAttribute('content', tema === THEMES.LIGHT ? '#ffffff' : '#0d0d0f');
  }

  // ===========================================================================
  // 4. BINDING EVENTI
  // ===========================================================================

  /** Collega il click (e Invio/Spazio per accessibilità da tastiera) di ogni .theme-toggle presente. */
  function bindToggle() {
    document.querySelectorAll('.theme-toggle').forEach((toggle) => {
      toggle.addEventListener('click', inverteTema);

      // I bottoni nativi gestiscono già Invio/Spazio; questo handler serve
      // solo se il markup usa un elemento non-bottone con role="switch"
      // (vedi nota in theme-toggle-snippet.html sulle due varianti di markup).
      toggle.addEventListener('keydown', (ev) => {
        if (toggle.tagName === 'BUTTON') return; // già gestito nativamente
        if (ev.key === 'Enter' || ev.key === ' ') {
          ev.preventDefault();
          inverteTema();
        }
      });
    });
  }

  // ===========================================================================
  // 5. SINCRONIZZAZIONE CROSS-TAB E CON IL SISTEMA OPERATIVO
  // ===========================================================================

  /**
   * Se l'utente cambia tema in un'altra tab di P-Force aperta sullo stesso
   * browser, questo listener propaga il cambiamento anche alla tab corrente
   * — evita lo stato "due tab, due temi diversi" che sarebbe confusionario.
   */
  function bindSincronizzazioneCrossTab() {
    window.addEventListener('storage', (ev) => {
      if (ev.key !== STORAGE_KEY || !ev.newValue) return;
      if (ev.newValue === THEMES.DARK || ev.newValue === THEMES.LIGHT) {
        document.documentElement.setAttribute('data-theme', ev.newValue);
        aggiornaTuttiIToggle(ev.newValue);
        aggiornaMetaThemeColor(ev.newValue);
      }
    });
  }

  /**
   * Se l'utente non ha MAI scelto esplicitamente un tema in P-Force (nessuna
   * chiave salvata in localStorage), il tema segue dinamicamente il sistema
   * operativo anche DOPO il caricamento iniziale — ad es. se l'utente attiva
   * la "modalità notte" del proprio OS mentre la pagina è già aperta. Questo
   * comportamento si interrompe automaticamente alla prima scelta esplicita
   * dell'utente (applicaTema() scrive sempre in localStorage), perché da
   * quel momento la preferenza esplicita ha sempre la precedenza.
   */
  function bindSincronizzazioneSistemaOperativo() {
    if (!window.matchMedia) return;
    const mql = window.matchMedia('(prefers-color-scheme: light)');

    const handler = (ev) => {
      let preferenzaEsplicitaPresente = false;
      try {
        preferenzaEsplicitaPresente = localStorage.getItem(STORAGE_KEY) !== null;
      } catch (_) {
        // localStorage inaccessibile: trattalo come "nessuna preferenza
        // esplicita salvabile", quindi continua a seguire il sistema.
      }
      if (preferenzaEsplicitaPresente) return; // l'utente ha scelto: non sovrascrivere

      const tema = ev.matches ? THEMES.LIGHT : THEMES.DARK;
      document.documentElement.setAttribute('data-theme', tema);
      aggiornaTuttiIToggle(tema);
      aggiornaMetaThemeColor(tema);
    };

    // Supporto al vecchio addListener per browser meno recenti, con
    // fallback silenzioso se nessuna delle due API è disponibile.
    if (mql.addEventListener) mql.addEventListener('change', handler);
    else if (mql.addListener) mql.addListener(handler);
  }

  // ===========================================================================
  // 6. INIZIALIZZAZIONE
  // ===========================================================================

  function init() {
    // Rimuove la classe che disabilita le transizioni (impostata via markup
    // statico in HTML, vedi snippet di integrazione) un istante dopo il
    // primo paint: da qui in avanti i cambi di tema sono animati, ma lo
    // stato INIZIALE applicato da theme-init.js non lo è mai stato.
    requestAnimationFrame(() => {
      document.documentElement.classList.remove('theme-transitions-disabled');
    });

    aggiornaTuttiIToggle(getTemaCorrente());
    aggiornaMetaThemeColor(getTemaCorrente());
    bindToggle();
    bindSincronizzazioneCrossTab();
    bindSincronizzazioneSistemaOperativo();
  }

  document.addEventListener('DOMContentLoaded', init);

  // API pubblica minima — utile se un altro modulo (es. un pannello
  // "Impostazioni" più ricco in futuro) vuole leggere o impostare il tema
  // programmaticamente senza passare dal click su un elemento .theme-toggle.
  window.PForceTheme = {
    get: getTemaCorrente,
    set: applicaTema,
    toggle: inverteTema,
  };

})();
