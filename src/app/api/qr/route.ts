import { NextResponse } from "next/server";
import { ensureSchema, pool } from "@/lib/db";
import { makeQrSvg, normalizeDestinationUrl } from "@/lib/qr";

export const runtime = "nodejs";

const maxContentBytes = 2048;
const maxRequestBytes = 16384;

interface QrRow {
  id: string;
  content: string;
  created_at: string;
  expires_at: string | null;
}

export async function GET() {
  try {
    await ensureSchema();
    const result = await pool.query<QrRow>(
      `SELECT
        id::text AS id,
        content,
        created_at::text AS created_at,
        CASE WHEN expires_at IS NULL THEN NULL ELSE
          to_char(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"')
        END AS expires_at
      FROM qr_codes
      ORDER BY created_at DESC, id DESC
      LIMIT 50`,
    );
    return NextResponse.json(result.rows);
  } catch (error) {
    console.error("Could not list QR codes:", error);
    return NextResponse.json(
      { error: "Istoricul nu a putut fi încărcat." },
      { status: 500 },
    );
  }
}

export async function POST(request: Request) {
  const declaredLength = Number(request.headers.get("content-length") ?? 0);
  if (declaredLength > maxRequestBytes) {
    return NextResponse.json({ error: "Cererea este prea mare." }, { status: 413 });
  }

  let rawBody: string;
  try {
    rawBody = await request.text();
  } catch {
    return NextResponse.json(
      { error: "Corpul cererii nu a putut fi citit." },
      { status: 400 },
    );
  }
  if (new TextEncoder().encode(rawBody).length > maxRequestBytes) {
    return NextResponse.json({ error: "Cererea este prea mare." }, { status: 413 });
  }

  let body: unknown;
  try {
    body = JSON.parse(rawBody);
  } catch {
    return NextResponse.json(
      { error: "Corpul cererii trebuie să fie JSON valid." },
      { status: 400 },
    );
  }
  if (typeof body !== "object" || body === null || Array.isArray(body)) {
    return NextResponse.json(
      { error: "Corpul cererii trebuie să fie un obiect JSON." },
      { status: 400 },
    );
  }

  const input = body as { content?: unknown; expiration_days?: unknown };
  if (typeof input.content !== "string") {
    return NextResponse.json(
      { error: "Câmpul «content» este obligatoriu." },
      { status: 400 },
    );
  }

  const content = input.content;
  if (content.includes("\0")) {
    return NextResponse.json(
      { error: "Textul nu poate conține caracterul NUL." },
      { status: 400 },
    );
  }
  if (content.trim().length === 0) {
    return NextResponse.json({ error: "Introdu text sau un URL." }, { status: 400 });
  }
  if (new TextEncoder().encode(content).length > maxContentBytes) {
    return NextResponse.json(
      { error: "Textul trebuie să aibă cel mult 2048 de octeți." },
      { status: 400 },
    );
  }

  let expirationDays: number | null = null;
  if (input.expiration_days !== undefined && input.expiration_days !== null) {
    if (
      typeof input.expiration_days !== "number" ||
      !Number.isInteger(input.expiration_days) ||
      ![1, 3, 5, 7].includes(input.expiration_days)
    ) {
      return NextResponse.json(
        { error: "Perioada trebuie să fie 1, 3, 5 sau 7 zile." },
        { status: 400 },
      );
    }
    expirationDays = input.expiration_days;
  }

  const qrTarget = normalizeDestinationUrl(content) ?? content;
  let qrSvg: string;
  try {
    qrSvg = await makeQrSvg(qrTarget);
  } catch (error) {
    console.error("Could not generate QR code:", error);
    return NextResponse.json(
      { error: "Nu s-a putut genera codul QR pentru acest conținut." },
      { status: 400 },
    );
  }

  try {
    await ensureSchema();
    const result = await pool.query<QrRow>(
      `INSERT INTO qr_codes (content, expires_at)
      VALUES (
        $1,
        CASE WHEN $2::integer IS NULL THEN NULL
          ELSE NOW() + ($2::integer * INTERVAL '1 day')
        END
      )
      RETURNING
        id::text AS id,
        content,
        created_at::text AS created_at,
        CASE WHEN expires_at IS NULL THEN NULL ELSE
          to_char(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"')
        END AS expires_at`,
      [content, expirationDays],
    );

    return NextResponse.json(
      {
        ...result.rows[0],
        qr_target: qrTarget,
        qr_svg: qrSvg,
      },
      { status: 201 },
    );
  } catch (error) {
    console.error("Could not save QR code:", error);
    return NextResponse.json(
      { error: "Codul QR nu a putut fi salvat." },
      { status: 500 },
    );
  }
}
