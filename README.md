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

## API

- `GET /api/health` — verifică disponibilitatea bazei de date.
- `GET /api/qr` — listează ultimele 50 de coduri.
- `GET /api/qr/{id}` — recuperează conținutul și imaginea SVG pentru un cod.
- `POST /api/qr` — generează și salvează un cod; corp JSON: `{"content":"https://exemplu.ro"}`.

Textul introdus poate avea cel mult 2048 de octeți. Tabelul bazei de date este creat
automat la pornirea backend-ului.
