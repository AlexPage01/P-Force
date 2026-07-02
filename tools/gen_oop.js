const {
  Document, Packer, Paragraph, TextRun, Table, TableRow, TableCell,
  HeadingLevel, AlignmentType, LevelFormat, BorderStyle, WidthType,
  ShadingType, PageBreak, Header, Footer, TabStopType, TabStopPosition
} = require('docx');
const fs = require('fs');

// ── Palette ───────────────────────────────────────────────────────────────────
const RED   = "C0392B", DARK = "1C1C1C", GRAY = "5A5A5A",
      LGRAY = "F4F4F4", WHITE = "FFFFFF", BORDER = "DDDDDD",
      BLUE  = "1A4A8A", GREEN = "1A6B3C", PURPLE= "5B2D8E",
      ORANGE= "B85C00";

// ── DOM helpers ───────────────────────────────────────────────────────────────
const cellB = () => ({ top:{style:BorderStyle.SINGLE,size:1,color:BORDER}, bottom:{style:BorderStyle.SINGLE,size:1,color:BORDER}, left:{style:BorderStyle.SINGLE,size:1,color:BORDER}, right:{style:BorderStyle.SINGLE,size:1,color:BORDER} });

const mc = (text, o={}) => new TableCell({
  borders: cellB(), shading: o.bg?{fill:o.bg,type:ShadingType.CLEAR}:undefined,
  width: o.w?{size:o.w,type:WidthType.DXA}:undefined,
  margins:{top:90,bottom:90,left:130,right:130},
  children:[new Paragraph({ alignment:o.align||AlignmentType.LEFT,
    children:[new TextRun({text,bold:!!o.bold,color:o.color||DARK,size:o.size||20,font:"Arial",italics:!!o.italic})]
  })]
});

const mcLines = (lines, o={}) => new TableCell({
  borders: cellB(), shading: o.bg?{fill:o.bg,type:ShadingType.CLEAR}:undefined,
  width: o.w?{size:o.w,type:WidthType.DXA}:undefined,
  margins:{top:90,bottom:90,left:130,right:130},
  children: lines.map(([text,bold,color,italic]) => new Paragraph({
    children:[new TextRun({text,bold:!!bold,color:color||DARK,size:18,font:"Courier New",italics:!!italic})]
  }))
});

const hr = (cells, widths, bg=RED) => new TableRow({ tableHeader:true,
  children: cells.map((c,i)=>mc(c,{bg,bold:true,color:WHITE,w:widths[i],size:20}))
});

const sp  = (n=1) => Array.from({length:n},()=>new Paragraph({children:[new TextRun({text:"",size:20})]}));
const h1  = t => new Paragraph({ heading:HeadingLevel.HEADING_1, children:[new TextRun({text:t,font:"Arial",size:32,bold:true,color:RED})], border:{bottom:{style:BorderStyle.SINGLE,size:4,color:RED,space:4}}, spacing:{before:360,after:200} });
const h2  = t => new Paragraph({ heading:HeadingLevel.HEADING_2, children:[new TextRun({text:t,font:"Arial",size:26,bold:true,color:DARK})], spacing:{before:240,after:100} });
const h3  = t => new Paragraph({ heading:HeadingLevel.HEADING_3, children:[new TextRun({text:t,font:"Arial",size:22,bold:true,color:GRAY})], spacing:{before:160,after:80} });
const pp  = t => new Paragraph({ children:[new TextRun({text:t,font:"Arial",size:20,color:DARK})], spacing:{before:60,after:60} });
const bl  = t => new Paragraph({ numbering:{reference:"bullets",level:0}, children:[new TextRun({text:t,font:"Arial",size:20,color:DARK})] });
const bl2 = t => new Paragraph({ numbering:{reference:"sub",level:0}, children:[new TextRun({text:t,font:"Arial",size:20,color:DARK})] });
const mono= t => new Paragraph({ children:[new TextRun({text:t,font:"Courier New",size:17,color:DARK})], spacing:{before:0,after:0} });
const noteBox = (label, text, bg="FFF8F8") => new Paragraph({
  shading:{fill:bg,type:ShadingType.CLEAR},
  border:{top:{style:BorderStyle.SINGLE,size:2,color:RED,space:4},bottom:{style:BorderStyle.SINGLE,size:2,color:RED,space:4}},
  spacing:{before:120,after:120}, indent:{left:200,right:200},
  children:[new TextRun({text:label+" ",font:"Arial",size:20,bold:true,color:RED}),
            new TextRun({text,font:"Arial",size:20,color:DARK})]
});

// ── UML CLASS BOX helper ──────────────────────────────────────────────────────
// Renders a UML-style 3-row table: ClassName | attributes | methods
const umlClass = (name, stereotype, attrs, methods, accent=RED, w=4400) => {
  const makePara = (text, bold=false, color=DARK, italic=false) =>
    new Paragraph({ alignment: AlignmentType.LEFT,
      children:[new TextRun({text,font:"Courier New",size:17,bold,color,italics:italic})] });

  return new Table({
    width:{size:w,type:WidthType.DXA}, columnWidths:[w],
    rows:[
      // Header row
      new TableRow({ children:[new TableCell({
        borders: cellB(), shading:{fill:accent,type:ShadingType.CLEAR},
        margins:{top:80,bottom:80,left:160,right:160}, width:{size:w,type:WidthType.DXA},
        children:[
          new Paragraph({alignment:AlignmentType.CENTER,
            children:[new TextRun({text:`«${stereotype}»`,font:"Arial",size:16,italic:true,color:WHITE})]}),
          new Paragraph({alignment:AlignmentType.CENTER,
            children:[new TextRun({text:name,font:"Arial",size:22,bold:true,color:WHITE})]}),
        ]
      })]}),
      // Attributes
      new TableRow({ children:[new TableCell({
        borders: cellB(), shading:{fill:LGRAY,type:ShadingType.CLEAR},
        margins:{top:60,bottom:60,left:160,right:80}, width:{size:w,type:WidthType.DXA},
        children: attrs.map(a=>makePara(a, false, DARK))
      })]},),
      // Methods
      new TableRow({ children:[new TableCell({
        borders: cellB(), shading:{fill:WHITE,type:ShadingType.CLEAR},
        margins:{top:60,bottom:60,left:160,right:80}, width:{size:w,type:WidthType.DXA},
        children: methods.map(m=>makePara(m, false, BLUE))
      })]},),
    ]
  });
};

