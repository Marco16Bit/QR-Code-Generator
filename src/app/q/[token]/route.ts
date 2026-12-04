import { NextResponse } from "next/server";
import { ensureSchema, pool } from "@/lib/db";
import { normalizeDestinationUrl } from "@/lib/qr";

export const runtime = "nodejs";

interface RouteContext {
  params: Promise<{ token: string }>;
}

interface TokenRow {
  content: string;
  expired: boolean;
}

function escapeHtml(value: string): string {
  return value.replace(/[&<>"']/g, (character) => {
    const entities: Record<string, string> = {
      "&": "&amp;",
      "<": "&lt;",
      ">": "&gt;",
      '"': "&quot;",
      "'": "&#39;",
    };
    return entities[character];
  });
}

export async function GET(_request: Request, { params }: RouteContext) {
  const { token } = await params;
  if (!/^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i.test(token)) {
    return new NextResponse("Cod QR inexistent.", { status: 404 });
  }

  try {
    await ensureSchema();
    const result = await pool.query<TokenRow>(
      `SELECT
        content,
        expires_at IS NOT NULL AND expires_at <= NOW() AS expired
      FROM qr_codes
      WHERE token = $1::uuid`,
      [token],
    );
    const item = result.rows[0];
    if (!item) {
      return new NextResponse("Cod QR inexistent.", { status: 404 });
    }
    if (item.expired) {
      return new NextResponse(
        "<!doctype html><html lang=\"ro\"><meta charset=\"utf-8\"><title>Cod QR expirat</title><h1>Acest cod QR a expirat</h1></html>",
        {
          status: 410,
          headers: {
            "Content-Type": "text/html; charset=utf-8",
            "Cache-Control": "no-store",
          },
        },
      );
    }

    const destination = normalizeDestinationUrl(item.content);
    if (destination) {
      return NextResponse.redirect(destination, {
        status: 302,
        headers: { "Cache-Control": "no-store" },
      });
    }

    return new NextResponse(
      `<!doctype html><html lang="ro"><meta charset="utf-8"><title>Conținut QR</title><main><h1>Conținutul codului QR</h1><p>${escapeHtml(item.content)}</p></main></html>`,
      {
        headers: {
          "Content-Type": "text/html; charset=utf-8",
          "Cache-Control": "no-store",
          "X-Content-Type-Options": "nosniff",
        },
      },
    );
  } catch (error) {
    console.error("Could not resolve legacy QR link:", error);
    return new NextResponse("Eroare internă.", { status: 500 });
  }
}
