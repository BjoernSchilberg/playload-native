// Browser globals that game workers have and QuickJS lacks.
const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';

if (typeof globalThis.btoa !== 'function')
  globalThis.btoa = (text) => {
    text = String(text);
    let out = '';
    for (let i = 0; i < text.length; i += 3) {
      const a = text.charCodeAt(i),
        b = text.charCodeAt(i + 1),
        c = text.charCodeAt(i + 2);
      if (a > 255 || b > 255 || c > 255) throw new Error('Invalid character');
      const n = (a << 16) | ((b || 0) << 8) | (c || 0);
      out += B64[n >> 18] + B64[(n >> 12) & 63];
      out += i + 1 < text.length ? B64[(n >> 6) & 63] : '=';
      out += i + 2 < text.length ? B64[n & 63] : '=';
    }
    return out;
  };

if (typeof globalThis.atob !== 'function')
  globalThis.atob = (data) => {
    data = String(data).replace(/[\t\n\f\r ]/g, '');
    if (data.length % 4 === 0) data = data.replace(/==?$/, '');
    if (data.length % 4 === 1 || /[^A-Za-z0-9+/]/.test(data)) throw new Error('Invalid base64');
    let out = '',
      bits = 0,
      have = 0;
    for (const ch of data) {
      bits = (bits << 6) | B64.indexOf(ch);
      have += 6;
      if (have >= 8) {
        have -= 8;
        out += String.fromCharCode((bits >> have) & 255);
      }
    }
    return out;
  };

globalThis.Intl ??= {};
// Chromium's list (ICU); games use it as a source of identifier strings.
globalThis.Intl.supportedValuesOf ??= (key) => {
  if (key === 'numberingSystem') return ["adlm","ahom","arab","arabext","bali","beng","bhks","brah","cakm","cham","deva","diak","fullwide","gara","gong","gonm","gujr","gukh","guru","hanidec","hmng","hmnp","java","kali","kawi","khmr","knda","krai","lana","lanatham","laoo","latn","lepc","limb","mathbold","mathdbl","mathmono","mathsanb","mathsans","mlym","modi","mong","mroo","mtei","mymr","mymrepka","mymrpao","mymrshan","mymrtlng","nagm","newa","nkoo","olck","onao","orya","osma","outlined","rohg","saur","segment","shrd","sind","sinh","sora","sund","sunu","takr","talu","tamldec","telu","thai","tibt","tirh","tnsa","vaii","wara","wcho"];
  throw new RangeError('Unsupported key ' + key);
};

if (typeof globalThis.performance?.now !== 'function') {
  const start = Date.now();
  globalThis.performance = { now: () => Date.now() - start };
}

if (typeof globalThis.console?.log !== 'function') {
  const log = (...args) => globalThis.__print(...args.map((a) => (typeof a === 'string' ? a : String(a))));
  globalThis.console = { log, info: log, warn: log, error: log, debug: log };
}
