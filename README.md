# QR Atelier

Aplicație full-stack pentru generarea codurilor QR și păstrarea unui istoric recent.
Backend-ul și interfața sunt servite de un server C++17; PostgreSQL rulează într-un
container separat.

## Pornire

Ai nevoie de Docker și Docker Compose. Din directorul proiectului rulează:

```powershell
docker compose up --build
```

Deschide [http://localhost:8080](http://localhost:8080). Pentru oprire, folosește
`Ctrl+C`, apoi `docker compose down`. Datele bazei rămân în volumul `postgres_data`.

Parola din `compose.yaml` este doar pentru dezvoltare locală. Într-un mediu de
producție, înlocuiește-o cu un secret și adaugă autentificare și TLS.

## Expirarea codurilor

La generare poți alege 1, 3, 5, 7 zile sau „Întotdeauna”. Interfața afișează
numărătoarea inversă și marchează termenul în istoric, dar toate codurile QR noi
encodează direct destinația. Prin urmare, codurile cu termen limită vor continua
să funcționeze la scanare și după expirare. Domeniile introduse fără schemă,
precum `google.com`, sunt tratate ca `https://google.com`.

O expirare care blochează efectiv scanarea necesită un link intermediar, deci QR-ul
va deschide întâi domeniul aplicației. Codurile QR vechi care conțin deja un link
intermediar nu se modifică; regenerarea lor din istoric produce acum QR-uri directe.

## API

- `GET /api/health` — verifică disponibilitatea bazei de date.
- `GET /api/qr` — listează ultimele 50 de coduri.
- `GET /api/qr/{id}` — recuperează conținutul și imaginea SVG pentru un cod.
- `POST /api/qr` — generează și salvează un cod; corp JSON:
  `{"content":"https://exemplu.ro","expiration_days":3}`. Folosește `null` pentru
  valabilitate permanentă.
- `GET /q/{token}` — endpoint pentru codurile dinamice generate de versiunile
  anterioare; QR-urile noi nu folosesc acest endpoint.

Textul introdus poate avea cel mult 2048 de octeți. Tabelul bazei de date este creat
automat la pornirea backend-ului.