// ── DATA ──────────────────────────────────────────────────────────────────────

// Relazioni table
const relRows = [
  // Ereditarietà
  ["Utente → Cliente",            "Ereditarietà",    "IS-A",  "Cliente specializza Utente aggiungendo profilo biometrico e metodi di tracciamento"],
  ["Utente → Trainer",            "Ereditarietà",    "IS-A",  "Trainer specializza Utente con accesso CRUD a programmi ed esercizi"],
  ["Utente → Nutrizionista",      "Ereditarietà",    "IS-A",  "Nutrizionista specializza Utente con accesso CRUD a piani nutrizionali"],
  ["Utente → Admin",              "Ereditarietà",    "IS-A",  "Admin estende Utente con privilegi di gestione sistema"],
  // Composizione
  ["ProgrammaAllenamento → Esercizio", "Composizione","HAS-A (1:N)","Il programma è composto da esercizi; senza programma gli esercizi pianificati non esistono"],
  ["PianoNutrizionale → Pasto",   "Composizione",    "HAS-A (1:N)","Il piano è composto da pasti; i pasti appartengono esclusivamente al piano padre"],
  ["Pasto → AlimentoPasto",       "Composizione",    "HAS-A (1:N)","Il pasto contiene alimenti con grammatura; senza pasto non ha senso"],
  ["Sessione → SesioneEsercizio", "Composizione",    "HAS-A (1:N)","La sessione contiene il dettaglio degli esercizi eseguiti; ciclo di vita dipendente"],
  // Aggregazione
  ["Trainer → ProgrammaAllenamento","Aggregazione",  "OWNS (1:N)","Il trainer possiede programmi; se il trainer viene rimosso i programmi persistono"],
  ["Nutrizionista → PianoNutrizionale","Aggregazione","OWNS (1:N)","Il nutrizionista possiede piani; ciclo di vita indipendente"],
  ["Cliente → ProfiloCliente",    "Aggregazione",    "HAS-A (1:1)","Il cliente aggrega il proprio profilo biometrico; separazione per privacy"],
  ["Cliente → Progresso",         "Aggregazione",    "HAS-A (1:N)","Il cliente aggrega una serie temporale di misurazioni"],
  ["Cliente → Sessione",          "Aggregazione",    "HAS-A (1:N)","Il cliente aggrega lo storico sessioni svolte"],
  // Associazione
  ["Trainer ↔ Cliente",           "Associazione",    "Assegnazione","Trainer assegna programma a cliente tramite AssegnazioneProgramma"],
  ["Nutrizionista ↔ Cliente",     "Associazione",    "Assegnazione","Nutrizionista assegna piano a cliente tramite AssegnazionePiano"],
  ["Cliente → Feedback",          "Associazione",    "LEAVES (1:N)","Il cliente lascia feedback su programmi o piani completati"],
  ["Esercizio ↔ Muscolo",         "Associazione",    "N:M",   "Un esercizio lavora più muscoli; relazione con attributo (primario/secondario)"],
  // Dipendenza / Interfacce
  ["IAuthenticable",              "Interfaccia",     "<<interface>>","Contratto che espone login(), logout(), changePassword()"],
  ["IMonitorable",                "Interfaccia",     "<<interface>>","Contratto che espone getProgressi(), getStorico(), getDashboard()"],
  ["IContentCreator",             "Interfaccia",     "<<interface>>","Contratto che espone creaContenuto(), modificaContenuto(), eliminaContenuto()"],
];

const relTable = new Table({
  width:{size:9026,type:WidthType.DXA}, columnWidths:[2400,1500,1000,4126],
  rows:[
    hr(["Relazione","Tipo","Pattern","Motivazione"],[2400,1500,1000,4126]),
    ...relRows.map((r,i)=>new TableRow({children:[
      mc(r[0],{bg:i%2?WHITE:LGRAY,bold:true,color:RED,w:2400,size:19}),
      mc(r[1],{bg:i%2?WHITE:LGRAY,color:r[1]==="Ereditarietà"?BLUE:r[1]==="Composizione"?RED:r[1]==="Aggregazione"?GREEN:GRAY,bold:true,w:1500}),
      mc(r[2],{bg:i%2?WHITE:LGRAY,color:GRAY,italic:true,w:1000}),
      mc(r[3],{bg:i%2?WHITE:LGRAY,w:4126}),
    ]}))
  ]
});

