# QR Atelier

Aplicație full-stack pentru generarea codurilor QR și păstrarea unui istoric recent.
Interfața existentă este servită de Next.js, API-ul este implementat cu Route Handlers
Next.js, iar PostgreSQL rulează într-un container separat.

## Pornire cu Docker

Ai nevoie de Docker și Docker Compose. Din directorul proiectului rulează:

```powershell
docker compose up --build
```

Deschide [http://localhost:8080](http://localhost:8080). Pentru oprire, folosește
`Ctrl+C`, apoi `docker compose down`. Datele bazei rămân în volumul `postgres_data`.

Parola din `compose.yaml` este doar pentru dezvoltare locală. Într-un mediu de
producție, înlocuiește-o cu un secret și adaugă autentificare și TLS.

## Deployment automat pe un VPS

Workflow-ul [deploy.yml](./.github/workflows/deploy.yml) rulează la push pe `main`
sau manual din GitHub Actions. Face build și type-check, se conectează prin SSH la VPS,
rulează `git pull --ff-only origin main`, apoi `docker compose up`. Nu șterge volumul
PostgreSQL. Cheile private nu trebuie comise în repository.

VPS-ul trebuie să aibă Git, Docker Engine și Docker Compose v2.20+. Workflow-ul se
conectează ca utilizatorul `ubuntu`. Compose trebuie să fie disponibil pentru acesta
sau prin `sudo -n`; clonează repository-ul în directorul folosit de workflow, de exemplu.
Utilizatorul trebuie să poată rula comenzile `sudo -n` folosite de workflow fără prompt
de parolă.

```sh
git clone https://github.com/Marco16Bit/QR-Code-Generator.git /opt/qr-code-generator
```

Înainte de `git pull`, workflow-ul schimbă proprietarul directorului de deployment în
`ubuntu`, astfel încât Git să poată scrie în `.git/FETCH_HEAD` și actualiza fișierele.

Pentru un repository privat, configurează pentru utilizatorul `ubuntu` o cheie SSH
read-only ca deploy key în GitHub, apoi clonează folosind URL-ul SSH. Această cheie
VPS→GitHub este separată de cheia GitHub Actions→VPS din secrets.

Fișierul `.env` este opțional. Fără el, Compose folosește parola locală implicită
`qrcode_dev_password`; aceasta nu este potrivită pentru un deployment expus public.
Pentru o bază de date nouă, creează înainte de primul deployment un `.env` cu parolă
aleatorie:

```sh
cd /opt/qr-code-generator
printf 'POSTGRES_DB=qrcode\nPOSTGRES_USER=qrcode\nPOSTGRES_PASSWORD=%s\n' "$(openssl rand -hex 32)" > .env
chmod 600 .env
```

Workflow-ul nu suprascrie `.env`. Păstrează același `POSTGRES_PASSWORD` pentru un volum
de bază de date deja inițializat; schimbarea variabilei nu rotește automat parola din
PostgreSQL.

Generează o cheie SSH dedicată pentru GitHub Actions. În PowerShell:

```powershell
New-Item -ItemType Directory -Force "$env:USERPROFILE\.ssh" | Out-Null
ssh-keygen -t ed25519 -C "github-actions-qr-deploy" -f "$env:USERPROFILE\.ssh\qr-atelier-deploy"
Get-Content "$env:USERPROFILE\.ssh\qr-atelier-deploy.pub" | ssh ubuntu@server "umask 077; mkdir -p ~/.ssh; cat >> ~/.ssh/authorized_keys"
```

Înlocuiește `server` cu domeniul sau IP-ul VPS-ului. Lasă parola cheii goală la prompt
pentru ca runner-ul automat să o poată folosi fără intervenție. Adaugă cheia publică
doar în `/home/ubuntu/.ssh/authorized_keys` pe VPS; nu folosi cheia privată existentă
`lab-ssh.pem`.

Adaugă **doar cheia privată** `qr-atelier-deploy` ca secret în
**GitHub → Settings → Secrets and variables → Actions**. Nu o comite și nu o trimite
în conversații. Adaugă următoarele repository secrets:

- `DEPLOY_SSH_HOST` — domeniul sau adresa IPv4 a VPS-ului.
- `DEPLOY_SSH_PRIVATE_KEY` — cheia privată dedicată, în format OpenSSH.
- `DEPLOY_PATH` — calea absolută a directorului, de exemplu `/opt/qr-code-generator`.
- `DEPLOY_SSH_PORT` — opțional; implicit `22`.

Nu este necesar un secret `known_hosts`: GitHub Actions folosește `accept-new` și
acceptă cheia la prima conectare din fiecare runner. Prima cheie nu este verificată
independent; pentru protecție mai strictă, fixeaz-o manual.

Workflow-ul expune aplicația pe portul `8080`. Pentru un domeniu public configurează
DNS-ul și un reverse proxy cu HTTPS pe VPS.

## Expirarea codurilor

La generare poți alege 1, 3, 5, 7 zile sau „Întotdeauna”. Interfața afișează
numărătoarea inversă și marchează termenul în istoric, dar codurile encodează direct
destinația și continuă să funcționeze la scanare și după expirare. Domeniile fără
schemă, precum `google.com`, sunt tratate ca `https://google.com`.

## API

- `GET /api/health` — verifică disponibilitatea bazei de date.
- `GET /api/qr` — listează ultimele 50 de coduri.
- `GET /api/qr/{id}` — recuperează conținutul și imaginea SVG pentru un cod.
- `POST /api/qr` — generează și salvează un cod; corp JSON:
  `{"content":"https://exemplu.ro","expiration_days":3}`. Folosește `null` pentru
  valabilitate permanentă.
- `GET /q/{token}` — compatibilitate pentru linkurile dinamice generate de versiunea
  C++; codurile noi nu folosesc acest endpoint.

Tabelul bazei de date este creat și migrat automat la prima cerere către API.
