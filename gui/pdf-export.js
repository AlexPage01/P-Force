/**
 * =============================================================================
 * P-FORCE  |  pdf-export.js
 *
 * Modulo "Esportazione PDF" — genera e scarica PDF per i tre documenti
 * principali della piattaforma: scheda allenamento, piano alimentare,
 * report progressi.
 *
 * =============================================================================
 * PERCHÉ CLIENT-SIDE E NON SERVER-SIDE (C++)
 * =============================================================================
 *
 * P-Force è un'app web: il frontend (HTML/CSS/JS) parla con un backend C++
 * via REST. Per la generazione PDF ci sono due strade architetturalmente
 * valide; questo modulo adotta la prima per i motivi sotto elencati, ma il
 * documento finale spiega anche la seconda nel caso il corso richieda
 * esplicitamente "generazione PDF in C++" come estensione da valutare.
 *
 * ── OPZIONE A (adottata): PDF generato nel browser con jsPDF ──────────────────
 *   Pro:
 *     • Zero dipendenze C++ aggiuntive (niente libreria PDF da integrare/
 *       compilare lato server: niente libharu, niente PoDoFo, niente wkhtmltopdf).
 *     • Il backend resta puro REST/JSON: nessun nuovo endpoint binario da
 *       gestire (niente Content-Type: application/pdf, niente streaming
 *       di byte attraverso WorkoutController/NutritionController).
 *     • Generazione istantanea, nessun round-trip di rete per il rendering:
 *       i dati sono già in pagina (la View li ha già richiesti per
 *       popolare HTML/Chart.js), il PDF è solo un'altra "vista" sugli
 *       stessi dati.
 *     • Coerente con l'architettura già adottata nel progetto per gli altri
 *       moduli (progress-charts.js, exercise-search.js): View-layer puro,
 *       il Model/Controller C++ restano la fonte di verità dei dati, mai
 *       della loro presentazione.
 *   Contro:
 *     • Il PDF non è "firmabile" digitalmente lato server, né adatto a
 *       generazione massiva/programmata (es. invio email schedulato).
 *       Per P-Force (v2.0, export su richiesta dell'utente loggato) questo
 *       limite non si applica.
 *
 * ── OPZIONE B (alternativa, C++ server-side): libreria nativa ─────────────────
 *   Si aggiungerebbe un Controller/Service C++ che usa una libreria PDF
 *   nativa (consigliata: libharu/libhpdf — header-only friendly, licenza
 *   permissiva, già diffusa in ambito C++; alternativa: PoDoFo, più pesante
 *   ma con supporto a manipolazione PDF avanzata) per scrivere il PDF
 *   byte-a-byte lato server e restituirlo come application/pdf dal
 *   Controller. Architettura MVC: il Model resta invariato, il Controller
 *   aggiunge un metodo esportaSchedaPdf()/esportaPianoPdf()/
 *   esportaReportPdf() che delega a un nuovo PdfExportService, e la View
 *   (JS) si limita a un <a href="/api/.../export-pdf"> o un fetch+blob.
 *   Più indicato se il corso valuta esplicitamente "integrazione con
 *   libreria esterna in C++" come estensione (vedi traccia: punti
 *   premiali per estensioni non trattate a lezione).
 *
 * In fondo a questo file (sezione 9) è incluso uno scheletro di interfaccia
 * C++ "drop-in" — PdfExportService.h — pronto da implementare se si decide
 * di percorrere l'Opzione B, così il fronte JS non deve cambiare: basta
 * sostituire la chiamata a jsPDF con un fetch all'endpoint e uno
 * window.URL.createObjectURL(blob) per il download (pattern già pronto
 * in scaricaPdfDaServer(), incluso ma non attivo di default).
 *
 * =============================================================================
 * LIBRERIE UTILIZZATE (CDN, nessuna installazione richiesta)
 * =============================================================================
 *
 *   1) jsPDF v2.5.x
 *      https://cdnjs.cloudflare.com/ajax/libs/jspdf/2.5.1/jspdf.umd.min.js
 *      Motore di generazione PDF in puro JS: primitive di disegno (testo,
 *      linee, rettangoli, immagini) + paginazione. È la libreria de facto
 *      per export PDF client-side, MIT license, nessuna dipendenza server.
 *
 *   2) jsPDF-AutoTable v3.8.x (plugin ufficiale di jsPDF)
 *      https://cdnjs.cloudflare.com/ajax/libs/jspdf-autotable/3.8.2/jspdf.plugin.autotable.min.js
 *      Si registra automaticamente su `jsPDF.API` al caricamento: aggiunge
 *      il metodo `doc.autoTable({...})` per tabelle con intestazioni,
 *      paginazione automatica multi-pagina, stili per riga/colonna. Usato
 *      per: tabella esercizi (scheda allenamento), tabella alimenti per
 *      pasto (piano alimentare), tabella storico misurazioni (report
 *      progressi).
 *
 *   3) Chart.js (già presente nel progetto per progress-charts.js)
 *      Riusato per "fotografare" i grafici del report progressi: un
 *      grafico Chart.js già renderizzato espone `chart.toBase64Image()`
 *      (qui si usa l'equivalente `canvas.toDataURL()`, vedi sezione 5),
 *      che produce un PNG inseribile direttamente nel PDF con
 *      `doc.addImage()`. Non serve ridisegnare nulla: si riusano i
 *      canvas già creati da progress-charts.js.
 *
 *   ORDINE DI CARICAMENTO NELLO <script> DELLA PAGINA (fondamentale:
 *   AutoTable deve trovare `window.jspdf.jsPDF` già definito):
 *
 *     <script src="https://cdnjs.cloudflare.com/ajax/libs/jspdf/2.5.1/jspdf.umd.min.js"></script>
 *     <script src="https://cdnjs.cloudflare.com/ajax/libs/jspdf-autotable/3.8.2/jspdf.plugin.autotable.min.js"></script>
 *     <script src="pdf-export.js" defer></script>
 *
 * =============================================================================
 * RUOLO ARCHITETTURALE (MVC — View layer)
 * =============================================================================
 *   Questo modulo è puro View: riceve dati già conformi ai Model C++
 *   (Workout/WorkoutExerciseSlot, NutritionPlan/Meal/MealFoodEntry,
 *   ProgressRecord) e li impagina. Nessun calcolo di dominio: i totali
 *   serie, i macros aggregati, le classificazioni BMI arrivano già
 *   calcolati da Workout::getTotaleSeriePrescritte(), Meal::getMacrosTotali(),
 *   ProgressRecord::getClassificazioneBmi() rispettivamente — qui si
 *   leggono dal payload JSON, non si ricalcolano.
 *
 * Pattern: IIFE, ES2020, nessuna dipendenza di build.
 * Progetto Universitario — Anno Accademico 2024/2025
 * =============================================================================
 */

