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