// Riepilogo classi table
const classRows = [
  ["Utente",                "abstract class", "Classe base astratta di tutti gli utenti. Gestisce autenticazione, sessione e dati anagrafici.", "IAuthenticable"],
  ["Cliente",               "class",          "Specializza Utente. Accede ad allenamenti e piani, traccia sessioni, monitora progressi.", "IMonitorable"],
  ["Trainer",               "class",          "Specializza Utente. Gestisce la libreria esercizi e programmi allenamento, monitora clienti.", "IContentCreator"],
  ["Nutrizionista",         "class",          "Specializza Utente. Gestisce piani nutrizionali e consigli giornalieri.", "IContentCreator"],
  ["Admin",                 "class",          "Specializza Utente. Gestisce utenti, ruoli e configurazione della piattaforma.", "—"],
  ["ProfiloCliente",        "class",          "Dati biometrici e obiettivo del Cliente. Separato per 3NF e privacy.", "—"],
  ["Progresso",             "class",          "Misurazione biometrica puntuale (peso, BMI, massa grassa). Serie temporale.", "—"],
  ["Obiettivo",             "class",          "Lookup: obiettivo fitness associabile a Cliente e ProgrammaAllenamento.", "—"],
  ["Esercizio",             "class",          "Entità della libreria globale. Contiene categoria, muscoli coinvolti, video.", "—"],
  ["Muscolo",               "class",          "Lookup: gruppo muscolare. Associato a Esercizio con tipo primario/secondario.", "—"],
  ["CategoriaEsercizio",    "class",          "Lookup: categoria esercizio (Forza, Cardio, HIIT, …).", "—"],
  ["ProgrammaAllenamento",  "class",          "Programma settimanale creato dal Trainer. Composto da esercizi pianificati.", "—"],
  ["ProgrammaEsercizio",    "class",          "Elemento di composizione: esercizio nel programma con serie/rip/giorno.", "—"],
  ["AssegnazioneProgramma", "class",          "Ternaria Trainer–Programma–Cliente con stato e date. Genera sessioni.", "—"],
  ["Sessione",              "class",          "Esecuzione concreta di un allenamento. Composta da SesioneEsercizio.", "—"],
  ["SesioneEsercizio",      "class",          "Snapshot del singolo esercizio eseguito in sessione (serie, peso reale).", "—"],
  ["PianoNutrizionale",     "class",          "Piano alimentare creato dal Nutrizionista. Composto da Pasti.", "—"],
  ["Pasto",                 "class",          "Pasto all'interno di un piano (Colazione, Pranzo…). Composto da AlimentoPasto.", "—"],
  ["Alimento",              "class",          "Libreria globale alimenti con macronutrienti. Riusabile tra piani.", "—"],
  ["AlimentoPasto",         "class",          "Composizione Pasto–Alimento con grammatura specifica.", "—"],
  ["AssegnazionePiano",     "class",          "Ternaria Nutrizionista–Piano–Cliente con stato e date.", "—"],
  ["ConsiglioGiornaliero",  "class",          "Consiglio nutrizionale inviato dal Nutrizionista a un Cliente.", "—"],
  ["Feedback",              "class",          "Valutazione (1-5 stelle + commento) su un Programma o Piano.", "—"],
  ["IAuthenticable",        "interface",      "Contratto per login, logout, cambio password, verifica sessione.", "—"],
  ["IMonitorable",          "interface",      "Contratto per accesso a progressi, storico e dashboard.", "—"],
  ["IContentCreator",       "interface",      "Contratto per CRUD su contenuti (programmi, piani, esercizi).", "—"],
];

const classTable = new Table({
  width:{size:9026,type:WidthType.DXA}, columnWidths:[2400,1100,4426,1100],
  rows:[
    hr(["Classe","Tipo","Responsabilità","Interfacce"],[2400,1100,4426,1100]),
    ...classRows.map((r,i)=>new TableRow({children:[
      mc(r[0],{bg:i%2?WHITE:LGRAY,bold:true,color:r[1]==="interface"?PURPLE:r[1]==="abstract class"?BLUE:RED,w:2400}),
      mc(r[1],{bg:i%2?WHITE:LGRAY,color:GRAY,italic:true,w:1100,size:18}),
      mc(r[2],{bg:i%2?WHITE:LGRAY,w:4426}),
      mc(r[3],{bg:i%2?WHITE:LGRAY,color:PURPLE,w:1100,size:18}),
    ]}))
  ]
});

// OOP principles table
const oopRows = [
  ["Encapsulation",  "Tutti gli attributi di ogni classe sono privati (-). L'accesso avviene esclusivamente tramite getter/setter pubblici (+) o metodi di business. Nessun attributo è accessibile direttamente dall'esterno.",
                     "Utente: -id, -email, -passwordHash non sono mai esposti direttamente; +getEmail(), +verificaPassword(pwd) astraggono l'accesso."],
  ["Ereditarietà",   "Cliente, Trainer, Nutrizionista, Admin estendono la classe astratta Utente. Ogni sottoclasse eredita autenticazione e dati anagrafici, aggiungendo comportamenti specifici al ruolo.",
                     "Cliente eredita login()/logout() da Utente e aggiunge avviaSessione(), monitoraProgressi(). Il codice di autenticazione non viene duplicato."],
  ["Polimorfismo",   "Il metodo virtuale puro getDashboard() è dichiarato in Utente e ridefinito da ogni sottoclasse. L'interfaccia IContentCreator è implementata diversamente da Trainer (programmi) e Nutrizionista (piani).",
                     "Una funzione che riceve Utente* può chiamare getDashboard() senza conoscere il tipo concreto. Il Controller sceglie la view corretta a runtime."],
  ["Composizione",   "ProgrammaAllenamento è composto da ProgrammaEsercizio; Sessione da SesioneEsercizio; PianoNutrizionale da Pasto, Pasto da AlimentoPasto. Il ciclo di vita dei componenti dipende dal contenitore.",
                     "Eliminare un ProgrammaAllenamento elimina automaticamente tutti i ProgrammaEsercizio associati (ON DELETE CASCADE nel DB, distruzione nello scope C++)."],
  ["Aggregazione",   "Trainer aggrega ProgrammaAllenamento: il programma può esistere anche se il trainer viene disabilitato. Cliente aggrega ProfiloCliente: il profilo può essere cancellato senza rimuovere l'account.",
                     "Cliente ha un ProfiloCliente come unique_ptr<ProfiloCliente>: se il puntatore è nullptr il profilo non è stato ancora compilato, ma il cliente esiste."],
  ["Interfacce",     "IAuthenticable, IMonitorable e IContentCreator definiscono contratti puri. Separano il 'cosa' dal 'come', permettendo di cambiare l'implementazione senza toccare i consumer.",
                     "Il Controller chiama IContentCreator::creaContenuto() senza sapere se parla con un Trainer o un Nutrizionista. Principio OCP (Open/Closed)."],
  ["Astrazione",     "Utente è una classe astratta (non istanziabile) con metodo virtuale puro getDashboard(). Rappresenta il concetto generico di utente piattaforma senza implementare comportamenti ruolo-specifici.",
                     "Non è possibile creare new Utente(): si crea solo new Cliente(), new Trainer(), etc. Il sistema è protetto da oggetti senza ruolo."],
];

