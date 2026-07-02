/**
 * =============================================================================
 * P-FORCE  |  theme-init.js
 *
 * Script "anti-FOUC" (Flash Of Unstyled Content) per il sistema Dark Mode.
 *
 * ─── PERCHÉ QUESTO FILE È SEPARATO DA theme-toggle.js ────────────────────────
 *   Deve essere eseguito SINCRONO e PRIMA del primo paint della pagina,
 *   altrimenti l'utente vede per una frazione di secondo il tema di default
 *   (dark) anche se aveva scelto "light" — un lampo bianco/nero fastidioso
 *   e poco professionale. Per questo:
 *     • va incluso in <head>, PRIMA di qualunque <link rel="stylesheet">
 *       che dipenda dalle CSS custom properties del tema;
 *     • NON ha l'attributo `defer` né `type="module"` (entrambi
 *       posticiperebbero l'esecuzione oltre il parsing dell'head);
 *     • è intenzionalmente minuscolo e senza dipendenze, per non
 *       rallentare il parsing critico della pagina.
 *
 *   theme-toggle.js (il modulo "vero", con UI, listener, persistenza
 *   sui cambi successivi) può invece essere caricato `defer` come tutti
 *   gli altri script del progetto: il suo compito è gestire i CAMBI di
 *   tema dopo che la pagina è già visibile, non lo stato INIZIALE.
 *
 * ─── MECCANISMO ───────────────────────────────────────────────────────────────
 *   Imposta l'attributo `data-theme="dark"|"light"` su <html> (non su
 *   <body>: <html> è disponibile prima nel parsing ed è lo standard de
 *   facto per questo pattern). Il file pforce-theme.css (vedi modulo
 *   companion) definisce due blocchi di custom properties selezionati da
 *   `:root` (dark, default, nessun attributo richiesto — compatibilità
 *   con le pagine esistenti che non hanno ancora data-theme) e da
 *   `:root[data-theme="light"]`.
 *
 * ─── ORDINE DI RISOLUZIONE DELLA PREFERENZA ──────────────────────────────────
 *   1. localStorage (preferenza esplicita salvata da un click sul toggle)
 *   2. prefers-color-scheme del sistema operativo (se l'utente non ha
 *      mai espresso una preferenza esplicita in P-Force)
 *   3. dark (fallback finale — coerente con l'identità "fitness premium
 *      dark mode" del prodotto)
 *
 * POSIZIONE NEL PROGETTO: da includere via script tag (NON defer) in cima
 * a ciascun head di login.html, register.html, dashboard-*.html.
 *
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */
(function () {
  'use strict';

  var STORAGE_KEY = 'pforce-theme';

  try {
    var saved = localStorage.getItem(STORAGE_KEY);
    var theme;

    if (saved === 'dark' || saved === 'light') {
      // Preferenza esplicita salvata dall'utente: ha sempre la precedenza.
      theme = saved;
    } else {
      // Nessuna preferenza esplicita ancora salvata: rispetta il sistema
      // operativo dell'utente, con fallback dark se l'API non è supportata.
      var prefersLight = window.matchMedia &&
        window.matchMedia('(prefers-color-scheme: light)').matches;
      theme = prefersLight ? 'light' : 'dark';
    }

    document.documentElement.setAttribute('data-theme', theme);
  } catch (_) {
    // localStorage non disponibile (es. modalita privata molto restrittiva,
    // policy aziendale): si ricade silenziosamente sul tema dark di default,
    // gia' garantito dai valori :root senza attributo in pforce-theme.css.
    document.documentElement.setAttribute('data-theme', 'dark');
  }
})();