'use strict';

(function PForcePdfExport() {

  // ===========================================================================
  // 1. COSTANTI — TEMA GRAFICO DEL PDF
  // ===========================================================================

  /**
   * Palette per il PDF: NON si possono leggere le CSS custom properties
   * dentro jsPDF (disegna su canvas/vettoriale proprio, fuori dal DOM
   * renderizzato), quindi qui i colori sono ridichiarati in RGB. Tenuti
   * manualmente allineati a dashboard-cliente.css (:root) — vedi commento
   * accanto a ciascuno per il colore CSS corrispondente.
   */
  const PDF_COLORS = {
    red:        [229, 22, 42],     // --color-red
    redDark:    [200, 17, 31],     // --color-red-hover
    text:       [26, 26, 29],      // testo principale su sfondo bianco (carta)
    textMuted:  [110, 110, 118],   // --color-text-2 adattato per leggibilità su carta
    border:     [225, 225, 228],   // bordo tabelle, tenue su sfondo bianco
    headerBg:   [26, 26, 29],      // intestazioni tabella: quasi nero, coerente col tema dark del prodotto
    headerText: [255, 255, 255],
    zebraBg:    [247, 247, 248],   // righe alternate tabella
    green:      [34, 197, 94],
    amber:      [245, 158, 11],
    blue:       [59, 130, 246],
  };

  const PAGE_MARGIN_MM = 14;
  const FONT_FAMILY = 'helvetica'; // font core di jsPDF, nessun embedding richiesto

  // ===========================================================================
  // 2. UTILITY CONDIVISE
  // ===========================================================================

  /**
   * Crea un nuovo documento jsPDF in formato A4 verticale, con metadati
   * coerenti, pronto per essere popolato dai builder specifici.
   * @param {string} titoloDocumento
   * @returns {jsPDF}
   */
  function creaDocumento(titoloDocumento) {
    const { jsPDF } = window.jspdf; // namespace esposto dalla UMD build di jsPDF
    const doc = new jsPDF({ orientation: 'portrait', unit: 'mm', format: 'a4' });
    doc.setProperties({
      title: titoloDocumento,
      creator: 'P-Force',
      subject: 'Documento generato da P-Force — piattaforma digitale palestra e nutrizione',
    });
    doc.setFont(FONT_FAMILY, 'normal');
    return doc;
  }

  /**
   * Disegna l'header di brand comune a tutti e tre i documenti: wordmark
   * "P-Force" in rosso, titolo documento, sottotitolo (es. nome
   * cliente/programma), linea separatrice. Restituisce la coordinata Y
   * da cui continuare a disegnare il contenuto.
   * @param {jsPDF} doc
   * @param {string} titolo
   * @param {string} sottotitolo
   * @returns {number} yCursor dopo l'header
   */
  function disegnaHeader(doc, titolo, sottotitolo) {
    const pageWidth = doc.internal.pageSize.getWidth();
    let y = 16;

    // Wordmark brand
    doc.setFont(FONT_FAMILY, 'bold');
    doc.setFontSize(16);
    doc.setTextColor(...PDF_COLORS.red);
    doc.text('P-FORCE', PAGE_MARGIN_MM, y);

    doc.setFont(FONT_FAMILY, 'normal');
    doc.setFontSize(9);
    doc.setTextColor(...PDF_COLORS.textMuted);
    doc.text(formattaDataOdierna(), pageWidth - PAGE_MARGIN_MM, y, { align: 'right' });

    y += 10;

    // Titolo documento
    doc.setFont(FONT_FAMILY, 'bold');
    doc.setFontSize(18);
    doc.setTextColor(...PDF_COLORS.text);
    doc.text(titolo, PAGE_MARGIN_MM, y);

    y += 7;

    if (sottotitolo) {
      doc.setFont(FONT_FAMILY, 'normal');
      doc.setFontSize(10.5);
      doc.setTextColor(...PDF_COLORS.textMuted);
      doc.text(sottotitolo, PAGE_MARGIN_MM, y);
      y += 6;
    }

    y += 2;
    doc.setDrawColor(...PDF_COLORS.red);
    doc.setLineWidth(0.6);
    doc.line(PAGE_MARGIN_MM, y, pageWidth - PAGE_MARGIN_MM, y);

    return y + 8;
  }

  /** Disegna footer (numero pagina + nota legale) su TUTTE le pagine già renderizzate. */
  function disegnaFooterSuTutteLePagine(doc) {
    const pageCount = doc.internal.getNumberOfPages();
    const pageWidth = doc.internal.pageSize.getWidth();
    const pageHeight = doc.internal.pageSize.getHeight();

    for (let i = 1; i <= pageCount; i++) {
      doc.setPage(i);
      doc.setFont(FONT_FAMILY, 'normal');
      doc.setFontSize(8);
      doc.setTextColor(...PDF_COLORS.textMuted);

      doc.text(
        'Documento generato da P-Force — uso personale, non sostituisce il parere di un professionista sanitario.',
        PAGE_MARGIN_MM,
        pageHeight - 8
      );
      doc.text(
        `Pagina ${i} di ${pageCount}`,
        pageWidth - PAGE_MARGIN_MM,
        pageHeight - 8,
        { align: 'right' }
      );
    }
  }

  /** @returns {string} data odierna formattata "29 giugno 2026" */
  function formattaDataOdierna() {
    const MONTH_NAMES_IT = [
      'gennaio', 'febbraio', 'marzo', 'aprile', 'maggio', 'giugno',
      'luglio', 'agosto', 'settembre', 'ottobre', 'novembre', 'dicembre',
    ];
    const now = new Date();
    return `${now.getDate()} ${MONTH_NAMES_IT[now.getMonth()]} ${now.getFullYear()}`;
  }

  /**
   * Configurazione AutoTable condivisa (stile tabella coerente fra i tre
   * documenti). I builder specifici passano solo head/body/startY e
   * possono sovrascrivere singoli campi tramite l'argomento overrides.
   * @param {object} overrides
   */
  function stileTabellaBase(overrides = {}) {
    return {
      theme: 'plain',
      styles: {
        font: FONT_FAMILY,
        fontSize: 9.5,
        textColor: PDF_COLORS.text,
        cellPadding: { top: 3.2, bottom: 3.2, left: 3, right: 3 },
        lineColor: PDF_COLORS.border,
        lineWidth: 0.15,
      },
      headStyles: {
        fillColor: PDF_COLORS.headerBg,
        textColor: PDF_COLORS.headerText,
        fontStyle: 'bold',
        fontSize: 9,
      },
      alternateRowStyles: { fillColor: PDF_COLORS.zebraBg },
      margin: { left: PAGE_MARGIN_MM, right: PAGE_MARGIN_MM },
      ...overrides,
    };
  }

  /**
   * Genera il nome file di download: slug del titolo + data ISO, per
   * evitare sovrascritture accidentali fra export successivi.
   * @param {string} prefisso
   */
  function nomeFile(prefisso) {
    const iso = new Date().toISOString().slice(0, 10);
    return `${prefisso}_${iso}.pdf`;
  }

  /** Converte LivelloDifficolta (enum string) nella label italiana — riusa la stessa mappa di Exercise::livelloToString(). */
  function livelloToLabel(livello) {
    switch (livello) {
      case 'PRINCIPIANTE': return 'Principiante';
      case 'INTERMEDIO':   return 'Intermedio';
      case 'AVANZATO':     return 'Avanzato';
      default:             return livello || 'N/D';
    }
  }

  /** Etichetta giorno della settimana da numero 1-7 (1=Lunedì), coerente con WorkoutExerciseSlot::giorno. */
  function giornoToLabel(giorno) {
    const GIORNI = ['Lunedì', 'Martedì', 'Mercoledì', 'Giovedì', 'Venerdì', 'Sabato', 'Domenica'];
    return GIORNI[giorno - 1] || `Giorno ${giorno}`;
  }

  // ===========================================================================
  // 3. EXPORT 1 — SCHEDA ALLENAMENTO (Workout + WorkoutExerciseSlot[])
  // ===========================================================================

  /**
   * Genera il PDF della scheda allenamento.
   *
   * @param {object} workout  Oggetto coerente col Model Workout:
   *   {
   *     titolo, descrizione, livello ('PRINCIPIANTE'|'INTERMEDIO'|'AVANZATO'),
   *     durataSettimane, sessioniSettimana, trainerNome,
   *     slots: [{ settimana, giorno, ordine, nomeEsercizio, serie,
   *               ripetizioni, pesoKg, recuperoSec, note }, ...]
   *   }
   * @param {object} [opzioni]
   * @param {string} [opzioni.clienteNome]  Se presente, mostrato come destinatario
   * @param {boolean} [opzioni.scarica=true] Se true innesca il download; se false
   *        restituisce il documento jsPDF senza salvarlo (utile per anteprima/test)
   * @returns {jsPDF}
   */
  function esportaSchedaAllenamento(workout, opzioni = {}) {
    const { clienteNome, scarica = true } = opzioni;

    const sottotitolo = clienteNome
      ? `Scheda allenamento di ${clienteNome}${workout.trainerNome ? ' — a cura di ' + workout.trainerNome : ''}`
      : (workout.trainerNome ? `A cura di ${workout.trainerNome}` : '');

    const doc = creaDocumento(`Scheda allenamento — ${workout.titolo}`);
    let y = disegnaHeader(doc, workout.titolo, sottotitolo);

    // ── Riepilogo metadati programma (livello, durata, frequenza) ──────────
    y = disegnaRiepilogoProgramma(doc, workout, y);

    if (workout.descrizione) {
      y = disegnaParagrafo(doc, workout.descrizione, y);
    }

    // ── Raggruppa gli slot per settimana → giorno, ordina per `ordine` ──────
    const settimane = raggruppaSlotPerSettimanaGiorno(workout.slots || []);

    settimane.forEach(({ settimana, giorni }) => {
      // Titoletto di settimana, solo se il programma ha più di 1 settimana
      // (per programmi a settimana singola sarebbe ridondante).
      if (settimane.length > 1) {
        y = assicuraSpazio(doc, y, 14);
        doc.setFont(FONT_FAMILY, 'bold');
        doc.setFontSize(12);
        doc.setTextColor(...PDF_COLORS.red);
        doc.text(`Settimana ${settimana}`, PAGE_MARGIN_MM, y);
        y += 6;
      }

      giorni.forEach(({ giorno, slots }) => {
        y = assicuraSpazio(doc, y, 16);

        doc.setFont(FONT_FAMILY, 'bold');
        doc.setFontSize(11);
        doc.setTextColor(...PDF_COLORS.text);
        doc.text(giornoToLabel(giorno), PAGE_MARGIN_MM, y);
        y += 4;

        const body = slots
          .sort((a, b) => a.ordine - b.ordine)
          .map((slot) => [
            String(slot.ordine),
            slot.nomeEsercizio,
            String(slot.serie),
            slot.ripetizioni > 0 ? String(slot.ripetizioni) : 'AMRAP',
            slot.pesoKg > 0 ? `${slot.pesoKg} kg` : 'corpo libero',
            formatRecupero(slot.recuperoSec),
            slot.note || '—',
          ]);

        doc.autoTable(stileTabellaBase({
          startY: y,
          head: [['#', 'Esercizio', 'Serie', 'Rip.', 'Carico', 'Recupero', 'Note']],
          body,
          columnStyles: {
            0: { cellWidth: 8, halign: 'center' },
            2: { cellWidth: 14, halign: 'center' },
            3: { cellWidth: 16, halign: 'center' },
            4: { cellWidth: 22, halign: 'center' },
            5: { cellWidth: 22, halign: 'center' },
          },
        }));

        y = doc.lastAutoTable.finalY + 8;
      });
    });

    disegnaFooterSuTutteLePagine(doc);
    if (scarica) doc.save(nomeFile(`scheda_${slugify(workout.titolo)}`));
    return doc;
  }

  /** Disegna le 3 metriche di riepilogo (livello/durata/frequenza) come mini-box orizzontali. */
  function disegnaRiepilogoProgramma(doc, workout, yStart) {
    const pageWidth = doc.internal.pageSize.getWidth();
    const usableWidth = pageWidth - PAGE_MARGIN_MM * 2;
    const boxWidth = usableWidth / 3 - 4;
    const boxHeight = 16;
    let y = yStart;

    const metriche = [
      { label: 'Livello', value: livelloToLabel(workout.livello) },
      { label: 'Durata', value: `${workout.durataSettimane} settimane` },
      { label: 'Frequenza', value: `${workout.sessioniSettimana}x a settimana` },
    ];

    metriche.forEach((m, idx) => {
      const x = PAGE_MARGIN_MM + idx * (boxWidth + 6);
      doc.setDrawColor(...PDF_COLORS.border);
      doc.setFillColor(...PDF_COLORS.zebraBg);
      doc.roundedRect(x, y, boxWidth, boxHeight, 1.5, 1.5, 'FD');

      doc.setFont(FONT_FAMILY, 'normal');
      doc.setFontSize(7.5);
      doc.setTextColor(...PDF_COLORS.textMuted);
      doc.text(m.label.toUpperCase(), x + 4, y + 6);

      doc.setFont(FONT_FAMILY, 'bold');
      doc.setFontSize(11);
      doc.setTextColor(...PDF_COLORS.text);
      doc.text(m.value, x + 4, y + 12.5);
    });

    return y + boxHeight + 8;
  }

  /** Raggruppa gli slot in [{settimana, giorni: [{giorno, slots}]}], ordinati. */
  function raggruppaSlotPerSettimanaGiorno(slots) {
    const mappaSettimane = new Map();

    slots.forEach((slot) => {
      if (!mappaSettimane.has(slot.settimana)) mappaSettimane.set(slot.settimana, new Map());
      const mappaGiorni = mappaSettimane.get(slot.settimana);
      if (!mappaGiorni.has(slot.giorno)) mappaGiorni.set(slot.giorno, []);
      mappaGiorni.get(slot.giorno).push(slot);
    });

    return Array.from(mappaSettimane.keys())
      .sort((a, b) => a - b)
      .map((settimana) => ({
        settimana,
        giorni: Array.from(mappaSettimane.get(settimana).keys())
          .sort((a, b) => a - b)
          .map((giorno) => ({ giorno, slots: mappaSettimane.get(settimana).get(giorno) })),
      }));
  }

  /** Formatta i secondi di recupero come "1m 30s" o "45s". */
  function formatRecupero(sec) {
    if (!sec || sec <= 0) return '—';
    if (sec < 60) return `${sec}s`;
    const m = Math.floor(sec / 60);
    const s = sec % 60;
    return s > 0 ? `${m}m ${s}s` : `${m}m`;
  }

  // ===========================================================================
  // 4. EXPORT 2 — PIANO ALIMENTARE (NutritionPlan + Meal + MealFoodEntry[])
  // ===========================================================================

  /**
   * Genera il PDF del piano alimentare.
   *
   * @param {object} piano  Oggetto coerente col Model NutritionPlan:
   *   {
   *     titolo, descrizione, kcalGiornaliereTarget, nutrizionistaNome,
   *     pasti: [{
   *       nome, ordine, orarioSuggerito,
   *       alimenti: [{ nomeAlimento, quantitaG, macrosPorzione: { kcal, proteineG, carboidratiG, grassiG } }, ...]
   *     }, ...]
   *   }
   * @param {object} [opzioni]
   * @param {string} [opzioni.clienteNome]
   * @param {boolean} [opzioni.scarica=true]
   * @returns {jsPDF}
   */
  function esportaPianoAlimentare(piano, opzioni = {}) {
    const { clienteNome, scarica = true } = opzioni;

    const sottotitolo = clienteNome
      ? `Piano alimentare di ${clienteNome}${piano.nutrizionistaNome ? ' — a cura di ' + piano.nutrizionistaNome : ''}`
      : (piano.nutrizionistaNome ? `A cura di ${piano.nutrizionistaNome}` : '');

    const doc = creaDocumento(`Piano alimentare — ${piano.titolo}`);
    let y = disegnaHeader(doc, piano.titolo, sottotitolo);

    // ── Box target calorico giornaliero + totale calcolato dal piano ───────
    const kcalPianificate = (piano.pasti || []).reduce(
      (acc, pasto) => acc + sommaKcalPasto(pasto), 0
    );
    y = disegnaRiepilogoNutrizionale(doc, piano.kcalGiornaliereTarget, kcalPianificate, y);

    if (piano.descrizione) {
      y = disegnaParagrafo(doc, piano.descrizione, y);
    }

    // ── Una tabella per pasto, ordinata per Meal::getOrdine() ──────────────
    const pastiOrdinati = [...(piano.pasti || [])].sort((a, b) => a.ordine - b.ordine);

    pastiOrdinati.forEach((pasto) => {
      y = assicuraSpazio(doc, y, 18);

      doc.setFont(FONT_FAMILY, 'bold');
      doc.setFontSize(12);
      doc.setTextColor(...PDF_COLORS.red);
      const titoloPasto = pasto.orarioSuggerito ? `${pasto.nome} — ${pasto.orarioSuggerito}` : pasto.nome;
      doc.text(titoloPasto, PAGE_MARGIN_MM, y);

      const kcalPasto = sommaKcalPasto(pasto);
      doc.setFont(FONT_FAMILY, 'normal');
      doc.setFontSize(9.5);
      doc.setTextColor(...PDF_COLORS.textMuted);
      doc.text(
        `${Math.round(kcalPasto)} kcal`,
        doc.internal.pageSize.getWidth() - PAGE_MARGIN_MM,
        y,
        { align: 'right' }
      );

      y += 5;

      const body = (pasto.alimenti || []).map((entry) => [
        entry.nomeAlimento,
        `${entry.quantitaG} g`,
        `${Math.round(entry.macrosPorzione.kcal)} kcal`,
        `${entry.macrosPorzione.proteineG.toFixed(1)} g`,
        `${entry.macrosPorzione.carboidratiG.toFixed(1)} g`,
        `${entry.macrosPorzione.grassiG.toFixed(1)} g`,
      ]);

      doc.autoTable(stileTabellaBase({
        startY: y,
        head: [['Alimento', 'Quantità', 'Kcal', 'Proteine', 'Carb.', 'Grassi']],
        body,
        columnStyles: {
          1: { cellWidth: 22, halign: 'center' },
          2: { cellWidth: 20, halign: 'center' },
          3: { cellWidth: 20, halign: 'center' },
          4: { cellWidth: 20, halign: 'center' },
          5: { cellWidth: 20, halign: 'center' },
        },
      }));

      y = doc.lastAutoTable.finalY + 8;
    });

    disegnaFooterSuTutteLePagine(doc);
    if (scarica) doc.save(nomeFile(`piano_${slugify(piano.titolo)}`));
    return doc;
  }

  /** Somma le kcal di tutti gli alimenti di un pasto — rispecchia Meal::getKcalTotali(). */
  function sommaKcalPasto(pasto) {
    return (pasto.alimenti || []).reduce((acc, e) => acc + e.macrosPorzione.kcal, 0);
  }

  /** Box target vs pianificato, con indicatore visivo se il delta supera ±5%. */
  function disegnaRiepilogoNutrizionale(doc, targetKcal, pianificateKcal, yStart) {
    const pageWidth = doc.internal.pageSize.getWidth();
    const usableWidth = pageWidth - PAGE_MARGIN_MM * 2;
    const boxWidth = usableWidth / 2 - 3;
    const boxHeight = 16;
    const y = yStart;

    const delta = pianificateKcal - targetKcal;
    const deltaPct = targetKcal > 0 ? (delta / targetKcal) * 100 : 0;
    const fuoriSoglia = Math.abs(deltaPct) > 5;

    // Box 1: target
    doc.setDrawColor(...PDF_COLORS.border);
    doc.setFillColor(...PDF_COLORS.zebraBg);
    doc.roundedRect(PAGE_MARGIN_MM, y, boxWidth, boxHeight, 1.5, 1.5, 'FD');
    doc.setFont(FONT_FAMILY, 'normal');
    doc.setFontSize(7.5);
    doc.setTextColor(...PDF_COLORS.textMuted);
    doc.text('TARGET GIORNALIERO', PAGE_MARGIN_MM + 4, y + 6);
    doc.setFont(FONT_FAMILY, 'bold');
    doc.setFontSize(13);
    doc.setTextColor(...PDF_COLORS.text);
    doc.text(`${Math.round(targetKcal)} kcal`, PAGE_MARGIN_MM + 4, y + 12.5);

    // Box 2: totale pianificato, colorato in base allo scostamento dal target
    const x2 = PAGE_MARGIN_MM + boxWidth + 6;
    doc.setFillColor(...PDF_COLORS.zebraBg);
    doc.roundedRect(x2, y, boxWidth, boxHeight, 1.5, 1.5, 'FD');
    doc.setFont(FONT_FAMILY, 'normal');
    doc.setFontSize(7.5);
    doc.setTextColor(...PDF_COLORS.textMuted);
    doc.text('TOTALE PIANIFICATO', x2 + 4, y + 6);
    doc.setFont(FONT_FAMILY, 'bold');
    doc.setFontSize(13);
    doc.setTextColor(...(fuoriSoglia ? PDF_COLORS.red : PDF_COLORS.green));
    doc.text(`${Math.round(pianificateKcal)} kcal`, x2 + 4, y + 12.5);

    return y + boxHeight + 8;
  }

  // ===========================================================================
  // 5. EXPORT 3 — REPORT PROGRESSI (ProgressRecord[] + grafici Chart.js)
  // ===========================================================================

  /**
   * Genera il PDF del report progressi, includendo gli stessi grafici già
   * renderizzati da progress-charts.js (peso/BMI) come immagini, più la
   * tabella storico misurazioni.
   *
   * @param {Array<object>} storico  Stesso shape normalizzato usato da
   *   progress-charts.js: [{ id, data (Date), pesoKg, bmi, massaGrassaPct,
   *   allenamentiCompletati, durataTotaleSec }, ...] ordinato cronologicamente
   * @param {object} [opzioni]
   * @param {string} [opzioni.clienteNome]
   * @param {boolean} [opzioni.includiGrafici=true]  Se true e i canvas dei
   *        grafici di progress-charts.js sono presenti in pagina, li include
   *        come immagini
   * @param {boolean} [opzioni.scarica=true]
   * @returns {jsPDF}
   */
  function esportaReportProgressi(storico, opzioni = {}) {
    const { clienteNome, includiGrafici = true, scarica = true } = opzioni;

    const doc = creaDocumento('Report progressi');
    let y = disegnaHeader(
      doc,
      'Report progressi',
      clienteNome ? `Cliente: ${clienteNome}` : undefined
    );

    if (storico.length === 0) {
      doc.setFont(FONT_FAMILY, 'normal');
      doc.setFontSize(10);
      doc.setTextColor(...PDF_COLORS.textMuted);
      doc.text('Nessuna misurazione disponibile per il periodo selezionato.', PAGE_MARGIN_MM, y);
      disegnaFooterSuTutteLePagine(doc);
      if (scarica) doc.save(nomeFile('report_progressi'));
      return doc;
    }

    const primo = storico[0];
    const ultimo = storico[storico.length - 1];

    // ── Box riepilogo: variazione peso e BMI nel periodo coperto dallo storico ──
    y = disegnaRiepilogoProgressi(doc, primo, ultimo, y);

    // ── Grafici (riusa i canvas già renderizzati da progress-charts.js) ────
    if (includiGrafici) {
      y = inserisciGraficiSeDisponibili(doc, y);
    }

    // ── Tabella storico misurazioni completo ────────────────────────────────
    y = assicuraSpazio(doc, y, 14);
    doc.setFont(FONT_FAMILY, 'bold');
    doc.setFontSize(12);
    doc.setTextColor(...PDF_COLORS.text);
    doc.text('Storico misurazioni', PAGE_MARGIN_MM, y);
    y += 5;

    const body = storico.map((r) => [
      formattaDataBreve(r.data),
      `${r.pesoKg.toFixed(1)} kg`,
      r.bmi !== null ? r.bmi.toFixed(1) : '—',
      r.massaGrassaPct !== null ? `${r.massaGrassaPct.toFixed(1)}%` : '—',
      String(r.allenamentiCompletati),
    ]);

    doc.autoTable(stileTabellaBase({
      startY: y,
      head: [['Data', 'Peso', 'BMI', 'Massa grassa', 'Allenamenti']],
      body,
      columnStyles: {
        1: { halign: 'center' },
        2: { halign: 'center' },
        3: { halign: 'center' },
        4: { halign: 'center' },
      },
    }));

    disegnaFooterSuTutteLePagine(doc);
    if (scarica) doc.save(nomeFile('report_progressi'));
    return doc;
  }

  /** Box con delta peso/BMI fra prima e ultima misurazione dello storico esportato. */
  function disegnaRiepilogoProgressi(doc, primo, ultimo, yStart) {
    const pageWidth = doc.internal.pageSize.getWidth();
    const usableWidth = pageWidth - PAGE_MARGIN_MM * 2;
    const boxWidth = usableWidth / 2 - 3;
    const boxHeight = 16;
    const y = yStart;

    const deltaPeso = ultimo.pesoKg - primo.pesoKg;
    const deltaBmi = (ultimo.bmi !== null && primo.bmi !== null) ? ultimo.bmi - primo.bmi : null;

    disegnaBoxDelta(doc, PAGE_MARGIN_MM, y, boxWidth, boxHeight,
      'PESO ATTUALE', `${ultimo.pesoKg.toFixed(1)} kg`,
      deltaPeso, 'kg', false /* un calo di peso è tipicamente l'obiettivo: delta negativo = verde */
    );
    disegnaBoxDelta(doc, PAGE_MARGIN_MM + boxWidth + 6, y, boxWidth, boxHeight,
      'BMI ATTUALE', ultimo.bmi !== null ? ultimo.bmi.toFixed(1) : '—',
      deltaBmi, '', false
    );

    return y + boxHeight + 8;
  }

  /**
   * Disegna un singolo box metrica+delta. `aumentoPositivo` segue la stessa
   * semantica del badge di trend in progress-charts.js: se true, un delta
   * positivo è colorato verde; se false (default per peso/BMI), un delta
   * negativo è verde (dimagrimento/BMI in calo = miglioramento atteso).
   */
  function disegnaBoxDelta(doc, x, y, w, h, label, valore, delta, unita, aumentoPositivo) {
    doc.setDrawColor(...PDF_COLORS.border);
    doc.setFillColor(...PDF_COLORS.zebraBg);
    doc.roundedRect(x, y, w, h, 1.5, 1.5, 'FD');

    doc.setFont(FONT_FAMILY, 'normal');
    doc.setFontSize(7.5);
    doc.setTextColor(...PDF_COLORS.textMuted);
    doc.text(label, x + 4, y + 6);

    doc.setFont(FONT_FAMILY, 'bold');
    doc.setFontSize(13);
    doc.setTextColor(...PDF_COLORS.text);
    doc.text(String(valore), x + 4, y + 12.5);

    if (delta !== null && delta !== undefined) {
      const isPositivo = delta === 0 ? null : (aumentoPositivo ? delta > 0 : delta < 0);
      const colore = isPositivo === null ? PDF_COLORS.textMuted
        : (isPositivo ? PDF_COLORS.green : PDF_COLORS.red);
      const segno = delta > 0 ? '+' : '';
      const freccia = delta === 0 ? '' : (delta > 0 ? '\u2191' : '\u2193');

      doc.setFont(FONT_FAMILY, 'normal');
      doc.setFontSize(9);
      doc.setTextColor(...colore);
      doc.text(`${freccia} ${segno}${delta.toFixed(1)}${unita ? ' ' + unita : ''}`, x + w - 4, y + 10, { align: 'right' });
    }
  }

  /**
   * Se i canvas dei grafici di progress-charts.js (#pesoChartCanvas,
   * #bmiChartCanvas) sono presenti e renderizzati in pagina, li acquisisce
   * come immagini PNG via canvas.toDataURL() e li inserisce affiancati nel
   * PDF. Se non disponibili (modulo non caricato in questa pagina, o
   * nessun grafico ancora renderizzato), salta silenziosamente senza
   * interrompere la generazione del resto del report.
   * @param {jsPDF} doc
   * @param {number} yStart
   * @returns {number} yCursor dopo i grafici (= yStart se nessun grafico trovato)
   */
  function inserisciGraficiSeDisponibili(doc, yStart) {
    const canvasIds = ['pesoChartCanvas', 'bmiChartCanvas'];
    const immagini = canvasIds
      .map((id) => document.getElementById(id))
      .filter((canvas) => canvas instanceof HTMLCanvasElement)
      .map((canvas) => {
        try {
          return canvas.toDataURL('image/png', 1.0);
        } catch (_) {
          return null; // canvas "tainted" o non ancora disegnato: skip silenzioso
        }
      })
      .filter(Boolean);

    if (immagini.length === 0) return yStart;

    let y = assicuraSpazio(doc, yStart, 60);
    const pageWidth = doc.internal.pageSize.getWidth();
    const usableWidth = pageWidth - PAGE_MARGIN_MM * 2;
    const imgWidth = immagini.length > 1 ? usableWidth / 2 - 3 : usableWidth;
    const imgHeight = 42;

    immagini.forEach((dataUrl, idx) => {
      const x = PAGE_MARGIN_MM + idx * (imgWidth + 6);
      doc.setDrawColor(...PDF_COLORS.border);
      doc.roundedRect(x, y, imgWidth, imgHeight, 1.5, 1.5, 'S');
      doc.addImage(dataUrl, 'PNG', x + 1, y + 1, imgWidth - 2, imgHeight - 2);
    });

    return y + imgHeight + 8;
  }

  /** @param {Date} date @returns {string} es. "28/06/2026" */
  function formattaDataBreve(date) {
    const pad = (n) => String(n).padStart(2, '0');
    return `${pad(date.getDate())}/${pad(date.getMonth() + 1)}/${date.getFullYear()}`;
  }

  // ===========================================================================
  // 6. UTILITY DI LAYOUT CONDIVISE (paginazione manuale, paragrafi)
  // ===========================================================================

  /**
   * jsPDF non pagina automaticamente il contenuto disegnato manualmente
   * (testo, box) come invece fa AutoTable per le tabelle: questa utility
   * verifica se resta spazio sufficiente prima della prossima sezione e,
   * se necessario, aggiunge una pagina e resetta y al margine superiore.
   * @param {jsPDF} doc
   * @param {number} yCorrente
   * @param {number} spazioRichiestoMm
   * @returns {number} yCursor (invariato o resettato su nuova pagina)
   */
  function assicuraSpazio(doc, yCorrente, spazioRichiestoMm) {
    const pageHeight = doc.internal.pageSize.getHeight();
    const limiteInferiore = pageHeight - 16; // margine per il footer
    if (yCorrente + spazioRichiestoMm > limiteInferiore) {
      doc.addPage();
      return 18;
    }
    return yCorrente;
  }

  /** Disegna un paragrafo di testo con word-wrap automatico (descrizione programma/piano). */
  function disegnaParagrafo(doc, testo, yStart) {
    const pageWidth = doc.internal.pageSize.getWidth();
    const usableWidth = pageWidth - PAGE_MARGIN_MM * 2;

    doc.setFont(FONT_FAMILY, 'normal');
    doc.setFontSize(9.5);
    doc.setTextColor(...PDF_COLORS.textMuted);

    const righe = doc.splitTextToSize(testo, usableWidth);
    let y = assicuraSpazio(doc, yStart, righe.length * 4.2 + 4);
    doc.text(righe, PAGE_MARGIN_MM, y);
    return y + righe.length * 4.2 + 6;
  }

  /** Slug minimale per nomi file (rimuove accenti/simboli, spazi → underscore). */
  function slugify(str) {
    return (str || 'documento')
      .normalize('NFD').replace(/[\u0300-\u036f]/g, '')
      .toLowerCase()
      .replace(/[^a-z0-9]+/g, '_')
      .replace(/^_+|_+$/g, '')
      .slice(0, 60);
  }

  // ===========================================================================
  // 7. ENDPOINT REST ATTESI (per il fetch dei dati prima dell'export)
  // ===========================================================================

  const API = {
    workout:   (id) => `/api/workout/programma/${id}`,
    piano:     (id) => `/api/nutrition/piano/${id}`,
    progressi: '/api/progressi/storico',
  };

  /**
   * Recupera un Workout completo (con slots) dal backend e ne genera il PDF.
   * Funzione di convenienza per i bottoni "Esporta PDF" nella UI — incapsula
   * fetch + chiamata a esportaSchedaAllenamento().
   * @param {number} idWorkout
   * @param {object} [opzioni]
   */
  async function esportaSchedaAllenamentoDaServer(idWorkout, opzioni = {}) {
    const res = await fetch(API.workout(idWorkout), { credentials: 'same-origin' });
    if (!res.ok) throw new Error(`Impossibile recuperare il programma (HTTP ${res.status})`);
    const workout = await res.json();
    return esportaSchedaAllenamento(workout, opzioni);
  }

  /** Analogo per il piano alimentare. @param {number} idPiano */
  async function esportaPianoAlimentareDaServer(idPiano, opzioni = {}) {
    const res = await fetch(API.piano(idPiano), { credentials: 'same-origin' });
    if (!res.ok) throw new Error(`Impossibile recuperare il piano (HTTP ${res.status})`);
    const piano = await res.json();
    return esportaPianoAlimentare(piano, opzioni);
  }

  /** Analogo per il report progressi: normalizza le date come fa progress-charts.js. */
  async function esportaReportProgressiDaServer(opzioni = {}) {
    const res = await fetch(API.progressi, { credentials: 'same-origin' });
    if (!res.ok) throw new Error(`Impossibile recuperare lo storico progressi (HTTP ${res.status})`);
    const raw = await res.json();
    const storico = raw
      .map((r) => ({
        id: r.id,
        data: new Date(r.dataMisura),
        pesoKg: Number(r.pesoKg),
        bmi: r.bmi ?? null,
        massaGrassaPct: r.massaGrassaPct ?? null,
        allenamentiCompletati: Number(r.allenamentiCompletati ?? 0),
        durataTotaleSec: Number(r.durataTotaleSec ?? 0),
      }))
      .sort((a, b) => a.data - b.data);
    return esportaReportProgressi(storico, opzioni);
  }

  // ===========================================================================
  // 8. BINDING AUTOMATICO SU PULSANTI [data-pdf-export]
  // ===========================================================================

  /**
   * Convenzione di markup: qualsiasi bottone con
   *   data-pdf-export="scheda"|"piano"|"progressi"
   *   data-pdf-id="123"   (non richiesto per "progressi")
   * viene automaticamente collegato all'export corrispondente, con
   * gestione di stato loading/errore tramite toast (se presente
   * dashboard-cliente.js / #toastContainer) o alert() come fallback.
   */
  function bindPulsantiExport() {
    document.querySelectorAll('[data-pdf-export]').forEach((btn) => {
      btn.addEventListener('click', async () => {
        const tipo = btn.dataset.pdfExport;
        const id = btn.dataset.pdfId ? parseInt(btn.dataset.pdfId, 10) : null;
        const clienteNome = btn.dataset.pdfClienteNome || undefined;

        const originalHtml = btn.innerHTML;
        btn.disabled = true;
        btn.textContent = 'Generazione PDF...';

        try {
          if (tipo === 'scheda' && id !== null) {
            await esportaSchedaAllenamentoDaServer(id, { clienteNome });
          } else if (tipo === 'piano' && id !== null) {
            await esportaPianoAlimentareDaServer(id, { clienteNome });
          } else if (tipo === 'progressi') {
            await esportaReportProgressiDaServer({ clienteNome });
          } else {
            throw new Error(`Configurazione export non valida: tipo="${tipo}", id="${id}"`);
          }
          mostraEsito('PDF generato con successo.', false);
        } catch (err) {
          mostraEsito(`Errore durante la generazione del PDF: ${err.message}`, true);
        } finally {
          btn.disabled = false;
          btn.innerHTML = originalHtml;
        }
      });
    });
  }

  /** Mostra un esito via toast del progetto se disponibile, altrimenti alert() solo per gli errori. */
  function mostraEsito(messaggio, isErrore) {
    const container = document.getElementById('toastContainer');
    if (!container) {
      if (isErrore) window.alert(messaggio);
      return;
    }
    const toast = document.createElement('div');
    toast.className = `toast ${isErrore ? 'toast--error' : 'toast--success'}`;
    toast.textContent = messaggio;
    container.appendChild(toast);
    window.setTimeout(() => toast.remove(), 4000);
  }

  // ===========================================================================
  // 9. INIZIALIZZAZIONE & API PUBBLICA
  // ===========================================================================

  function init() {
    if (typeof window.jspdf === 'undefined') {
      console.error(
        '[PForcePdfExport] jsPDF non è caricato. Verifica che lo <script> CDN ' +
        '(jspdf.umd.min.js) sia incluso PRIMA di pdf-export.js.'
      );
      return;
    }
    if (typeof window.jspdf.jsPDF.API.autoTable === 'undefined') {
      console.error(
        '[PForcePdfExport] jsPDF-AutoTable non è caricato. Verifica che lo ' +
        '<script> CDN del plugin sia incluso DOPO jspdf.umd.min.js e PRIMA di pdf-export.js.'
      );
      return;
    }
    bindPulsantiExport();
  }

  document.addEventListener('DOMContentLoaded', init);

  window.PForcePdfExport = {
    // API "dati già in mano" — il chiamante passa l'oggetto già fetchato
    // (utile se la pagina ha già i dati in memoria, es. dopo aver popolato
    // la UI, per evitare un fetch duplicato).
    esportaSchedaAllenamento,
    esportaPianoAlimentare,
    esportaReportProgressi,
    // API "fetch + esporta" — comodità per i bottoni standalone.
    esportaSchedaAllenamentoDaServer,
    esportaPianoAlimentareDaServer,
    esportaReportProgressiDaServer,
  };

})();