const oopTable = new Table({
  width:{size:9026,type:WidthType.DXA}, columnWidths:[1600,3713,3713],
  rows:[
    hr(["Principio OOP","Applicazione nel modello P-Force","Esempio concreto"],[1600,3713,3713]),
    ...oopRows.map((r,i)=>new TableRow({children:[
      mc(r[0],{bg:i%2?WHITE:LGRAY,bold:true,color:RED,w:1600}),
      mc(r[1],{bg:i%2?WHITE:LGRAY,w:3713}),
      mc(r[2],{bg:i%2?"F8F8FF":"F0F0FF",color:BLUE,w:3713,size:19}),
    ]}))
  ]
});

// ── UML TESTUALE (text art) ───────────────────────────────────────────────────
const umlLines = [
`  ┌─────────────────────────────────────────────────────────────────────────────┐`,
`  │                         «interface»  IAuthenticable                         │`,
`  │  + login(email, pwd) : bool                                                 │`,
`  │  + logout() : void                                                          │`,
`  │  + changePassword(old, new) : bool                                          │`,
`  └───────────────────────────────┬─────────────────────────────────────────────┘`,
`                                  │ <<implements>>`,
`  ┌───────────────────────────────▼─────────────────────────────────────────────┐`,
`  │                       «abstract class»  Utente                              │`,
`  ├─────────────────────────────────────────────────────────────────────────────┤`,
`  │  - id            : int                                                      │`,
`  │  - nome          : string                                                   │`,
`  │  - cognome       : string                                                   │`,
`  │  - email         : string                                                   │`,
`  │  - passwordHash  : string                                                   │`,
`  │  - ruolo         : RuoloEnum                                                │`,
`  │  - attivo        : bool                                                     │`,
`  │  - dataRegistr.  : DateTime                                                 │`,
`  │  - ultimoAccesso : DateTime                                                 │`,
`  ├─────────────────────────────────────────────────────────────────────────────┤`,
`  │  + getId() / getNome() / getEmail() / getRuolo()                            │`,
`  │  + setNome() / setEmail()                                                   │`,
`  │  + login(email, pwd) : bool        [implements IAuthenticable]              │`,
`  │  + logout() : void                                                          │`,
`  │  + changePassword(old, new) : bool                                          │`,
`  │  + getDashboard() : DashboardData  [pure virtual]                           │`,
`  │  + isAttivo() : bool                                                        │`,
`  └──────┬──────────────┬───────────────────┬──────────────────┬───────────────┘`,
`         │              │                   │                  │`,
`  extends│       extends│            extends│           extends│`,
`  ┌──────▼──────┐ ┌─────▼──────┐  ┌────────▼──────┐  ┌───────▼──────────┐`,
`  │  Cliente    │ │  Trainer   │  │ Nutrizionista │  │    Admin         │`,
`  │─────────────│ │────────────│  │───────────────│  │──────────────────│`,
`  │-profilo     │ │-programmi[]│  │-piani[]       │  │-livelloPrivilegio│`,
`  │-progressi[] │ │            │  │               │  │                  │`,
`  │-sessioni[]  │ │────────────│  │───────────────│  │──────────────────│`,
`  │-feedback[]  │ │+creaProg() │  │+creaPiano()   │  │+gestisciUtenti() │`,
`  │─────────────│ │+assegna()  │  │+assegna()     │  │+disabilitaAcc.() │`,
`  │+avviaSess() │ │+monitora() │  │+monitora()    │  │+visualizzaLog()  │`,
`  │+monitora()  │ │            │  │               │  │+backupDB()       │`,
`  │+getDashb()  │ │+getDashb() │  │+getDashb()    │  │+getDashboard()   │`,
`  └──────┬──────┘ └────────────┘  └───────────────┘  └──────────────────┘`,
`         │`,
`    has-a│ (aggregazione 1:1)`,
`  ┌──────▼────────────┐`,
`  │  ProfiloCliente   │`,
`  │───────────────────│`,
`  │- dataNascita      │`,
`  │- sesso            │`,
`  │- altezzaCm        │`,
`  │- pesoKgIniziale   │`,
`  │- obiettivo        │──────► Obiettivo (aggregazione)`,
`  └───────────────────┘`,
``,
`  Cliente ──has-many──► Progresso   (aggregazione 1:N)`,
`  Cliente ──has-many──► Sessione    (aggregazione 1:N)`,
`  Cliente ──has-many──► Feedback    (associazione 1:N)`,
``,
`  ┌──────────────────────┐       ┌─────────────────────────────┐`,
`  │ ProgrammaAllenamento │       │     PianoNutrizionale        │`,
`  │──────────────────────│       │─────────────────────────────│`,
`  │- titolo              │       │- titolo                     │`,
`  │- livello             │       │- kcalGiornaliere            │`,
`  │- durataSettimane     │       │─────────────────────────────│`,
`  │──────────────────────│       │+creaPasto() / getKcalTot()  │`,
`  │+aggiungiEsercizio()  │       └────────────┬────────────────┘`,
`  │+calcolaVolume()      │                    │ composizione 1:N`,
`  └──────────┬───────────┘               ┌───▼────┐`,
`             │ composizione 1:N          │  Pasto │`,
`   ┌─────────▼──────────┐               └───┬────┘`,
`   │  ProgrammaEsercizio│                   │ composizione 1:N`,
`   │  - serie           │        ┌──────────▼──────────────┐`,
`   │  - ripetizioni     │        │      AlimentoPasto       │`,
`   │  - giorno          │        │  - alimento : Alimento   │`,
`   └────────────────────┘        │  - quantitaG : float     │`,
`                                 └─────────────────────────-┘`,
``,
`  Esercizio ◄──N:M──► Muscolo  (via EsercizioMuscolo: tipo primario/secondario)`,
``,
`  AssegnazioneProgramma : Trainer ──assegna──► ProgrammaAllenamento ──a──► Cliente`,
`  AssegnazionePiano     : Nutrizionista ─────► PianoNutrizionale ──────a──► Cliente`,
``,
`  ┌────────────────────────────────────────────────────────────────────────────┐`,
`  │  «interface» IContentCreator          «interface» IMonitorable            │`,
`  │  + creaContenuto()                    + getProgressi()                    │`,
`  │  + modificaContenuto()                + getStorico()                      │`,
`  │  + eliminaContenuto()                 + getDashboard()                    │`,
`  │  + assegnaContenuto()                 + getAderenza()                     │`,
`  │  implements: Trainer, Nutrizionista   implements: Cliente, Trainer, Nutr. │`,
`  └────────────────────────────────────────────────────────────────────────────┘`,
];

