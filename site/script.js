(() => {
  "use strict";

  const languageKey = "nativenotes-language";
  const languageButtons = document.querySelectorAll("button[data-language]");
  const downloadButtons = document.querySelectorAll(".download-actions a[data-release]");
  const api = "https://api.github.com/repos/Creator9393/NativeNotes/releases";
  const versionLabels = Array.from(document.querySelectorAll("[data-version]"), (element) => ({
    element,
    korean: element.textContent,
    english: element.getAttribute("data-en") ?? element.textContent,
  }));
  const textTranslations = Array.from(document.querySelectorAll("[data-en]:not([data-version])"), (element) => ({
    element,
    korean: element.textContent,
    english: element.getAttribute("data-en"),
  }));
  const attributeTranslations = ["alt", "aria-label", "content"].flatMap((attribute) =>
    Array.from(document.querySelectorAll(`[data-en-${attribute}]`), (element) => ({
      element,
      attribute,
      korean: element.getAttribute(attribute),
      english: element.getAttribute(`data-en-${attribute}`),
    })),
  );

  let language = "ko";
  let latestVersion = null;

  function initialLanguage() {
    try {
      const saved = window.localStorage.getItem(languageKey);
      if (saved === "ko" || saved === "en") return saved;
    } catch {
      // The file may be open locally or storage may be disabled.
    }

    const browserLanguage = window.navigator.language;
    return !browserLanguage || /^ko(?:-|$)/i.test(browserLanguage) ? "ko" : "en";
  }

  function renderVersion() {
    for (const label of versionLabels) {
      label.element.textContent = latestVersion ?? (language === "en" ? label.english : label.korean);
    }
  }

  function setLanguage(nextLanguage, remember = false) {
    language = nextLanguage;
    const english = language === "en";
    document.documentElement.lang = language;

    for (const item of textTranslations) {
      item.element.textContent = english ? item.english : item.korean;
    }
    for (const item of attributeTranslations) {
      const value = english ? item.english : item.korean;
      if (value === null) item.element.removeAttribute(item.attribute);
      else item.element.setAttribute(item.attribute, value);
    }
    for (const button of languageButtons) {
      button.setAttribute("aria-pressed", String(button.dataset.language === language));
    }
    renderVersion();

    if (remember) {
      try {
        window.localStorage.setItem(languageKey, language);
      } catch {
        // The current selection remains usable for this page visit.
      }
    }
  }

  async function refreshVersion() {
    if (!versionLabels.length || !window.fetch || !window.AbortController) return;

    const controller = new AbortController();
    const timeout = window.setTimeout(() => controller.abort(), 4000);
    try {
      const options = {
        credentials: "omit",
        referrerPolicy: "no-referrer",
        signal: controller.signal,
      };
      const response = await window.fetch(api + "/latest", options);
      let release;
      if (response.ok) release = await response.json();
      else if (response.status === 404) {
        const releases = await window.fetch(api + "?per_page=20", options);
        if (!releases.ok) return;
        const list = await releases.json();
        if (!Array.isArray(list)) return;
        release = list.find((item) => item?.draft === false && item.prerelease === true);
      }
      const tag = release?.tag_name;
      if (typeof tag === "string" && tag.length <= 64 && /^v?\d+(?:\.\d+){1,3}(?:[-+][a-z0-9.-]+)*$/i.test(tag)) {
        latestVersion = tag;
        for (const button of downloadButtons) {
          button.href = "https://github.com/Creator9393/NativeNotes/releases/" +
            (release.prerelease === true ? "tag/" + encodeURIComponent(tag) : "latest");
        }
        renderVersion();
      }
    } catch {
      // Keep the localized fallback when the API is unavailable.
    } finally {
      window.clearTimeout(timeout);
    }
  }

  for (const button of languageButtons) {
    const nextLanguage = button.dataset.language;
    if (nextLanguage === "ko" || nextLanguage === "en") {
      button.addEventListener("click", () => setLanguage(nextLanguage, true));
    }
  }

  setLanguage(initialLanguage());
  refreshVersion();
})();
