/* Vash Docs — comportamento da página, sem dependências. */
(() => {
  "use strict";

  const $ = (sel, root = document) => root.querySelector(sel);
  const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));
  const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)");
  const mobileNav = window.matchMedia("(max-width: 960px)");
  const header = $(".site-header");
  const headerHeight = () => (header ? header.offsetHeight : 64);

  /* ───────── Região viva para leitores de tela ───────── */
  const live = $("#live");
  let liveTimer = 0;
  function announce(message) {
    if (!live) return;
    clearTimeout(liveTimer);
    live.textContent = "";
    liveTimer = setTimeout(() => { live.textContent = message; }, 40);
  }

  const escapeHtml = (s) => s.replace(/[&<>"']/g, (c) => ({
    "&": "&amp;", "<": "&lt;", ">": "&gt;", "\"": "&quot;", "'": "&#39;"
  }[c]));

  /* ───────── Índice de busca (antes de alterar o DOM) ───────── */
  // Dobra acentos e caixa preservando o comprimento, para mapear posições.
  function fold(text) {
    let out = "";
    for (let i = 0; i < text.length; i++) {
      const n = text[i].normalize("NFD").replace(/[̀-ͯ]/g, "").toLowerCase();
      out += n.length === 1 ? n : (n.length ? n[0] : " ");
    }
    return out;
  }

  const headings = $$(".article h2[id], .article h3[id]");
  const searchIndex = headings.map((h) => {
    const parts = [];
    for (let el = h.nextElementSibling; el && !/^H[23]$/.test(el.tagName); el = el.nextElementSibling) {
      parts.push(el.textContent);
    }
    const title = h.textContent.replace(/\s+/g, " ").trim();
    const text = parts.join(" ").replace(/\s+/g, " ").trim();
    let parent = "";
    if (h.tagName === "H3") {
      const section = h.closest("section");
      const h2 = section && $("h2", section);
      parent = h2 ? h2.textContent.replace(/\s+/g, " ").trim() : "";
    }
    return { id: h.id, title, text, parent, level: h.tagName === "H2" ? 2 : 3,
      ftitle: fold(title), ftext: fold(text), fparent: fold(parent) };
  });
  const hero = $("#visao-geral");
  if (hero) {
    const lead = $(".lead", hero);
    const text = lead ? lead.textContent.replace(/\s+/g, " ").trim() : "";
    searchIndex.unshift({ id: "visao-geral", title: "Visão geral", text, parent: "", level: 2,
      ftitle: fold("Visão geral Vash"), ftext: fold(text), fparent: "" });
  }

  /* ───────── Realce de sintaxe ───────── */
  const R = String.raw;
  const LANGS = {
    sh: [
      ["com", R`(?:^|(?<=\s))#.*$`],
      ["str", R`'[^'\n]*'|"(?:[^"\\\n]|\\.)*"`],
      ["var", R`^[ \t]*[A-Z_][A-Z0-9_]*(?==)`],
      ["cmd", R`^[ \t]*(?:sudo[ \t]+)?[A-Za-z_.\/(][\w.\/:-]*`],
      ["cmd", R`(?<=(?:\||&&|;)[ \t]*)[A-Za-z_][\w.-]*`],
      ["var", R`\$\{?[A-Za-z_][A-Za-z0-9_]*\}?|\$\?`],
      ["flag", R`(?<=\s)--?[A-Za-z][\w-]*`],
      ["op", R`&&|\|\||[|<>]|\\$`],
    ],
    js: [
      ["com", R`\/\/.*$|\/\*[\s\S]*?\*\/`],
      ["str", R`\x60(?:[^\x60\\]|\\.)*\x60|'(?:[^'\\\n]|\\.)*'|"(?:[^"\\\n]|\\.)*"`],
      ["kw", R`\b(?:const|let|var|new|function|return|if|else|await|async|for|of|in|class|instanceof|typeof|true|false|null|undefined)\b`],
      ["num", R`\b\d+(?:\.\d+)?\b`],
      ["fn", R`\b[A-Za-z_$][\w$]*(?=\s*\()`],
      ["prop", R`(?<=\.)[A-Za-z_$][\w$]*`],
      ["op", R`=>|\?|:`],
    ],
    json: [
      ["key", R`"(?:[^"\\\n]|\\.)*"(?=\s*:)`],
      ["str", R`"(?:[^"\\\n]|\\.)*"`],
      ["num", R`-?\b\d+(?:\.\d+)?(?:[eE][+-]?\d+)?\b`],
      ["lit", R`\b(?:true|false|null)\b`],
    ],
    prom: [
      ["com", R`^#.*$`],
      ["metric", R`^[A-Za-z_:][\w:]*`],
      ["label", R`\{[^}\n]*\}`],
      ["num", R`(?<=\s)-?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?$`],
    ],
  };
  const compiled = {};
  function highlight(code, lang) {
    const rules = LANGS[lang];
    if (!rules) return escapeHtml(code);
    let re = compiled[lang];
    if (!re) {
      try {
        re = compiled[lang] = new RegExp(rules.map(([, src], i) => `(?<g${i}>${src})`).join("|"), "gm");
      } catch (_) {
        return escapeHtml(code); // navegador sem lookbehind: mostra sem realce
      }
    }
    let out = "";
    let last = 0;
    for (const m of code.matchAll(re)) {
      if (!m[0]) continue;
      const i = rules.findIndex((_, k) => m.groups["g" + k] !== undefined);
      out += escapeHtml(code.slice(last, m.index));
      out += `<span class="tk-${rules[i][0]}">${escapeHtml(m[0])}</span>`;
      last = m.index + m[0].length;
    }
    return out + escapeHtml(code.slice(last));
  }

  /* ───────── Blocos de código e cópia ───────── */
  const LANG_LABEL = { sh: "bash", js: "javascript", json: "json", prom: "prometheus", text: "texto" };
  const ICON = (id) => `<svg class="ico" aria-hidden="true"><use href="#${id}"/></svg>`;

  async function copyText(text) {
    if (navigator.clipboard && window.isSecureContext) {
      try { await navigator.clipboard.writeText(text); return true; } catch (_) { /* tenta o fallback */ }
    }
    const ta = document.createElement("textarea");
    ta.value = text;
    ta.setAttribute("readonly", "");
    ta.setAttribute("aria-hidden", "true");
    ta.style.cssText = "position:fixed;top:0;left:-9999px;opacity:0;";
    document.body.appendChild(ta);
    ta.select();
    ta.setSelectionRange(0, text.length);
    let ok = false;
    try { ok = document.execCommand("copy"); } catch (_) { ok = false; }
    ta.remove();
    return ok;
  }

  function selectContents(el) {
    const sel = window.getSelection();
    if (!sel) return;
    const range = document.createRange();
    range.selectNodeContents(el);
    sel.removeAllRanges();
    sel.addRange(range);
  }

  $$("pre[data-lang]").forEach((pre) => {
    const code = $("code", pre) || pre;
    const raw = code.textContent.replace(/^\n+/, "").replace(/\s+$/, "");
    const lang = pre.dataset.lang;
    const isOut = pre.dataset.kind === "out";
    const title = pre.dataset.title || (isOut ? "Saída" : "Terminal");
    code.innerHTML = highlight(raw, lang);

    const figure = document.createElement("figure");
    figure.className = "code" + (isOut ? " code--out" : "");
    const head = document.createElement("div");
    head.className = "code-head";
    head.innerHTML =
      `<div class="code-meta"><span class="code-dot" aria-hidden="true"></span>` +
      `<span class="code-title">${escapeHtml(title)}</span>` +
      `<span class="code-lang">${escapeHtml(LANG_LABEL[lang] || lang)}</span></div>`;

    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "copy";
    btn.setAttribute("aria-label", `Copiar ${isOut ? "saída" : "código"}: ${title}`);
    btn.innerHTML = `${ICON("i-copy")}<span>Copiar</span>`;
    let resetTimer = 0;
    btn.addEventListener("click", async () => {
      clearTimeout(resetTimer);
      const ok = await copyText(raw);
      btn.focus({ preventScroll: true });
      if (ok) {
        btn.classList.remove("is-fail");
        btn.classList.add("is-done");
        btn.innerHTML = `${ICON("i-done")}<span>Copiado</span>`;
        announce("Copiado para a área de transferência.");
      } else {
        selectContents(code);
        btn.classList.add("is-fail");
        btn.innerHTML = `${ICON("i-alert")}<span>Selecionado</span>`;
        announce("Não foi possível copiar automaticamente. O texto foi selecionado; use Ctrl+C.");
      }
      resetTimer = setTimeout(() => {
        btn.classList.remove("is-done", "is-fail");
        btn.innerHTML = `${ICON("i-copy")}<span>Copiar</span>`;
      }, 2200);
    });
    head.appendChild(btn);

    pre.parentNode.insertBefore(figure, pre);
    figure.append(head, pre);
    pre.tabIndex = 0;
    pre.setAttribute("role", "region");
    pre.setAttribute("aria-label", `${title} (${LANG_LABEL[lang] || lang})`);
  });

  /* ───────── Âncoras nos títulos ───────── */
  headings.forEach((h) => {
    h.tabIndex = -1;
    const a = document.createElement("a");
    a.className = "anchor";
    a.href = "#" + h.id;
    a.textContent = "#";
    a.setAttribute("aria-label", `Link para a seção “${h.textContent.trim()}”`);
    h.appendChild(a);
  });

  function goTo(id, { focus = true } = {}) {
    const target = document.getElementById(id);
    if (!target) return;
    if (location.hash !== "#" + id) {
      history.pushState(null, "", "#" + id);
    }
    target.scrollIntoView({ behavior: reduceMotion.matches ? "auto" : "smooth", block: "start" });
    if (focus) {
      if (!target.hasAttribute("tabindex")) target.tabIndex = -1;
      target.focus({ preventScroll: true });
    }
    updateSpy();
  }

  /* ───────── Navegação móvel ───────── */
  const sidebar = $("#sidebar");
  const toggle = $(".menu-toggle");
  const scrim = $(".scrim");
  const content = $(".content");
  const toc = $(".toc");
  let navOpen = false;

  function setNav(open, { restoreFocus = true } = {}) {
    if (!sidebar || !toggle) return;
    navOpen = open && mobileNav.matches;
    document.body.classList.toggle("nav-open", navOpen);
    toggle.setAttribute("aria-expanded", String(navOpen));
    toggle.setAttribute("aria-label", navOpen ? "Fechar navegação" : "Abrir navegação");
    $("use", toggle).setAttribute("href", navOpen ? "#i-close" : "#i-menu");
    if (scrim) scrim.hidden = !navOpen;
    if (content) content.inert = navOpen;
    if (toc) toc.inert = navOpen;
    if (navOpen) {
      const current = $("a.is-active", sidebar) || $("a", sidebar);
      if (current) current.focus({ preventScroll: true });
    } else if (restoreFocus && sidebar.contains(document.activeElement)) {
      toggle.focus();
    }
  }

  if (toggle) toggle.addEventListener("click", () => setNav(!navOpen));
  if (scrim) scrim.addEventListener("click", () => setNav(false));
  mobileNav.addEventListener("change", () => setNav(false, { restoreFocus: false }));

  /* Links internos: sidebar, índice, âncoras e referências no texto */
  document.addEventListener("click", (e) => {
    const link = e.target.closest && e.target.closest('a[href^="#"]');
    if (!link || e.defaultPrevented || e.button !== 0 || e.metaKey || e.ctrlKey || e.shiftKey || e.altKey) return;
    const id = decodeURIComponent(link.getAttribute("href").slice(1));
    if (!id || !document.getElementById(id)) return;
    e.preventDefault();
    const fromNav = sidebar && sidebar.contains(link);
    if (fromNav && navOpen) setNav(false, { restoreFocus: false });
    goTo(id, { focus: !link.classList.contains("anchor") });
  });

  window.addEventListener("popstate", () => {
    const id = decodeURIComponent(location.hash.slice(1));
    if (id && document.getElementById(id)) goTo(id, { focus: false });
  });

  /* ───────── Seção ativa (scrollspy) ───────── */
  const tocLinks = $$(".toc a[href^='#']");
  const navLinks = sidebar ? $$("a[href^='#']", sidebar) : [];
  const spyIds = Array.from(new Set([...tocLinks, ...navLinks].map((a) => a.getAttribute("href").slice(1))));
  const spyTargets = spyIds.map((id) => document.getElementById(id)).filter(Boolean)
    .sort((a, b) => (a.compareDocumentPosition(b) & Node.DOCUMENT_POSITION_FOLLOWING ? -1 : 1));
  let activeId = "";

  function setActive(id) {
    if (id === activeId) return;
    activeId = id;
    for (const a of [...tocLinks, ...navLinks]) {
      const on = a.getAttribute("href") === "#" + id;
      a.classList.toggle("is-active", on);
      if (on) a.setAttribute("aria-current", "location");
      else a.removeAttribute("aria-current");
    }
    const navActive = navLinks.find((a) => a.classList.contains("is-active"));
    if (navActive && sidebar && !navOpen) keepVisible(sidebar, navActive);
    const tocActive = tocLinks.find((a) => a.classList.contains("is-active"));
    if (tocActive && toc) keepVisible(toc, tocActive);
  }

  function keepVisible(container, el) {
    const c = container.getBoundingClientRect();
    const r = el.getBoundingClientRect();
    if (r.top < c.top + 24) container.scrollTop -= (c.top + 24 - r.top);
    else if (r.bottom > c.bottom - 24) container.scrollTop += (r.bottom - c.bottom + 24);
  }

  function updateSpy() {
    if (!spyTargets.length) return;
    const line = headerHeight() + 28;
    let current = spyTargets[0];
    for (const t of spyTargets) {
      if (t.getBoundingClientRect().top - line <= 0) current = t;
      else break;
    }
    const doc = document.documentElement;
    if (window.innerHeight + window.scrollY >= doc.scrollHeight - 4) {
      current = spyTargets[spyTargets.length - 1];
    }
    setActive(current.id);
  }

  let spyFrame = 0;
  const scheduleSpy = () => {
    if (spyFrame) return;
    spyFrame = requestAnimationFrame(() => { spyFrame = 0; updateSpy(); });
  };
  window.addEventListener("scroll", scheduleSpy, { passive: true });
  window.addEventListener("resize", scheduleSpy);

  // Os cabeçalhos dos blocos de código mudam a altura da página: reposiciona a âncora inicial.
  const initialId = decodeURIComponent(location.hash.slice(1));
  const initialTarget = initialId && document.getElementById(initialId);
  if (initialTarget) initialTarget.scrollIntoView({ block: "start" });
  updateSpy();

  /* ───────── Busca ───────── */
  const input = $("#search-input");
  const list = $("#search-results");
  let results = [];
  let activeIndex = -1;
  let announceTimer = 0;

  const isMac = /Mac|iPhone|iPad|iPod/.test(navigator.platform || navigator.userAgent || "");
  const mod = $(".kbd-mod");
  if (mod && isMac) mod.textContent = "⌘";
  if (input) input.setAttribute("aria-keyshortcuts", isMac ? "Meta+K" : "Control+K");

  function search(query) {
    const terms = fold(query).split(/\s+/).filter(Boolean);
    if (!terms.length) return [];
    const found = [];
    for (const entry of searchIndex) {
      const hay = entry.ftitle + " " + entry.fparent + " " + entry.ftext;
      if (!terms.every((t) => hay.includes(t))) continue;
      let score = 0;
      for (const t of terms) {
        if (entry.ftitle.includes(t)) score += 12;
        if (entry.ftitle.startsWith(t)) score += 6;
        if (entry.fparent.includes(t)) score += 3;
        let pos = entry.ftext.indexOf(t);
        let hits = 0;
        while (pos !== -1 && hits < 6) { hits++; pos = entry.ftext.indexOf(t, pos + t.length); }
        score += hits;
      }
      if (entry.level === 2) score += 1;
      found.push({ entry, score, terms });
    }
    return found.sort((a, b) => b.score - a.score).slice(0, 8);
  }

  function markTerms(original, folded, terms) {
    const ranges = [];
    for (const t of terms) {
      let pos = folded.indexOf(t);
      while (pos !== -1) { ranges.push([pos, pos + t.length]); pos = folded.indexOf(t, pos + t.length); }
    }
    ranges.sort((a, b) => a[0] - b[0]);
    const merged = [];
    for (const r of ranges) {
      const last = merged[merged.length - 1];
      if (last && r[0] <= last[1]) last[1] = Math.max(last[1], r[1]);
      else merged.push(r.slice());
    }
    let out = "";
    let i = 0;
    for (const [a, b] of merged) {
      out += escapeHtml(original.slice(i, a)) + "<mark>" + escapeHtml(original.slice(a, b)) + "</mark>";
      i = b;
    }
    return out + escapeHtml(original.slice(i));
  }

  function snippet(entry, terms) {
    const { text, ftext } = entry;
    if (!text) return "";
    let idx = -1;
    for (const t of terms) {
      const p = ftext.indexOf(t);
      if (p !== -1 && (idx === -1 || p < idx)) idx = p;
    }
    const start = idx > 48 ? idx - 40 : 0;
    const end = Math.min(text.length, start + 150);
    const prefix = start > 0 ? "… " : "";
    const suffix = end < text.length ? " …" : "";
    return prefix + markTerms(text.slice(start, end), ftext.slice(start, end), terms) + suffix;
  }

  function setExpanded(open) {
    if (!input || !list) return;
    list.hidden = !open;
    input.setAttribute("aria-expanded", String(open));
    if (!open) input.removeAttribute("aria-activedescendant");
  }

  function render() {
    const q = input.value.trim();
    if (!q) { results = []; list.innerHTML = ""; setExpanded(false); return; }
    results = search(q);
    activeIndex = results.length ? 0 : -1;
    if (!results.length) {
      list.innerHTML = `<li class="search-empty" role="presentation">Nenhum resultado para “${escapeHtml(q)}”.</li>`;
    } else {
      list.innerHTML = results.map(({ entry, terms }, i) => {
        const crumb = entry.parent || (entry.level === 2 ? "Seção" : "");
        return `<li role="presentation"><a class="result" id="sr-${i}" role="option" href="#${escapeHtml(entry.id)}" tabindex="-1" aria-selected="${i === 0}">` +
          (crumb ? `<span class="result-crumb">${escapeHtml(crumb)}</span>` : "") +
          `<span class="result-title">${markTerms(entry.title, fold(entry.title), terms)}</span>` +
          (entry.text ? `<span class="result-snippet">${snippet(entry, terms)}</span>` : "") +
          `</a></li>`;
      }).join("");
    }
    setExpanded(true);
    syncActive();
    clearTimeout(announceTimer);
    announceTimer = setTimeout(() => {
      announce(results.length
        ? `${results.length} ${results.length === 1 ? "resultado" : "resultados"}. Use as setas para navegar.`
        : "Nenhum resultado.");
    }, 450);
  }

  function syncActive() {
    $$(".result", list).forEach((el, i) => {
      const on = i === activeIndex;
      el.setAttribute("aria-selected", String(on));
      if (on) {
        input.setAttribute("aria-activedescendant", el.id);
        el.scrollIntoView({ block: "nearest" });
      }
    });
    if (activeIndex < 0) input.removeAttribute("aria-activedescendant");
  }

  function choose(i) {
    const item = results[i];
    if (!item) return;
    setExpanded(false);
    input.value = "";
    results = [];
    if (navOpen) setNav(false, { restoreFocus: false });
    goTo(item.entry.id, { focus: true });
  }

  if (input && list) {
    input.addEventListener("input", render);
    input.addEventListener("focus", () => { if (input.value.trim()) render(); });
    input.addEventListener("keydown", (e) => {
      const open = !list.hidden && results.length > 0;
      switch (e.key) {
        case "ArrowDown":
          if (!open) { render(); break; }
          e.preventDefault();
          activeIndex = (activeIndex + 1) % results.length;
          syncActive();
          break;
        case "ArrowUp":
          if (!open) break;
          e.preventDefault();
          activeIndex = (activeIndex - 1 + results.length) % results.length;
          syncActive();
          break;
        case "Home":
          if (open && e.ctrlKey) { e.preventDefault(); activeIndex = 0; syncActive(); }
          break;
        case "End":
          if (open && e.ctrlKey) { e.preventDefault(); activeIndex = results.length - 1; syncActive(); }
          break;
        case "Enter":
          if (open && activeIndex >= 0) { e.preventDefault(); choose(activeIndex); }
          break;
        case "Escape":
          e.preventDefault();
          if (input.value) { input.value = ""; render(); }
          else { setExpanded(false); input.blur(); }
          break;
        case "Tab":
          setExpanded(false);
          break;
        default:
      }
    });
    list.addEventListener("mousedown", (e) => e.preventDefault()); // mantém o foco no campo
    list.addEventListener("click", (e) => {
      const a = e.target.closest(".result");
      if (!a) return;
      e.preventDefault();
      e.stopPropagation();
      choose(Number(a.id.slice(3)));
    });
    list.addEventListener("mousemove", (e) => {
      const a = e.target.closest(".result");
      if (!a) return;
      const i = Number(a.id.slice(3));
      if (i !== activeIndex) { activeIndex = i; syncActive(); }
    });
    input.addEventListener("blur", () => setTimeout(() => {
      if (document.activeElement !== input) setExpanded(false);
    }, 120));
  }

  const isTyping = (el) => el && (el.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(el.tagName));
  document.addEventListener("keydown", (e) => {
    if ((e.ctrlKey || e.metaKey) && !e.altKey && e.key.toLowerCase() === "k") {
      if (!input) return;
      e.preventDefault();
      if (navOpen) setNav(false, { restoreFocus: false });
      input.focus();
      input.select();
      return;
    }
    if (e.key === "/" && !e.ctrlKey && !e.metaKey && !e.altKey && !isTyping(e.target) && input) {
      e.preventDefault();
      input.focus();
      input.select();
      return;
    }
    if (e.key === "Escape" && navOpen) setNav(false);
  });

  /* ───────── Ilustração generativa: fitas de ondas finas ───────── */
  const canvas = $("#hero-canvas");
  if (canvas && canvas.getContext) {
    const ctx = canvas.getContext("2d");
    const TAU = Math.PI * 2;
    const rand = (() => {
      let s = (Date.now() ^ 0x9e3779b9) >>> 0;
      return () => {
        s = (s + 0x6d2b79f5) >>> 0;
        let t = s;
        t = Math.imul(t ^ (t >>> 15), t | 1);
        t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
      };
    })();
    const between = (a, b) => a + (b - a) * rand();

    // Profundidade: de trás (0.3) para frente (1).
    const ribbons = [
      { depth: 0.30, y: 0.30, strands: 22 },
      { depth: 0.52, y: 0.70, strands: 26 },
      { depth: 0.76, y: 0.42, strands: 30 },
      { depth: 1.00, y: 0.56, strands: 36 },
    ].map((r) => ({
      ...r,
      amp: between(0.10, 0.17),
      freq: between(0.8, 1.35),
      freq2: between(1.6, 2.6),
      speed: between(0.55, 0.95) * (rand() < 0.5 ? -1 : 1),
      width: between(0.09, 0.15) * (0.7 + r.depth * 0.5),
      twist: between(1.1, 2.1),
      ph: rand() * TAU, ph2: rand() * TAU, ph3: rand() * TAU, ph4: rand() * TAU,
      tilt: between(-0.12, 0.12),
    }));

    const motes = Array.from({ length: 22 }, () => ({
      x: rand(), y: rand(), r: between(0.6, 1.6), s: between(0.004, 0.012), a: between(0.18, 0.5), ph: rand() * TAU,
    }));

    let w = 0, h = 0, dpr = 1;
    let visible = true;
    let frame = 0;
    let time = rand() * 40;
    let lastTs = 0;

    function resize() {
      const rect = canvas.getBoundingClientRect();
      dpr = Math.min(window.devicePixelRatio || 1, 2);
      w = Math.max(1, rect.width);
      h = Math.max(1, rect.height);
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    }

    function draw(t) {
      ctx.clearRect(0, 0, w, h);

      const glow = ctx.createRadialGradient(w * 0.6, h * 0.5, 0, w * 0.6, h * 0.5, Math.max(w, h) * 0.65);
      glow.addColorStop(0, "rgba(64, 112, 255, 0.13)");
      glow.addColorStop(0.55, "rgba(64, 112, 255, 0.04)");
      glow.addColorStop(1, "rgba(64, 112, 255, 0)");
      ctx.fillStyle = glow;
      ctx.fillRect(0, 0, w, h);

      const step = Math.max(4, w / 120);
      ctx.lineCap = "round";
      ctx.lineJoin = "round";

      for (const r of ribbons) {
        const grad = ctx.createLinearGradient(0, 0, w, h * 0.3);
        grad.addColorStop(0, "#0b2bd6");
        grad.addColorStop(0.45, "#1f5bff");
        grad.addColorStop(0.8, "#2f8bff");
        grad.addColorStop(1, "#19b6ff");
        ctx.strokeStyle = grad;

        const n = r.strands;
        for (let j = 0; j < n; j++) {
          const u = n === 1 ? 0 : (j / (n - 1)) * 2 - 1;
          const edge = Math.abs(u);
          ctx.beginPath();
          for (let x = -step; x <= w + step; x += step) {
            const nx = x / w;
            const center =
              h * (r.y + r.tilt * (nx - 0.5)) +
              h * r.amp * Math.sin(nx * r.freq * TAU * 0.5 + t * r.speed + r.ph) +
              h * r.amp * 0.5 * Math.sin(nx * r.freq2 * TAU * 0.5 - t * r.speed * 0.6 + r.ph2);
            const theta = nx * r.twist * Math.PI + t * r.speed * 0.7 + r.ph3;
            const spread = h * r.width * (0.6 + 0.4 * Math.sin(nx * Math.PI * 1.4 + r.ph4 + t * 0.25));
            const ripple = Math.sin(nx * 9 + j * 0.35 + t * 1.3) * 0.5 * r.depth;
            const y = center + u * spread * Math.cos(theta) + ripple;
            if (x === -step) ctx.moveTo(x, y); else ctx.lineTo(x, y);
          }
          const rim = edge > 0.93 ? 1 : 0;
          ctx.globalAlpha = r.depth * (0.08 + 0.3 * edge * edge) + rim * 0.18 * r.depth + 0.03;
          ctx.lineWidth = (0.45 + 0.55 * r.depth) * (rim ? 1.35 : 1);
          ctx.stroke();
        }
      }

      ctx.globalAlpha = 1;
      for (const m of motes) {
        const x = ((m.x + t * m.s) % 1) * w;
        const y = m.y * h + Math.sin(t * 0.8 + m.ph) * 6;
        ctx.beginPath();
        ctx.fillStyle = `rgba(47, 107, 255, ${m.a * (0.6 + 0.4 * Math.sin(t * 1.7 + m.ph))})`;
        ctx.arc(x, y, m.r, 0, TAU);
        ctx.fill();
      }
    }

    function loop(ts) {
      frame = 0;
      const dt = lastTs ? Math.min(ts - lastTs, 64) : 16;
      lastTs = ts;
      time += dt * 0.00032;
      draw(time);
      schedule();
    }

    function schedule() {
      if (frame || reduceMotion.matches || !visible || document.hidden) return;
      frame = requestAnimationFrame(loop);
    }

    function stop() {
      if (frame) cancelAnimationFrame(frame);
      frame = 0;
      lastTs = 0;
    }

    function refresh() {
      resize();
      draw(time);
      if (reduceMotion.matches) stop(); else schedule();
    }

    if ("ResizeObserver" in window) new ResizeObserver(refresh).observe(canvas);
    else window.addEventListener("resize", refresh);

    if ("IntersectionObserver" in window) {
      new IntersectionObserver((entries) => {
        visible = entries[0].isIntersecting;
        if (visible) schedule(); else stop();
      }).observe(canvas);
    }
    document.addEventListener("visibilitychange", () => {
      if (document.hidden) stop(); else schedule();
    });
    reduceMotion.addEventListener("change", refresh);
    refresh();
  }
})();
