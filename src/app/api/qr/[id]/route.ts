import { NextResponse } from "next/server";
import { ensureSchema, pool } from "@/lib/db";
import { makeQrSvg, normalizeDestinationUrl } from "@/lib/qr";

export const runtime = "nodejs";

interface QrRow {
  id: string;
  content: string;
  expires_at: string | null;
}

interface RouteContext {
  params: Promise<{ id: string }>;
}

export async function GET(_request: Request, { params }: RouteContext) {
  const { id } = await params;
  if (!/^[0-9]{1,19}$/.test(id)) {
    return NextResponse.json({ error: "Codul QR nu a fost găsit." }, { status: 404 });
  }

  try {
    await ensureSchema();
    const result = await pool.query<QrRow>(
      `SELECT
        id::text AS id,
        content,
        CASE WHEN expires_at IS NULL THEN NULL ELSE
          to_char(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"')
        END AS expires_at
      FROM qr_codes
      WHERE id = $1`,
      [id],
    );
    const item = result.rows[0];
    if (!item) {
      return NextResponse.json({ error: "Codul QR nu a fost găsit." }, { status: 404 });
    }

    const qrTarget = normalizeDestinationUrl(item.content) ?? item.content;
    const qrSvg = await makeQrSvg(qrTarget);
    return NextResponse.json({ ...item, qr_target: qrTarget, qr_svg: qrSvg });
  } catch (error) {
    console.error("Could not retrieve QR code:", error);
    return NextResponse.json(
      { error: "Codul QR nu a putut fi încărcat." },
      { status: 500 },
    );
  }
}