// ── DOCUMENT ──────────────────────────────────────────────────────────────────
const doc = new Document({
  styles:{
    default:{document:{run:{font:"Arial",size:20}}},
    paragraphStyles:[
      {id:"Heading1",name:"Heading 1",basedOn:"Normal",next:"Normal",quickFormat:true,
       run:{size:32,bold:true,font:"Arial",color:RED},paragraph:{spacing:{before:360,after:200},outlineLevel:0}},
      {id:"Heading2",name:"Heading 2",basedOn:"Normal",next:"Normal",quickFormat:true,
       run:{size:26,bold:true,font:"Arial",color:DARK},paragraph:{spacing:{before:240,after:100},outlineLevel:1}},
      {id:"Heading3",name:"Heading 3",basedOn:"Normal",next:"Normal",quickFormat:true,
       run:{size:22,bold:true,font:"Arial",color:GRAY},paragraph:{spacing:{before:160,after:80},outlineLevel:2}},
    ]
  },
  numbering:{config:[
    {reference:"bullets",levels:[{level:0,format:LevelFormat.BULLET,text:"\u2022",alignment:AlignmentType.LEFT,style:{paragraph:{indent:{left:720,hanging:360}}}}]},
    {reference:"sub",    levels:[{level:0,format:LevelFormat.BULLET,text:"\u25E6",alignment:AlignmentType.LEFT,style:{paragraph:{indent:{left:1080,hanging:360}}}}]},
    {reference:"nums",   levels:[{level:0,format:LevelFormat.DECIMAL,text:"%1.",alignment:AlignmentType.LEFT,style:{paragraph:{indent:{left:720,hanging:360}}}}]},
  ]},
  sections:[{
    properties:{page:{size:{width:11906,height:16838},margin:{top:1440,right:1320,bottom:1440,left:1320}}},
    headers:{default:new Header({children:[new Paragraph({
      border:{bottom:{style:BorderStyle.SINGLE,size:4,color:RED,space:4}},
      children:[new TextRun({text:"P-FORCE  ",font:"Arial",size:18,bold:true,color:RED}),
                new TextRun({text:"— Modello ad Oggetti  v1.0",font:"Arial",size:18,color:GRAY})]
    })]})},
    footers:{default:new Footer({children:[new Paragraph({
      border:{top:{style:BorderStyle.SINGLE,size:2,color:BORDER,space:4}},
      tabStops:[{type:TabStopType.RIGHT,position:TabStopPosition.MAX}],
      children:[new TextRun({text:"Progetto Universitario  2024/2025",font:"Arial",size:16,color:GRAY}),
                new TextRun({text:"\t"}),
                new TextRun({text:"OOP · UML · Design Patterns",font:"Arial",size:16,color:GRAY})]
    })]})},
    children:[
      // COVER
      ...sp(6),
      new Paragraph({alignment:AlignmentType.CENTER,children:[new TextRun({text:"P-FORCE",font:"Arial",size:72,bold:true,color:RED})]}),
      new Paragraph({alignment:AlignmentType.CENTER,children:[new TextRun({text:"Digital Gym Platform",font:"Arial",size:36,color:GRAY})]}),
      ...sp(1),
      new Paragraph({alignment:AlignmentType.CENTER,border:{bottom:{style:BorderStyle.SINGLE,size:6,color:RED,space:4}},children:[new TextRun({text:"",size:20})]}),
      ...sp(2),
      new Paragraph({alignment:AlignmentType.CENTER,children:[new TextRun({text:"MODELLO AD OGGETTI",font:"Arial",size:40,bold:true,color:DARK})]}),
      new Paragraph({alignment:AlignmentType.CENTER,children:[new TextRun({text:"Diagramma UML · Classi · Attributi · Metodi · Relazioni",font:"Arial",size:24,color:GRAY})]}),
      ...sp(4),
      new Paragraph({alignment:AlignmentType.CENTER,children:[new TextRun({text:"Progetto Universitario  •  Anno Accademico 2024/2025",font:"Arial",size:20,color:GRAY})]}),
      new Paragraph({alignment:AlignmentType.CENTER,children:[new TextRun({text:"Tecnologie: C++ · OOP · Ereditarietà · Polimorfismo · Interfacce",font:"Arial",size:20,color:GRAY})]}),
      new Paragraph({children:[new PageBreak()]}),

      // ── 1. PANORAMICA ──────────────────────────────────────────────────
      h1("1.  Panoramica del Modello"),
      pp("Il modello ad oggetti di P-Force è organizzato attorno a una gerarchia di utenti con radice astratta, arricchita da interfacce comportamentali e da un set di classi di dominio che modellano fitness e nutrizione. Il design applica sistematicamente i sei principi fondamentali dell'OOP."),
      ...sp(1),
      noteBox("Filosofia:", "Ogni classe ha una sola responsabilità (SRP). Le interfacce separano i contratti dalle implementazioni (ISP). La gerarchia è aperta all'estensione e chiusa alla modifica (OCP)."),
      ...sp(1),
      classTable,
      new Paragraph({children:[new PageBreak()]}),

      // ── 2. PRINCIPI OOP ───────────────────────────────────────────────
      h1("2.  Principi OOP Applicati"),
      oopTable,
      new Paragraph({children:[new PageBreak()]}),

      // ── 3. UML ────────────────────────────────────────────────────────
      h1("3.  Diagramma UML Testuale"),
      pp("Il diagramma seguente illustra l'intera gerarchia di classi, le interfacce, le relazioni di composizione/aggregazione e le associazioni principali. Notazione UML standard con simboli ASCII."),
      ...sp(1),
      ...umlLines.map(mono),
      new Paragraph({children:[new PageBreak()]}),

      // ── 4. GERARCHIA UTENTI ───────────────────────────────────────────
      h1("4.  Gerarchia degli Utenti"),
      h2("4.1  Utente  (abstract class)"),
      noteBox("Ruolo:", "Classe base astratta. Definisce il contratto minimo per tutti gli attori del sistema. Non è istanziabile direttamente. Implementa IAuthenticable."),
      ...sp(1),
      umlClass("Utente", "abstract class",
        ["- id             : int",
         "- nome           : string",
         "- cognome        : string",
         "- email          : string",
         "- passwordHash   : string",
         "- ruolo          : RuoloEnum  {cliente|trainer|nutrizionista|admin}",
         "- attivo         : bool",
         "- dataRegistr.   : DateTime",
         "- ultimoAccesso  : DateTime"],
        ["+ getId() : int",
         "+ getNomeCompleto() : string",
         "+ getEmail() : string",
         "+ getRuolo() : RuoloEnum",
         "+ isAttivo() : bool",
         "+ setNome(nome, cognome) : void",
         "+ setEmail(email) : void",
         "+ login(email, pwd) : bool            // IAuthenticable",
         "+ logout() : void                     // IAuthenticable",
         "+ changePassword(old, new) : bool     // IAuthenticable",
         "+ getDashboard() : DashboardData = 0  // pure virtual",
         "# verificaPassword(input) : bool      // protected"],
        DARK, 9026),
      ...sp(2),

      h2("4.2  Cliente"),
      noteBox("Ruolo:", "Fruitore della piattaforma. Accede ai contenuti assegnati, traccia le proprie sessioni di allenamento e monitora i progressi nel tempo. Implementa IMonitorable."),
      ...sp(1),
      umlClass("Cliente", "class",
        ["- profilo          : unique_ptr<ProfiloCliente>",
         "- progressi        : vector<Progresso>",
         "- sessioni         : vector<Sessione>",
         "- assegnazioni     : vector<AssegnazioneProgramma>",
         "- assegnazioniPiano: vector<AssegnazionePiano>",
         "- feedback         : vector<Feedback>"],
        ["+ getProfilo() : ProfiloCliente&",
         "+ getProgressi() : vector<Progresso>    // IMonitorable",
         "+ getStorico() : vector<Sessione>        // IMonitorable",
         "+ getDashboard() : DashboardData         // override",
         "+ getAderenzaSettimanale() : float        // IMonitorable",
         "+ avviaSessione(assegnId) : Sessione",
         "+ completaSessione(sessId, dati) : void",
         "+ aggiungiProgresso(p) : void",
         "+ lasciaFeedback(targetId, voto, testo) : Feedback",
         "+ getProgrammiAssegnati() : vector<ProgrammaAllenamento>",
         "+ getPianiAssegnati() : vector<PianoNutrizionale>"],
        BLUE, 9026),
      ...sp(2),

      h2("4.3  Trainer"),
      noteBox("Ruolo:", "Professionista del fitness. Crea e gestisce la libreria esercizi e i programmi di allenamento. Assegna programmi ai clienti e ne monitora i progressi. Implementa IContentCreator."),
      ...sp(1),
      umlClass("Trainer", "class",
        ["- programmi     : vector<ProgrammaAllenamento>",
         "- clientiAsseg. : vector<Cliente*>"],
        ["+ getDashboard() : DashboardData         // override",
         "+ creaProgramma(titolo, obj, livello) : ProgrammaAllenamento  // IContentCreator",
         "+ modificaProgramma(id, dati) : bool     // IContentCreator",
         "+ eliminaProgramma(id) : bool            // IContentCreator",
         "+ aggiungiEsercizio(lib, dati) : Esercizio",
         "+ assegnaProgramma(clienteId, progId, dataInizio) : AssegnazioneProgramma  // IContentCreator",
         "+ getClientiAssegnati() : vector<Cliente*>",
         "+ getProgressiCliente(clienteId) : vector<Progresso>",
         "+ getAderenzaCliente(clienteId) : AderenzaReport",
         "+ getProgrammi() : vector<ProgrammaAllenamento>"],
        BLUE, 9026),
      ...sp(2),

      h2("4.4  Nutrizionista"),
      noteBox("Ruolo:", "Esperto di nutrizione. Crea piani alimentari strutturati e consigli giornalieri personalizzati. Assegna i piani ai clienti e monitora l'aderenza. Implementa IContentCreator."),
      ...sp(1),
      umlClass("Nutrizionista", "class",
        ["- piani         : vector<PianoNutrizionale>",
         "- clientiAsseg. : vector<Cliente*>"],
        ["+ getDashboard() : DashboardData         // override",
         "+ creaPiano(titolo, kcal) : PianoNutrizionale  // IContentCreator",
         "+ modificaPiano(id, dati) : bool         // IContentCreator",
         "+ eliminaPiano(id) : bool                // IContentCreator",
         "+ aggiungiPasto(pianoId, nome, ordine) : Pasto",
         "+ aggiungiAlimentoPasto(pastoId, alimentoId, grammi) : AlimentoPasto",
         "+ assegnaPiano(clienteId, pianoId, dataInizio) : AssegnazionePiano  // IContentCreator",
         "+ inviaConsiglio(clienteId, testo, cat) : ConsiglioGiornaliero",
         "+ getAderenzaCliente(clienteId) : AderenzaReport",
         "+ getPiani() : vector<PianoNutrizionale>"],
        BLUE, 9026),
      ...sp(2),

      h2("4.5  Admin"),
      noteBox("Ruolo:", "Amministratore di sistema. Gestisce utenti, ruoli e configurazione della piattaforma. Ha accesso ai log di sistema e alle statistiche globali."),
      ...sp(1),
      umlClass("Admin", "class",
        ["- livelloPrivilegio : int",
         "- logFile           : string"],
        ["+ getDashboard() : DashboardData         // override",
         "+ getUtenti(filtro?) : vector<Utente*>",
         "+ disabilitaAccount(userId) : bool",
         "+ abilitaAccount(userId) : bool",
         "+ cambiaRuolo(userId, ruolo) : bool",
         "+ visualizzaLog() : vector<LogEntry>",
         "+ getStatisticheGlobali() : StatReport",
         "+ backupDatabase(path) : bool",
         "+ resetPassword(userId) : string         // genera temp password"],
        BLUE, 9026),
      new Paragraph({children:[new PageBreak()]}),

      // ── 5. CLASSI DOMINIO FITNESS ─────────────────────────────────────
      h1("5.  Classi di Dominio — Fitness"),

      h2("5.1  ProgrammaAllenamento"),
      umlClass("ProgrammaAllenamento", "class",
        ["- id               : int",
         "- titolo           : string",
         "- descrizione      : string",
         "- obiettivo        : Obiettivo",
         "- livello          : LivelloEnum  {principiante|intermedio|avanzato}",
         "- durataSettimane  : int",
         "- sessioniSettimana: int",
         "- trainer          : Trainer&",
         "- esercizi         : vector<ProgrammaEsercizio>   // composizione",
         "- pubblico         : bool",
         "- dataCreazione    : DateTime",
         "- dataModifica     : DateTime"],
        ["+ aggiungiEsercizio(ese, settimana, giorno, serie, rip) : void",
         "+ rimuoviEsercizio(eseId, settimana, giorno) : bool",
         "+ getEserciziGiorno(settimana, giorno) : vector<ProgrammaEsercizio>",
         "+ calcolaVolumeSettimanale() : int",
         "+ isDisponibile() : bool",
         "+ toDTO() : ProgrammaDTO",
         "+ getTrainer() : Trainer&",
         "+ ispubblico() : bool"],
        RED, 9026),
      ...sp(1),

      h2("5.2  Esercizio  e  ProgrammaEsercizio"),
      umlClass("Esercizio", "class",
        ["- id          : int",
         "- nome        : string",
         "- descrizione : string",
         "- categoria   : CategoriaEsercizio",
         "- muscoli     : vector<EsercizioMuscolo>   // associazione N:M",
         "- videoLink   : string",
         "- immagineUrl : string",
         "- creatore    : Trainer*"],
        ["+ getNome() : string",
         "+ getMuscoli() : vector<Muscolo>",
         "+ getMuscoli(tipo) : vector<Muscolo>  // primario o secondario",
         "+ getCategoria() : CategoriaEsercizio",
         "+ hasVideo() : bool",
         "+ toDTO() : EsercizioDTO"],
        RED, 9026),
      ...sp(1),
      umlClass("ProgrammaEsercizio", "class",
        ["- idProgramma  : int",
         "- esercizio    : Esercizio&",
         "- settimana    : int",
         "- giorno       : int   {1-7}",
         "- ordine       : int",
         "- serie        : int",
         "- ripetizioni  : optional<int>",
         "- durataSec    : optional<int>",
         "- pesoKg       : optional<float>",
         "- riposoSec    : int"],
        ["+ getEsercizio() : Esercizio&",
         "+ isAMRAP() : bool",
         "+ isATempo() : bool",
         "+ getVolumeStimato() : int",
         "+ toDTO() : ProgrammaEsercizioDTO"],
        ORANGE, 9026),
      ...sp(1),

      h2("5.3  Sessione  e  SesioneEsercizio"),
      umlClass("Sessione", "class",
        ["- id              : int",
         "- cliente         : Cliente&",
         "- assegnazione    : AssegnazioneProgramma*",
         "- dataInizio      : DateTime",
         "- dataFine        : optional<DateTime>",
         "- durataSec       : int",
         "- calorieStimate  : float",
         "- stato           : StatoSessioneEnum  {in_corso|completata|interrotta}",
         "- esercizi        : vector<SesioneEsercizio>   // composizione",
         "- noteCliente     : string"],
        ["+ avvia() : void",
         "+ completa() : void",
         "+ interrompi() : void",
         "+ aggiungiEsercizioEseguito(ese, serie, rip, peso) : void",
         "+ getDurataSec() : int",
         "+ getCalorieStimate() : float",
         "+ isCompletata() : bool",
         "+ getPercentualeCompletamento() : float",
         "+ toDTO() : SessioneDTO"],
        GREEN, 9026),
      new Paragraph({children:[new PageBreak()]}),

      // ── 6. CLASSI DOMINIO NUTRIZIONE ──────────────────────────────────
      h1("6.  Classi di Dominio — Nutrizione"),

      h2("6.1  PianoNutrizionale"),
      umlClass("PianoNutrizionale", "class",
        ["- id               : int",
         "- titolo           : string",
         "- descrizione      : string",
         "- kcalGiornaliere  : float",
         "- nutrizionista    : Nutrizionista&",
         "- pasti            : vector<Pasto>   // composizione",
         "- pubblico         : bool",
         "- dataCreazione    : DateTime"],
        ["+ aggiungiPasto(nome, ordine) : Pasto&",
         "+ rimuoviPasto(pastoId) : bool",
         "+ getKcalTotali() : float",
         "+ getMacronutrienti() : MacroReport",
         "+ getPasti() : vector<Pasto>&",
         "+ isCompleto() : bool",
         "+ toDTO() : PianoDTO"],
        PURPLE, 9026),
      ...sp(1),

      h2("6.2  Pasto  e  AlimentoPasto"),
      umlClass("Pasto", "class",
        ["- id             : int",
         "- piano          : PianoNutrizionale&",
         "- nome           : string   {Colazione|Pranzo|Cena|Spuntino}",
         "- ordine         : int",
         "- orarioSuggerito: optional<string>",
         "- alimenti       : vector<AlimentoPasto>   // composizione"],
        ["+ aggiungiAlimento(alimento, grammi) : AlimentoPasto&",
         "+ rimuoviAlimento(alimentoId) : bool",
         "+ getKcal() : float",
         "+ getMacronutrienti() : MacroReport",
         "+ toDTO() : PastoDTO"],
        PURPLE, 9026),
      ...sp(1),
      umlClass("Alimento", "class",
        ["- id           : int",
         "- nome         : string",
         "- kcalPer100g  : float",
         "- proteineG    : float",
         "- carboidratiG : float",
         "- grassiG      : float",
         "- fibreG       : float",
         "- fonte        : string"],
        ["+ getKcalPerGrammi(grammi) : float",
         "+ getProteinePerGrammi(grammi) : float",
         "+ getCarboidratiPerGrammi(grammi) : float",
         "+ getGrassiPerGrammi(grammi) : float",
         "+ toDTO() : AlimentoDTO"],
        ORANGE, 9026),
      new Paragraph({children:[new PageBreak()]}),

      // ── 7. CLASSI TRASVERSALI ─────────────────────────────────────────
      h1("7.  Classi Trasversali"),

      h2("7.1  Interfacce"),
      umlClass("IAuthenticable", "interface",
        [],
        ["+ login(email : string, pwd : string) : bool",
         "+ logout() : void",
         "+ changePassword(old : string, new : string) : bool",
         "+ isSessioneValida() : bool"],
        PURPLE, 9026),
      ...sp(1),
      umlClass("IMonitorable", "interface",
        [],
        ["+ getProgressi() : vector<Progresso>",
         "+ getStorico() : vector<Sessione>",
         "+ getDashboard() : DashboardData",
         "+ getAderenza() : float",
         "+ getAderenzaSettimanale() : float"],
        PURPLE, 9026),
      ...sp(1),
      umlClass("IContentCreator", "interface",
        [],
        ["+ creaContenuto(dati) : Contenuto*",
         "+ modificaContenuto(id, dati) : bool",
         "+ eliminaContenuto(id) : bool",
         "+ assegnaContenuto(clienteId, contentId, dataInizio) : Assegnazione*"],
        PURPLE, 9026),
      ...sp(2),

      h2("7.2  Feedback  e  AssegnazioneProgramma"),
      umlClass("Feedback", "class",
        ["- id          : int",
         "- cliente     : Cliente&",
         "- targetType  : TargetEnum  {programma|piano}",
         "- targetId    : int",
         "- voto        : int   {1-5}",
         "- commento    : string",
         "- dataFeedback: DateTime"],
        ["+ getVoto() : int",
         "+ getCommento() : string",
         "+ isProgramma() : bool",
         "+ isPiano() : bool",
         "+ toDTO() : FeedbackDTO"],
        GREEN, 9026),
      ...sp(1),
      umlClass("AssegnazioneProgramma", "class",
        ["- id          : int",
         "- programma   : ProgrammaAllenamento&",
         "- cliente     : Cliente&",
         "- trainer     : Trainer&",
         "- dataInizio  : Date",
         "- dataFine    : optional<Date>",
         "- stato       : StatoEnum  {attivo|completato|sospeso|annullato}",
         "- note        : string"],
        ["+ attiva() : void",
         "+ completa() : void",
         "+ sospendi() : void",
         "+ annulla() : void",
         "+ isAttiva() : bool",
         "+ getDurataGiorni() : int",
         "+ toDTO() : AssegnazioneDTO"],
        GREEN, 9026),
      new Paragraph({children:[new PageBreak()]}),

      // ── 8. RELAZIONI ──────────────────────────────────────────────────
      h1("8.  Mappa delle Relazioni"),
      relTable,
      ...sp(1),

      // ── 9. PATTERN E NOTE IMPLEMENTATIVE ─────────────────────────────
      h1("9.  Note di Implementazione C++"),
      h2("9.1  Gerarchia e Polimorfismo"),
      bl("Utente è una classe astratta con getDashboard() = 0. Il Controller riceve Utente* e chiama getDashboard() senza conoscere il tipo concreto."),
      bl("Le sottoclassi override getDashboard() restituendo strutture DashboardData diverse per contenuto ma compatibili per tipo."),
      bl("Le interfacce IAuthenticable, IMonitorable, IContentCreator sono classi astratte pure in C++ (tutti i metodi = 0)."),
      ...sp(1),
      h2("9.2  Ownership e Smart Pointer"),
      bl("unique_ptr<ProfiloCliente> in Cliente: proprietà esclusiva, distruzione automatica."),
      bl("vector<ProgrammaEsercizio> in ProgrammaAllenamento: composizione, gli elementi non esistono fuori dal programma."),
      bl("vector<Cliente*> in Trainer: aggregazione con puntatore non-owning; il Trainer osserva i clienti senza possederli."),
      bl("shared_ptr<Esercizio> nelle librerie: un esercizio può essere referenziato da più programmi (ownership condivisa)."),
      ...sp(1),
      h2("9.3  DAO e Serializzazione"),
      bl("Ogni classe espone un metodo toDTO() che ritorna una struttura POD serializzabile. Il DAO usa i DTO per le query parametrizzate."),
      bl("La ricostruzione da DB avviene tramite factory static: Cliente Cliente::fromRow(sqlite3_stmt*)."),
      bl("Il layer DAO (DatabaseManager) è l'unico punto di contatto con SQLite: nessuna classe di dominio include sqlite3.h."),
      ...sp(2),
      noteBox("Best practice:", "Nessuna classe di dominio dipende da SQLite. Tutta la persistenza passa per il DAO. Questo permette di sostituire SQLite con un backend REST senza toccare il modello."),
    ]
  }]
});

Packer.toBuffer(doc).then(buf=>{
  fs.writeFileSync("/mnt/user-data/outputs/P-Force_OOP_Model_v1.0.docx", buf);
  console.log("OK");
}).catch(e=>{console.error(e);process.exit(1);});
