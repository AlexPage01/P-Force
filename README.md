# P-Force 🏋️‍♂️

P-Force è una piattaforma software dedicata alla gestione intelligente di programmi di allenamento e piani alimentari.  
Il progetto nasce con l’obiettivo di digitalizzare e semplificare la relazione tra professionisti del fitness (trainer, nutrizionisti) e utenti finali.

---

## 🚀 Obiettivo del progetto

L’obiettivo principale di P-Force è fornire un sistema completo per:

- Gestione utenti con ruoli differenziati
- Assegnazione di diete personalizzate
- Creazione e gestione di schede di allenamento
- Monitoraggio dei progressi dell’utente
- Interazione tra professionisti e clienti

---

## 🧠 Funzionalità principali

- Sistema di autenticazione (login/registrazione)
- Gestione ruoli:
  - Cliente
  - Professionista (Trainer / Nutrizionista)
- Profilo utente personalizzabile
- Assegnazione di programmi alimentari
- Assegnazione schede di allenamento
- Dashboard dedicata per ogni tipo di utente
- Database locale SQLite

---

## 🛠️ Tech Stack

- C++
- Qt6 (GUI)
- CMake (build system)
- SQLite (database)
- Git & GitHub (version control)

---

## 🧱 Architettura

Il progetto segue un’architettura modulare basata su MVC:

- **Models** → gestione dati e logica
- **Views (GUI)** → interfaccia utente Qt
- **Controllers/Services** → logica applicativa

---

## 📁 Struttura progetto
P-Force/
│
├── src/ # codice sorgente principale
├── gui/ # interfaccia grafica Qt
├── models/ # modelli dati
├── services/ # logica applicativa
├── database/ # gestione SQLite
├── tests/ # test
├── tools/ # strumenti di supporto
├── docs/ # documentazione
└── build/ # build CMake (non versionata)

---

## 🎯 Stato del progetto

Il progetto è attualmente in fase di sviluppo attivo.  
Sono già implementate le basi del sistema (login, struttura MVC, gestione database) e si sta procedendo con l’espansione delle funzionalità.

---

## 👨‍💻 Autore

Alex Page01  
Progetto universitario – P-Force