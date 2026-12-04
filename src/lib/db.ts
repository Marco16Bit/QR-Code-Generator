import { Pool } from "pg";

const globalForPostgres = globalThis as typeof globalThis & {
  qrPool?: Pool;
  qrSchemaPromise?: Promise<void>;
};

export const pool =
  globalForPostgres.qrPool ??
  new Pool({
    host: process.env.PGHOST ?? "localhost",
    port: Number(process.env.PGPORT ?? 5432),
    database: process.env.PGDATABASE ?? "qrcode",
    user: process.env.PGUSER ?? "qrcode",
    password: process.env.PGPASSWORD ?? "qrcode_dev_password",
    connectionTimeoutMillis: 5000,
    max: 10,
  });

globalForPostgres.qrPool = pool;

async function initializeSchema() {
  const statements = [
    `CREATE TABLE IF NOT EXISTS qr_codes (
      id BIGSERIAL PRIMARY KEY,
      content TEXT NOT NULL,
      created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
      token UUID NOT NULL DEFAULT gen_random_uuid(),
      expires_at TIMESTAMPTZ
    )`,
    "ALTER TABLE qr_codes ADD COLUMN IF NOT EXISTS token UUID",
    "ALTER TABLE qr_codes ADD COLUMN IF NOT EXISTS expires_at TIMESTAMPTZ",
    "UPDATE qr_codes SET token = gen_random_uuid() WHERE token IS NULL",
    "ALTER TABLE qr_codes ALTER COLUMN token SET DEFAULT gen_random_uuid()",
    "ALTER TABLE qr_codes ALTER COLUMN token SET NOT NULL",
    "CREATE UNIQUE INDEX IF NOT EXISTS qr_codes_token_idx ON qr_codes (token)",
  ];

  for (const statement of statements) {
    await pool.query(statement);
  }
}

export async function ensureSchema() {
  if (!globalForPostgres.qrSchemaPromise) {
    globalForPostgres.qrSchemaPromise = initializeSchema().catch((error: unknown) => {
      globalForPostgres.qrSchemaPromise = undefined;
      throw error;
    });
  }
  await globalForPostgres.qrSchemaPromise;
}
