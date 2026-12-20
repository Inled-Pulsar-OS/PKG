/**
 * Translations: `t("English text")` looks the text up in a JSON catalogue per language
 * (`./i18n/<lang>.json`, generated from `po/<lang>.po` by `po/po2json.py` at build time).
 * English is the source language: a missing language or text is shown as written.
 *
 * `N_("text")` marks a text in a data table for extraction without translating it yet; render it with `t(text)`.
 * Placeholders are named: `t("Slide {n}", { n: 3 })`.
 */
let catalogue: Record<string, string> = {};

export function N_<T extends string>(text: T): T {
  return text;
}

export function t(text: string, vars?: Record<string, string | number>): string {
  let out = Object.prototype.hasOwnProperty.call(catalogue, text) && catalogue[text] ? catalogue[text] : text;
  if (vars) {
    for (const [name, value] of Object.entries(vars)) out = out.split(`{${name}}`).join(String(value));
  }
  return out;
}

/** Language tags in order of preference: `?lang=es_ES`, then the browser languages ("es-ES" -> "es_ES", "es"). */
export function languageCandidates(): string[] {
  const out: string[] = [];
  const add = (raw: string | null | undefined) => {
    if (!raw) return;
    const tag = raw.split(".")[0].split("@")[0].replace("-", "_");
    if (!tag || tag === "C" || tag === "POSIX") return;
    if (!out.includes(tag)) out.push(tag);
    const base = tag.split("_")[0];
    if (!out.includes(base)) out.push(base);
  };
  add(new URLSearchParams(window.location.search).get("lang"));
  (navigator.languages?.length ? navigator.languages : [navigator.language]).forEach(add);
  return out;
}

/** Loads the first catalogue that exists. Never throws: the UI simply stays in English. */
export async function loadI18n(): Promise<void> {
  for (const lang of languageCandidates()) {
    if (lang === "en" || lang.startsWith("en_")) return;
    try {
      const res = await fetch(`./i18n/${lang}.json`);
      if (res.ok) {
        catalogue = await res.json();
        return;
      }
    } catch {
      // try the next language
    }
  }
}
