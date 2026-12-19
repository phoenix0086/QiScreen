export const DEFAULT_RECEIVER_NAME = '栖屏';
export const RECEIVER_NAME_LIMIT = 20;

// Only commit a default when leaving the editor, loading settings or starting the service.
export function committedName(raw: string): string {
  const name = raw.trim().slice(0, RECEIVER_NAME_LIMIT);
  // A legacy value can end in half of a surrogate pair after truncation.
  return name.replace(/[\uD800-\uDBFF]$/, '').trimEnd() || DEFAULT_RECEIVER_NAME;
}

export function nameValidationHint(raw: string): string {
  const name = raw.trim();
  if (!name) return '';
  if (/[.\x00-\x1F\x7F]/.test(name)) return '请去掉英文句点或控制字符';
  // RAOP reserves 13 of the 63 DNS label bytes. Count UTF-8 without allocating
  // a native TextEncoder result on every keystroke, including deletion.
  let bytes = 0;
  for (const symbol of name) {
    const code = symbol.charCodeAt(0);
    bytes += symbol.length === 2 ? 4 : code < 0x80 ? 1 : code < 0x800 ? 2 : 3;
  }
  return bytes > 50 ? '名称过长，请缩短到 50 字节以内（约 16 个汉字）' : '';
}
