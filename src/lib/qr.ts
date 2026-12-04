import QRCode from "qrcode";

export function normalizeDestinationUrl(value: string): string | null {
  if (/^https?:\/\//i.test(value) && !/[\u0000-\u001f\u007f]/.test(value)) {
    return value;
  }
  if (
    value.length === 0 ||
    value.includes("://") ||
    /[\s\u0000-\u001f\u007f]/.test(value)
  ) {
    return null;
  }

  const authorityEnd = value.search(/[/?#]/);
  const authority = authorityEnd === -1 ? value : value.slice(0, authorityEnd);
  if (
    !authority.includes(".") ||
    authority.startsWith(".") ||
    authority.endsWith(".") ||
    authority.includes("..") ||
    !/^[a-z0-9.:-]+$/i.test(authority)
  ) {
    return null;
  }

  return `https://${value}`;
}

export async function makeQrSvg(payload: string): Promise<string> {
  return QRCode.toString(payload, {
    type: "svg",
    errorCorrectionLevel: "M",
    margin: 4,
  });
}
