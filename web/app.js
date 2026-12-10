(function () {
  'use strict';

  // ---------------------------------------------------------------------------
  // Storage helpers
  // ---------------------------------------------------------------------------

  function storedValue(key, fallback) {
    try { return localStorage.getItem(key) ?? fallback; } catch { return fallback; }
  }

  function storedTranscript() {
    try {
      const value = JSON.parse(storedValue('dojo-coach-transcript', '[]'));
      return Array.isArray(value) ? value.filter(item => item && typeof item.text === 'string').slice(-100) : [];
    } catch { return []; }
  }

  function rememberConversation() {
    try {
      localStorage.setItem('dojo-coach-transcript', JSON.stringify(state.rail.transcript.filter(entry => !entry.scope).slice(-100)));
    } catch { /* Storage is optional; the exercise draft is saved by the server. */ }
  }

  function rememberDraft(value) {
    try { localStorage.setItem('dojo-coach-draft', value); } catch { /* Optional browser storage. */ }
  }

  // Source/answer split ratio for the workspace columns. Null means the learner
  // has never moved the divider, so the layout keeps its fifty-fifty default.
  const SOURCE_RATIO_KEY = 'dojo-source-ratio';
  const SOURCE_RATIO_MIN = 0.3;
  const SOURCE_RATIO_MAX = 0.7;

  function storedSourceRatio() {
    const raw = Number(storedValue(SOURCE_RATIO_KEY, ''));
    return Number.isFinite(raw) && raw >= SOURCE_RATIO_MIN && raw <= SOURCE_RATIO_MAX ? raw : null;
  }

  function rememberSourceRatio(value) {
    try { localStorage.setItem(SOURCE_RATIO_KEY, value.toFixed(4)); } catch { /* Storage is optional. */ }
  }

  function addMessage(message) {
    state.rail.transcript.push({ ...message, scope: state.ring?.id || null });
    rememberConversation();
  }

  // ---------------------------------------------------------------------------
  // State
  // ---------------------------------------------------------------------------

  const state = {
    bootstrap: null,
    currentView: 'setup',
    modeType: 'custom',
    selectedPreset: 'Light Review',
    custom: {
      timerPreset: '30',
      timerMinutes: 30,
      countPreset: '2',
      questionCount: 2,
      difficultyFilter: 'Any',
    },
    selectedCategories: new Set(),
    currentTest: null,
    results: {},
    history: [],
    selectedHistoryIndex: 0,
    historyScrollTop: 0,
    collapsedLibraryCategories: new Set(),
    timerHandle: null,
    ringTimerHandle: null,
    assistant: null,
    queue: { top: null, next: [] },
    roadmap: [],
    roadmapMeta: null,
    ring: null,
    ringUi: freshRingUi(),
    attempts: [],
    attemptsError: '',
    focusedAttemptId: '',
    pendingDiscard: '',
    theme: { choice: 'system' },
    libraryData: null,
    library: { tab: 'problems', search: '', bank: 'All', difficulty: 'All', status: 'All', selected: [] },
    // The coach starts closed on every fresh load, desktop included.
    rail: {
      collapsed: true,
      pending: false,
      purpose: '',
      jobId: null,
      // The attempt the running job belongs to, empty for a free-form ask.
      jobAttemptId: '',
      confirmingReveal: false,
      justSubmitted: false,
      draft: storedValue('dojo-coach-draft', ''),
      transcript: storedTranscript(),
    },
  };

  const viewRoot = () => document.getElementById('view-root');
  const railRoot = () => document.getElementById('rail-root');
  const toastHost = () => document.getElementById('toast-host');
  const appShell = () => document.querySelector('.app-shell');
  const coachToggle = () => document.querySelector('.topbar__coach [data-action="toggle-rail"]');
  const isNarrow = () => window.matchMedia('(max-width: 1180px)').matches;

  function freshRingUi() {
    return {
      timer: { kind: 'none', deadlineMs: 0, startedAtMs: 0, notified: false },
      help: [],
      helpOpen: false,
      helpPending: false,
      outcome: '',
      notes: '',
      closing: false,
      result: null,
      saveState: 'clean',      // clean | saving | failed
      resultState: 'idle',     // idle | saving | incomplete
      check: 'absent',         // absent | running | current | stale | infra
      checkedAnswer: '',
      resetConfirm: false,
      undoReset: '',
    };
  }

  // ---------------------------------------------------------------------------
  // Small formatting helpers
  // ---------------------------------------------------------------------------

  const MODE_LABELS = { learn: 'Learn', practice: 'Practice', mock: 'Mock interview' };
  const ANSWER_KIND_LABELS = { output: 'Output prediction', code: 'C++ code', explain: 'Explanation' };

  function escapeHtml(value) {
    return String(value ?? '')
      .replaceAll('&', '&amp;')
      .replaceAll('<', '&lt;')
      .replaceAll('>', '&gt;')
      .replaceAll('"', '&quot;')
      .replaceAll("'", '&#39;');
  }

  // Tiny C++ tokenizer for readable source without a dependency. It returns
  // [className, text] pairs; renderers decide how to escape or build nodes.
  const CPP_KEYWORD = /^(?:alignas|alignof|auto|break|case|catch|class|const|constexpr|continue|default|delete|do|else|enum|explicit|extern|false|for|friend|if|inline|mutable|namespace|new|noexcept|nullptr|operator|private|protected|public|return|sizeof|static|struct|switch|template|this|throw|true|try|typedef|typename|union|using|virtual|volatile|while)$/;
  const CPP_TYPE = /^(?:bool|char|double|float|int|long|short|signed|unsigned|void|size_t|string|vector|unordered_map|map|set|pair|ostream|istream|std|cout|cin|endl|uint\w*_t|int\w*_t)$/;
  const CPP_TOKEN = /(\/\/[^\n]*|\/\*[\s\S]*?\*\/)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(^\s*#[^\n]*)|(\b\d[\w'.]*\b)|(\b[A-Za-z_]\w*\b)/gm;

  function highlightSegments(code) {
    const text = String(code ?? '');
    const segments = [];
    let last = 0;
    let match;
    CPP_TOKEN.lastIndex = 0;
    while ((match = CPP_TOKEN.exec(text)) !== null) {
      if (match.index > last) segments.push([null, text.slice(last, match.index)]);
      let kind = null;
      if (match[1]) kind = 'tok-com';
      else if (match[2]) kind = 'tok-str';
      else if (match[3]) kind = 'tok-pre';
      else if (match[4]) kind = 'tok-num';
      else if (CPP_KEYWORD.test(match[5])) kind = 'tok-kw';
      else if (CPP_TYPE.test(match[5])) kind = 'tok-type';
      segments.push([kind, match[0]]);
      last = match.index + match[0].length;
    }
    if (last < text.length) segments.push([null, text.slice(last)]);
    return segments;
  }

  function highlightHtml(code) {
    return highlightSegments(code)
      .map(([kind, text]) => (kind ? `<span class="${kind}">${escapeHtml(text)}</span>` : escapeHtml(text)))
      .join('');
  }

  function highlightInto(container, code) {
    const fragment = document.createDocumentFragment();
    highlightSegments(code).forEach(([kind, text]) => {
      if (!kind) {
        fragment.appendChild(document.createTextNode(text));
        return;
      }
      const span = document.createElement('span');
      span.className = kind;
      span.textContent = text;
      fragment.appendChild(span);
    });
    container.appendChild(fragment);
  }

  function badgeClass(difficulty) {
    const normalized = (difficulty || '').toLowerCase();
    if (normalized === 'easy') return 'badge badge--easy';
    if (normalized === 'medium') return 'badge badge--medium';
    if (normalized === 'hard') return 'badge badge--hard';
    return 'badge';
  }

  function formatDuration(seconds) {
    const safe = Math.max(0, seconds || 0);
    const mins = Math.floor(safe / 60);
    const secs = safe % 60;
    return `${String(mins).padStart(2, '0')}:${String(secs).padStart(2, '0')}`;
  }

  // ---------------------------------------------------------------------------
  // Theme
  // ---------------------------------------------------------------------------

  const THEME_KEY = 'dojo-theme';
  const THEME_CHOICES = ['system', 'light', 'dark'];
  const THEME_LABELS = { system: 'System', light: 'Light', dark: 'Dark' };

  function storedThemeChoice() {
    const value = storedValue(THEME_KEY, 'system');
    return THEME_CHOICES.includes(value) ? value : 'system';
  }

  function resolveTheme(choice) {
    if (choice === 'light' || choice === 'dark') return choice;
    return window.matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
  }

  function themeButtonLabel(choice) {
    return `Theme: ${THEME_LABELS[choice] || 'System'}`;
  }

  // The document always carries a resolved light|dark attribute; "system" is a
  // stored choice, never an attribute value.
  function applyTheme() {
    const choice = state.theme.choice;
    const resolved = resolveTheme(choice);
    const root = document.documentElement;
    root.dataset.theme = resolved;
    root.dataset.themeChoice = choice;
    root.style.colorScheme = resolved;
    const button = document.getElementById('theme-toggle');
    if (button) {
      button.textContent = themeButtonLabel(choice);
      button.dataset.themeChoice = choice;
      button.setAttribute('aria-label', `${themeButtonLabel(choice)}. Switch theme.`);
    }
  }

  function cycleTheme() {
    const next = THEME_CHOICES[(THEME_CHOICES.indexOf(state.theme.choice) + 1) % THEME_CHOICES.length];
    state.theme.choice = next;
    try { localStorage.setItem(THEME_KEY, next); } catch { /* Storage is optional. */ }
    applyTheme();
  }

  function formatElapsed(seconds) {
    const safe = Math.max(0, seconds || 0);
    const mins = Math.floor(safe / 60);
    const secs = safe % 60;
    return `${mins}m ${String(secs).padStart(2, '0')}s`;
  }

  function modeLabel(mode) {
    return MODE_LABELS[mode] || 'Learn';
  }

  function answerKindLabel(kind) {
    return ANSWER_KIND_LABELS[kind] || ANSWER_KIND_LABELS.explain;
  }

  function parseStartMs(value) {
    if (typeof value === 'number' && Number.isFinite(value)) return value < 1e12 ? value * 1000 : value;
    const text = String(value ?? '').trim();
    if (!text) return 0;
    if (/^\d+$/.test(text)) {
      const numeric = Number(text);
      return numeric < 1e12 ? numeric * 1000 : numeric;
    }
    const parsed = Date.parse(text);
    return Number.isFinite(parsed) ? parsed : 0;
  }

  function humanDate(value) {
    if (/^\d{4}-\d{2}-\d{2}$/.test(String(value || ''))) {
      return new Intl.DateTimeFormat(undefined, { month: 'short', day: 'numeric' })
        .format(new Date(`${value}T12:00:00`));
    }
    return String(value || '');
  }

  function formatReviewWindow(value) {
    const text = String(value || '').trim();
    if (!text) return '';
    if (/^\d{4}-\d{2}-\d{2}$/.test(text)) return humanDate(text);
    return text;
  }

  // The server compares `.simplified().split(' ', SkipEmptyParts)` on both
  // sides. Whitespace runs are not meaningful, so the browser must not treat
  // them as a difference either.
  function tokensOf(text) {
    return String(text ?? '').split(/\s+/).filter(Boolean);
  }

  function escapeRegExp(value) {
    return String(value).replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  }

  // The first differing token, in the same order the server compares. The
  // position is reported the way the spec's example reads: the D01 case
  // (expected 34, got 24 in a six-token output) is "token 4".
  function firstTokenDifference(actual, expected) {
    const got = tokensOf(actual);
    const want = tokensOf(expected);
    const length = Math.max(got.length, want.length);
    for (let index = 0; index < length; index += 1) {
      if (got[index] !== want[index]) {
        return { position: index, got: got[index], want: want[index], gotPresent: index < got.length, wantPresent: index < want.length };
      }
    }
    return null;
  }

  function tokenSide(value, present, position, side) {
    if (present) return `"${value}"`;
    const ending = side === 'got' ? 'your answer' : 'the expected output';
    return `no token (${ending} ended before token ${position})`;
  }

  function setAnswerHint(message) {
    const node = document.getElementById('answer-hint');
    if (!node) return;
    node.textContent = message || '';
    node.hidden = !message;
  }

  function announce(message) {
    const node = document.getElementById('app-status');
    if (!node || !message) return;
    node.textContent = '';
    window.setTimeout(() => { node.textContent = message; }, 30);
  }

  function showToast(message, type = 'info') {
    const host = toastHost();
    if (!host) return;
    const node = document.createElement('div');
    node.className = `toast toast--${type}`;
    node.textContent = message;
    host.appendChild(node);
    window.setTimeout(() => node.remove(), 3200);
  }

  // ---------------------------------------------------------------------------
  // Transport
  // ---------------------------------------------------------------------------

  function callBridge(method, ...args) {
    const routeMap = {
      bootstrap: ['/api/bootstrap', 'GET'],
      generateTest: ['/api/generate-test', 'POST'],
      saveSession: ['/api/save-session', 'POST'],
      loadHistory: ['/api/history', 'GET'],
      openUrl: ['/api/open-url', 'POST'],
      ringStatus: ['/api/ring/status', 'GET'],
      ringStart: ['/api/ring/start', 'POST'],
      ringHelp: ['/api/ring/help', 'POST'],
      ringClose: ['/api/ring/close', 'POST'],
      assistantAsk: ['/api/assistant/ask', 'POST'],
      ringSave: ['/api/ring/save', 'POST'],
      ringCheck: ['/api/ring/check', 'POST'],
      ringDiscard: ['/api/ring/discard', 'POST'],
      assistantJob: ['/api/assistant/job', 'GET'],
      assistantCancel: ['/api/assistant/cancel', 'POST'],
    };

    const [path, methodType] = routeMap[method];
    const options = { method: methodType, headers: {} };
    if (methodType === 'POST') {
      options.headers['Content-Type'] = 'application/json';
      options.body = JSON.stringify(args[0] || {});
    }

    return fetch(path, options).then((response) => response.json());
  }

  async function safeCallBridge(method, ...args) {
    try {
      return await callBridge(method, ...args);
    } catch (error) {
      return { ok: false, error: 'The local server did not answer. Check that the app is still running.' };
    }
  }

  // ---------------------------------------------------------------------------
  // Attempt state
  // ---------------------------------------------------------------------------

  function normalizeAttempt(raw) {
    if (!raw || typeof raw !== 'object') return null;
    return {
      id: String(raw.id ?? ''),
      bankId: String(raw.bankId ?? ''),
      bank: String(raw.bank ?? ''),
      title: String(raw.title ?? ''),
      prompt: String(raw.prompt ?? ''),
      passCondition: String(raw.passCondition ?? ''),
      mode: raw.mode === 'mock' ? 'mock' : 'practice',
      startedAt: raw.startedAt ? String(raw.startedAt) : '',
      hintCount: Number(raw.hintCount ?? 0) || 0,
      answerRevealed: Boolean(raw.answerRevealed),
      assisted: Boolean(raw.assisted),
      savingResult: Boolean(raw.savingResult),
      exercise: raw.exercise || null,
      answer: String(raw.answer ?? ''),
      notes: String(raw.notes ?? ''),
      coachDraft: String(raw.coachDraft ?? ''),
      helpHistory: Array.isArray(raw.helpHistory) ? raw.helpHistory : [],
      paused: Boolean(raw.paused),
      durationSeconds: Number(raw.durationSeconds ?? 720),
      remainingSeconds: Number(raw.remainingSeconds ?? 0),
      elapsedSeconds: Number(raw.elapsedSeconds ?? 0),
      feedback: raw.feedback || null,
      running: raw.running === undefined ? !Boolean(raw.paused) : Boolean(raw.running),
      closing: Boolean(raw.closing),
    };
  }

  function currentAnswer() {
    const area = document.getElementById('ring-answer');
    return area ? area.value : (state.ring?.answer ?? '');
  }

  function answerIsStale() {
    return state.ringUi.check === 'stale';
  }

  function feedbackIsRecordable() {
    const feedback = state.ring?.feedback;
    if (!feedback) return false;
    if (feedback.kind === 'error') return false;
    return !answerIsStale();
  }

  // Server responses carry help/timing metadata, but may predate typing that
  // happened while the request was in flight. The visible draft wins.
  function mergeAttemptResponse(raw) {
    if (!raw || raw.id !== state.ring?.id) return false;
    const current = state.ring;
    const answer = currentAnswer();
    const next = normalizeAttempt(raw);
    if (next.answer !== answer) {
      next.answer = answer;
      if (next.feedback) {
        next.feedback = null;
        state.ringUi.check = state.ringUi.check === 'running' ? 'running' : 'stale';
      }
    }
    next.notes = document.getElementById('ring-notes')?.value ?? current.notes;
    next.coachDraft = state.rail.draft;
    state.ring = next;
    return true;
  }

  function assistanceLabel(attempt) {
    if (attempt?.answerRevealed) return 'Answer revealed';
    const hints = Number(attempt?.hintCount || 0);
    if (hints > 0) return `Hints used (${hints})`;
    return 'No help used';
  }

  // The close response carries the review-log entry; status and next review are read out of it.
  function entryField(entry, label) {
    if (typeof entry !== 'string') return '';
    const match = entry.match(new RegExp(`^${label}:\\s*(.+)$`, 'm'));
    return match ? match[1].trim() : '';
  }

  // ---------------------------------------------------------------------------
  // Assistant text rendering (never raw HTML)
  // ---------------------------------------------------------------------------

  function splitAssistantText(text) {
    const segments = String(text ?? '').split('```');
    const parts = [];
    segments.forEach((segment, index) => {
      if (index % 2 === 1) {
        const body = segment.replace(/^[a-zA-Z0-9+#._-]*\n/, '').replace(/\s+$/, '');
        parts.push({ code: true, body });
        return;
      }
      const prose = segment.replace(/^\n+/, '').trimEnd();
      if (prose.trim()) parts.push({ code: false, body: prose });
    });
    return parts;
  }

  function appendAssistantBody(container, text) {
    splitAssistantText(text).forEach((part) => {
      if (part.code) {
        const pre = document.createElement('pre');
        pre.className = 'assistant-code';
        pre.setAttribute('tabindex', '0');
        pre.setAttribute('role', 'region');
        pre.setAttribute('aria-label', 'Coach code block');
        const code = document.createElement('code');
        highlightInto(code, part.body);
        pre.appendChild(code);
        container.appendChild(pre);
        return;
      }
      const paragraph = document.createElement('p');
      paragraph.className = 'assistant-prose';
      part.body.split(/(`[^`]+`|\*\*[^*]+\*\*)/g).forEach((token) => {
        if (token.startsWith('`') && token.endsWith('`')) {
          const code = document.createElement('code');
          code.textContent = token.slice(1, -1);
          paragraph.appendChild(code);
        } else if (token.startsWith('**') && token.endsWith('**')) {
          const strong = document.createElement('strong');
          strong.textContent = token.slice(2, -2);
          paragraph.appendChild(strong);
        } else {
          paragraph.appendChild(document.createTextNode(token));
        }
      });
      container.appendChild(paragraph);
    });
  }

  // ---------------------------------------------------------------------------
  // Draft saving
  // ---------------------------------------------------------------------------

  let ringSaveTimer = null;
  let ringSaveSequence = 0;
  let ringSaveChain = Promise.resolve();
  let draftRevision = 0;

  function setSaveState(next) {
    state.ringUi.saveState = next;
    syncSaveStatus();
  }

  function syncSaveStatus() {
    const node = document.getElementById('draft-status');
    const retry = document.getElementById('draft-retry');
    if (!node) return;
    if (state.ringUi.resultState === 'saving') {
      node.textContent = 'Saving result…';
      node.classList.remove('save-status--error');
      if (retry) retry.hidden = true;
      return;
    }
    if (state.ringUi.resultState === 'incomplete') {
      node.textContent = 'Result not fully saved';
      node.classList.add('save-status--error');
      if (retry) { retry.hidden = false; retry.textContent = 'Finish saving result'; retry.dataset.action = 'retry-result'; }
      return;
    }
    if (state.ringUi.saveState === 'saving') {
      node.textContent = 'Saving…';
      node.classList.remove('save-status--error');
      if (retry) retry.hidden = true;
      return;
    }
    if (state.ringUi.saveState === 'failed') {
      node.textContent = 'Could not save your draft';
      node.classList.add('save-status--error');
      if (retry) { retry.hidden = false; retry.textContent = 'Retry save'; retry.dataset.action = 'retry-save'; }
      return;
    }
    node.textContent = 'Draft saved';
    node.classList.remove('save-status--error');
    if (retry) retry.hidden = true;
  }

  function queueRingSave() {
    clearTimeout(ringSaveTimer);
    draftRevision += 1;
    setSaveState('saving');
    ringSaveTimer = setTimeout(() => saveRingDraft(), 400);
  }

  async function saveRingDraft(paused) {
    clearTimeout(ringSaveTimer);
    if (!state.ring) return false;
    if (state.ringUi.resultState !== 'idle') return true;
    const attemptId = state.ring.id;
    const revision = draftRevision;
    const sequence = ++ringSaveSequence;
    const payload = {
      attemptId,
      answer: currentAnswer(),
      notes: document.getElementById('ring-notes')?.value ?? state.ring.notes ?? '',
      coachDraft: state.rail.draft,
    };
    if (typeof paused === 'boolean') payload.paused = paused;
    setSaveState('saving');
    const request = ringSaveChain.then(() => safeCallBridge('ringSave', payload));
    ringSaveChain = request.then(() => undefined, () => undefined);
    const response = await request;
    const stillSelected = state.ring?.id === attemptId;
    if (response?.attempt && state.ring?.id === attemptId) {
      const current = state.ring;
      state.ring = normalizeAttempt(response.attempt);
      if (draftRevision !== revision) {
        state.ring.answer = current.answer;
        state.ring.notes = current.notes;
        state.ring.coachDraft = state.rail.draft;
        if (state.ring.feedback) {
          state.ring.feedback = null;
          if (state.ringUi.checkedAnswer !== current.answer) state.ringUi.check = 'stale';
        }
      }
    }
    if (!stillSelected) return Boolean(response?.ok);
    if (!response?.ok) {
      setSaveState('failed');
      showToast(response?.error || 'Could not save your draft. Try again.', 'error');
      return false;
    }
    if (sequence === ringSaveSequence && revision === draftRevision) setSaveState('clean');
    return true;
  }

  // ---------------------------------------------------------------------------
  // Navigation and shell
  // ---------------------------------------------------------------------------

  function renderNavState() {
    document.querySelectorAll('.main-nav [data-action]').forEach((button) => {
      const view = button.dataset.view || (button.dataset.action === 'open-history' ? 'history' : '');
      const target = view === 'today' ? 'setup' : view;
      const current = button.dataset.action === 'open-history'
        ? state.currentView === 'history'
        : target === state.currentView;
      if (current) button.setAttribute('aria-current', 'page');
      else button.removeAttribute('aria-current');
    });
  }

  function setDocumentTitle() {
    const suffix = ' · dojo';
    if (!state.bootstrap) { document.title = `Loading${suffix}`; return; }
    if (!state.bootstrap.ok) { document.title = `Could not load${suffix}`; return; }
    if (state.currentView === 'ring') {
      if (state.ringUi.result) { document.title = `${state.ringUi.result.title || 'Result'} · Result${suffix}`; return; }
      if (state.ring) {
        const mode = state.ring.mode === 'mock' ? 'Mock interview' : 'Practice';
        document.title = `${state.ring.exercise?.title || state.ring.title} · ${mode}${suffix}`;
        return;
      }
    }
    if (state.currentView === 'test') { document.title = `${state.currentTest?.config?.modeName || 'Review'} · dojo`; return; }
    if (state.currentView === 'results') { document.title = `Mark the session${suffix}`; return; }
    if (state.currentView === 'roadmap') { document.title = `Roadmap${suffix}`; return; }
    if (state.currentView === 'library' || state.currentView === 'custom') { document.title = `Library${suffix}`; return; }
    if (state.currentView === 'history') { document.title = `History${suffix}`; return; }
    document.title = `Today${suffix}`;
  }

  function syncCoachVisibility() {
    const rail = railRoot();
    const shell = appShell();
    const open = !state.rail.collapsed;
    const narrow = isNarrow();
    if (shell) {
      shell.classList.toggle('app-shell--coach-open', open);
      shell.classList.toggle('app-shell--coach-drawer', open && narrow);
    }
    if (rail) {
      if (!narrow) rail.classList.remove('rail--leaving');
      rail.setAttribute('role', narrow ? 'dialog' : 'complementary');
      if (narrow) rail.setAttribute('aria-modal', 'true');
      else rail.removeAttribute('aria-modal');
      if (!open) rail.classList.remove('rail--leaving');
    }
    const toggle = coachToggle();
    if (toggle) toggle.setAttribute('aria-expanded', String(open));
    // Modal drawer: the rest of the page is inert, the header toggle is not.
    const modal = open && narrow;
    const main = document.getElementById('view-root');
    if (main) main.inert = modal;
    document.querySelectorAll('.topbar > *').forEach((child) => {
      if (child.classList.contains('topbar__coach')) return;
      child.inert = modal;
    });
    const backdrop = document.getElementById('coach-backdrop');
    if (backdrop) backdrop.hidden = !modal;
  }

  function clearModalInert() {
    const main = document.getElementById('view-root');
    if (main) main.inert = false;
    document.querySelectorAll('.topbar > *').forEach((child) => { child.inert = false; });
    const backdrop = document.getElementById('coach-backdrop');
    if (backdrop) backdrop.hidden = true;
  }

  function updateCoachStatus() {
    const node = document.getElementById('coach-status');
    if (!node) return;
    // Only a closed panel needs the top-bar marker; the open panel already
    // shows the pending row, and three copies of the same sentence is two too many.
    const pendingCoach = state.rail.collapsed && state.rail.pending && state.rail.purpose !== 'check' && state.rail.jobId;
    if (pendingCoach) {
      node.hidden = false;
      node.innerHTML = '<span class="status-dot status-dot--pulse" aria-hidden="true"></span>Coach &middot; Answering…';
      return;
    }
    node.hidden = true;
    node.textContent = '';
  }

  function focusWithoutScrolling(node) {
    if (!node) return;
    // Returning focus must not move the exercise: focus first, keep the offsets.
    const x = window.scrollX;
    const y = window.scrollY;
    try { node.focus({ preventScroll: true }); } catch { node.focus(); }
    window.scrollTo(x, y);
  }

  function openCoach(options = {}) {
    cancelCoachLeave(railRoot());
    state.rail.collapsed = false;
    renderRail();
    syncCoachVisibility();
    if (options.focus !== false) focusCoachStart();
  }

  function focusCoachStart() {
    const input = document.getElementById('rail-input');
    if (input && !input.disabled) { focusWithoutScrolling(input); return; }
    const help = railRoot()?.querySelector('[data-action="request-help"], [data-action="ring-help"]');
    if (help) focusWithoutScrolling(help);
  }

  let coachLeaveTimer = null;
  let coachLeaveHandler = null;

  function motionAllowed() {
    return window.matchMedia('(prefers-reduced-motion: no-preference)').matches;
  }

  function cancelCoachLeave(rail) {
    if (coachLeaveHandler && rail) rail.removeEventListener('transitionend', coachLeaveHandler);
    coachLeaveHandler = null;
    if (coachLeaveTimer !== null) {
      window.clearTimeout(coachLeaveTimer);
      coachLeaveTimer = null;
    }
    if (rail) rail.classList.remove('rail--leaving');
  }

  // The leaving panel is a fixed ghost for the length of one exit animation.
  // It is never re-rendered mid-flight, it can never outlive the animation
  // (transitionend plus a timer backstop), and it does not exist at all when
  // the system asks for reduced motion.
  function finishCoachLeave(rail) {
    cancelCoachLeave(rail);
    renderRail();
    syncCoachVisibility();
    updateCoachStatus();
  }

  function closeCoach(options = {}) {
    const rail = railRoot();
    const wasOpen = !state.rail.collapsed;
    state.rail.collapsed = true;
    state.rail.confirmingReveal = false;
    cancelCoachLeave(rail);

    if (rail && wasOpen && isNarrow() && motionAllowed()) {
      rail.classList.add('rail--leaving');
      coachLeaveHandler = (event) => {
        if (event.target === rail && /transform|opacity|translate/.test(event.propertyName || '')) finishCoachLeave(rail);
      };
      rail.addEventListener('transitionend', coachLeaveHandler);
      coachLeaveTimer = window.setTimeout(() => finishCoachLeave(rail), 300);
    } else {
      renderRail();
      syncCoachVisibility();
      updateCoachStatus();
    }
    if (options.focus !== false) {
      // Remove inert before returning focus to the header control.
      clearModalInert();
      focusWithoutScrolling(coachToggle());
    }
  }

  function toggleCoach() {
    if (state.rail.collapsed) openCoach();
    else closeCoach();
  }

  function trapFocus(event) {
    if (event.key !== 'Tab' || state.rail.collapsed || !isNarrow()) return;
    const rail = railRoot();
    if (!rail) return;
    const toggle = coachToggle();
    const stops = [toggle, ...rail.querySelectorAll('button:not([disabled]), textarea:not([disabled]), input:not([disabled]), select:not([disabled]), a[href], summary, [tabindex="0"]')]
      .filter(node => node && node.offsetParent !== null);
    if (!stops.length) return;
    const first = stops[0];
    const last = stops[stops.length - 1];
    const active = document.activeElement;
    if (!stops.includes(active)) {
      event.preventDefault();
      first.focus();
      return;
    }
    if (event.shiftKey && active === first) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && active === last) {
      event.preventDefault();
      first.focus();
    }
  }

  // ---------------------------------------------------------------------------
  // Today
  // ---------------------------------------------------------------------------

  function todayState() {
    if (!state.bootstrap) return { name: 'loading' };
    if (!state.bootstrap.ok) return { name: 'failed', error: state.bootstrap.error || 'The local server did not answer.' };
    if (state.ring && state.ring.savingResult) return { name: 'result-incomplete' };
    if (state.ring) return { name: 'attempt' };
    if (state.currentTest) return { name: 'review' };
    const top = state.queue.top;
    if (top) return { name: 'recommendation', item: top };
    return { name: 'empty' };
  }

  function remainingLabel(attempt) {
    const seconds = Math.max(0, Math.round(Number(attempt.remainingSeconds ?? attempt.durationSeconds ?? 0)));
    return `${formatDuration(seconds)} remaining`;
  }

  // A row's Resume action points at the draft it owns. A result that is still
  // writing is handled by its own Finish saving result action instead.
  function openAttemptForBank(bankId, mode = 'practice') {
    return state.attempts.find((attempt) => attempt.bankId === bankId
      && attempt.mode === mode
      && !attempt.savingResult) || null;
  }

  function attemptRowHtml(attempt) {
    const kind = answerKindLabel(attempt.exercise?.answerKind || 'explain');
    const focused = attempt.id === state.focusedAttemptId;
    const time = attempt.running
      ? `${remainingLabel(attempt)} · running`
      : `${formatDuration(attempt.remainingSeconds)} remaining · paused`;
    const draft = attempt.savingResult ? 'Result not fully saved'
      : attempt.answer ? 'Draft saved' : 'No draft yet';
    const confirming = state.pendingDiscard === attempt.id;
    const title = attempt.exercise?.title || attempt.title;
    return `<li class="attempt-row" data-attempt-id="${escapeHtml(attempt.id)}">
      <div class="attempt-row__body">
        <button type="button" class="attempt-row__title" data-action="resume" data-attempt-id="${escapeHtml(attempt.id)}" aria-label="Open ${escapeHtml(title)}">${escapeHtml(title)}</button>
        <span class="attempt-row__meta">${escapeHtml(kind)} · ${escapeHtml(time)} · ${escapeHtml(draft)}</span>
        ${confirming ? `<div class="confirm-inline" role="alert">
          <span class="confirm-inline__message">Discard this attempt? No record is written.</span>
          <button class="button button--secondary" data-action="confirm-discard" data-attempt-id="${escapeHtml(attempt.id)}">Discard</button>
          <button class="button button--secondary" data-action="cancel-discard">Keep it</button>
        </div>` : ''}
      </div>
      <div class="attempt-row__actions">
        ${attempt.savingResult ? (state.ring?.id === attempt.id ? '' : `<button class="button button--secondary" data-action="retry-attempt-result" data-attempt-id="${escapeHtml(attempt.id)}">Finish saving result</button>`) : `<button class="button ${focused && !state.ring?.savingResult ? 'button--primary' : 'button--secondary'}" data-action="resume" data-attempt-id="${escapeHtml(attempt.id)}">Resume practice</button>`}
        <button class="button button--secondary" data-action="discard-attempt" data-attempt-id="${escapeHtml(attempt.id)}" aria-label="Discard ${escapeHtml(title)}">Discard</button>
      </div>
    </li>`;
  }

  function attemptsSectionHtml() {
    if (state.attemptsError) return `<section class="card today-card" role="alert"><h2 class="section-title">Could not load open attempts</h2><p class="section-copy">${escapeHtml(state.attemptsError)}</p><button class="button button--secondary" data-action="retry-bootstrap">Try again</button></section>`;
    if (!state.attempts.length) return '';
    const count = state.attempts.length === 1 ? 'One unfinished attempt.' : `${state.attempts.length} unfinished attempts.`;
    return `<section class="card today-card today-card--attempts">
      <h2 class="today-kicker">In progress</h2>
      <p class="section-copy">${escapeHtml(count)} Only the running one counts down.</p>
      <ul class="attempt-list" id="today-attempts">${state.attempts.map(attemptRowHtml).join('')}</ul>
    </section>`;
  }

  function recommendationHtml() {
    const item = state.queue.top;
    if (!item) return '';
    const secondary = Boolean(state.focusedAttemptId);
    const open = openAttemptForBank(item.id);
    const variants = Number(item.variantCount) || 0;
    const reason = String(item.reasonLabel || '').trim();
    const alternatives = (state.queue.next || []).slice(0, 3);
    const alternativeRows = alternatives.map((row) => `
      <li class="candidate-row">
        <div class="candidate-row__body">
          <span class="candidate-row__title">${escapeHtml(row.title || row.id)}</span>
          <span class="candidate-row__kind">${escapeHtml(answerKindLabel(row.answerKind))}</span>
          ${String(row.reasonLabel || '').trim() ? `<span class="candidate-row__reason">${escapeHtml(row.reasonLabel)}</span>` : ''}
        </div>
        <button class="button button--secondary" data-action="start-attempt" data-bank-id="${escapeHtml(row.id)}" data-mode="practice" aria-label="Choose ${escapeHtml(row.title || row.id)}">Choose</button>
      </li>`).join('');
    const primaryClass = secondary ? 'button--secondary' : 'button--primary';
    // The recommendation is the next exercise. When a draft is open on the same
    // row, Start practice opens a fresh variant and the draft stays in the list
    // below. A row without variants falls back to resuming its one exercise.
    let primary = `<button class="button ${primaryClass}" data-action="start-floor">Start practice</button>`;
    if (open && variants > 1) {
      primary = `<button class="button ${primaryClass}" data-action="start-fresh" data-bank-id="${escapeHtml(item.id)}">Start practice</button>`;
    } else if (open) {
      primary = `<button class="button ${primaryClass}" data-action="resume" data-attempt-id="${escapeHtml(open.id)}" aria-label="Resume ${escapeHtml(item.id)}">Resume practice</button>`;
    }

    return `<section class="card today-card" data-state="recommendation">
      <p class="today-kicker">Up next</p>
      <h2 class="today-title">${escapeHtml(item.title || item.id)}</h2>
      <p class="today-summary">${escapeHtml(item.summary || 'A short focused exercise to keep the fundamentals moving.')}</p>
      <p class="today-meta"><span class="today-kind">${escapeHtml(answerKindLabel(item.answerKind))}</span>${reason ? ` · <span class="today-reason">${escapeHtml(reason)}</span>` : ''}</p>
      <div class="today-actions">
        ${primary}
        <button class="button button--secondary" data-action="nav-view" data-view="library">Browse the library</button>
      </div>
      <details class="choose-exercise">
        <summary>Choose another exercise</summary>
        <ul>${alternativeRows}</ul>
        <div class="candidate-row candidate-row--mock">
          <div class="candidate-row__body">
            <span class="candidate-row__title">Mock interview</span>
            <span class="candidate-row__reason">Mock interview runs under interview rules: free-form questions are disabled, and requesting a hint or answer marks the attempt assisted.</span>
          </div>
          <button class="button button--secondary" data-action="start-attempt" data-bank-id="${escapeHtml(item.id)}" data-mode="mock">Mock interview</button>
        </div>
      </details>
    </section>`;
  }

  // Wide screens put open attempts and the recommendation side by side. The
  // split needs content on both sides; a lone column stays centered in its cap.
  function todayColumnsHtml(mainHtml, sideHtml) {
    const main = mainHtml ? `<div class="today-column today-column--main">${mainHtml}</div>` : '';
    const side = sideHtml ? `<div class="today-column today-column--side">${sideHtml}</div>` : '';
    const split = main && side ? ' today-columns--split' : '';
    return `<div class="today-columns${split}">${main}${side}</div>`;
  }

  function renderToday() {
    const view = todayState();
    const heading = '<h1 class="page-title">Today</h1>';
    const attemptsHtml = attemptsSectionHtml();
    const recommendation = recommendationHtml();

    if (view.name === 'loading') {
      return `<section class="page-stack today-view">${heading}
        <section class="card today-card today-card--loading" aria-busy="true">
          <h2 class="today-title">Loading your practice</h2>
          <p class="today-summary">Fetching the queue and your open attempts.</p>
          <div class="today-placeholder" aria-hidden="true"></div>
        </section></section>`;
    }

    if (view.name === 'failed') {
      return `<section class="page-stack today-view">${heading}
        <section class="card today-card">
          <p class="today-kicker">Could not load</p>
          <h2 class="today-title">Your practice data did not load</h2>
          <p class="today-summary">${escapeHtml(view.error)}</p>
          <div class="today-actions"><button class="button button--primary" data-action="retry-bootstrap">Try again</button></div>
        </section></section>`;
    }

    if (view.name === 'result-incomplete') {
      const attempt = state.ring;
      const incomplete = `<section class="card today-card">
          <p class="today-kicker">Result not fully saved</p>
          <h2 class="today-title">${escapeHtml(attempt.exercise?.title || attempt.title)}</h2>
          <p class="today-summary">Your answer is kept, but this result still needs saving before it counts.</p>
          <div class="today-actions"><button class="button button--primary" data-action="retry-result">Finish saving result</button></div>
        </section>`;
      const fallback = recommendation ? '' : '<div class="today-actions"><button class="button button--secondary" data-action="nav-view" data-view="library">Browse the library</button></div>';
      return `<section class="page-stack today-view">${heading}${todayColumnsHtml(`${incomplete}${attemptsHtml}${fallback}`, recommendation)}</section>`;
    }

    if (view.name === 'review') {
      const test = state.currentTest;
      const left = Math.max(0, Number(test.durationSeconds) - Math.floor((Date.now() - test.startedAtMs) / 1000));
      const reviewCard = `<section class="card today-card">
          <p class="today-kicker">Review open</p>
          <h2 class="today-title">${escapeHtml(test.config.modeName || 'Timed review')}</h2>
          <p class="today-summary">${escapeHtml(String(test.questions.length))} questions · ${escapeHtml(formatDuration(test.config.timerMinutes * 60))} timer · ${escapeHtml(formatDuration(left))} remaining</p>
          <div class="today-actions"><button class="button ${state.attempts.length ? 'button--secondary' : 'button--primary'}" data-action="resume-review">Resume review</button></div>
        </section>`;
      return `<section class="page-stack today-view">${heading}${todayColumnsHtml(`${reviewCard}${attemptsHtml}`, recommendation)}</section>`;
    }

    if (view.name === 'empty' || (!recommendation && !attemptsHtml)) {
      return `<section class="page-stack today-view">${heading}${todayColumnsHtml(`${attemptsHtml}
        <section class="card today-card">
          <p class="today-kicker">Nothing queued</p>
          <h2 class="today-title">No exercise is available</h2>
          <p class="today-summary">The queue is empty right now. Your roadmap explains what the current stage needs, and the library lists everything else.</p>
          <div class="today-actions">
            <button class="button button--primary" data-action="nav-view" data-view="roadmap">View roadmap</button>
            <button class="button button--secondary" data-action="nav-view" data-view="library">Browse the library</button>
          </div>
        </section>`, '')}</section>`;
    }

    return `<section class="page-stack today-view">${heading}${todayColumnsHtml(attemptsHtml, recommendation)}</section>`;
  }

  // ---------------------------------------------------------------------------
  // Exercise workspace
  // ---------------------------------------------------------------------------

  function ringTimerText() {
    const timer = state.ringUi.timer;
    if (timer.kind === 'countdown') {
      return formatDuration(Math.max(0, Math.floor((timer.deadlineMs - Date.now()) / 1000)));
    }
    if (timer.kind === 'elapsed') {
      return formatDuration(Math.max(0, Math.floor((Date.now() - timer.startedAtMs) / 1000)));
    }
    if (timer.kind === 'paused') return formatDuration(state.ring?.remainingSeconds || 0);
    return '00:00';
  }

  function timerNote() {
    const timer = state.ringUi.timer;
    if (timer.kind === 'paused') return 'paused';
    if (timer.kind === 'elapsed') return 'elapsed';
    if (timer.kind === 'countdown') {
      if (timer.deadlineMs - Date.now() <= 0) return 'Time limit reached - you can still check and save your work';
      return 'remaining';
    }
    return '';
  }

  function isTimeUp() {
    const timer = state.ringUi.timer;
    return timer.kind === 'countdown' && timer.deadlineMs - Date.now() <= 0;
  }

  function starterAvailable() {
    const starter = String(state.ring?.exercise?.starter || '');
    return Boolean(starter) && currentAnswer() !== starter;
  }

  function ringCheckLabel() {
    return (state.ring?.exercise?.answerKind || 'explain') === 'explain' ? 'Review answer' : 'Check answer';
  }

  function staleBanner() {
    const banner = document.getElementById('feedback-banner');
    if (!banner) return;
    const stale = answerIsStale();
    banner.hidden = !stale;
    banner.textContent = stale ? 'Answer edited since last check - check again before saving' : '';
    banner.className = stale ? 'feedback__banner feedback__banner--stale' : 'feedback__banner';
  }

  function tokenComparisonHtml(answer, expected) {
    const difference = firstTokenDifference(answer, expected);
    if (!difference) return '';
    const position = difference.position;
    const got = tokenSide(difference.got, difference.gotPresent, position, 'got');
    const want = tokenSide(difference.want, difference.wantPresent, position, 'want');
    const gotMark = difference.gotPresent ? `<mark>${escapeHtml(got)}</mark>` : `<em>${escapeHtml(got)}</em>`;
    const wantMark = difference.wantPresent ? `<mark>${escapeHtml(want)}</mark>` : `<em>${escapeHtml(want)}</em>`;
    return `<div class="token-diff">
      <p class="token-diff__head">First difference at token ${position}: expected ${escapeHtml(want)}, got ${escapeHtml(got)}</p>
      <ul class="token-diff__list">
        <li>Token ${position}: expected ${wantMark}, got ${gotMark}</li>
      </ul>
    </div>`;
  }

  function outputRegionsHtml(answer, expected) {
    const difference = firstTokenDifference(answer, expected);
    return `<div class="output-compare">
      <div class="output-region output-region--actual">
        <h3>Your output</h3>
        <pre class="output-block" tabindex="0" role="region" aria-label="Your output">${escapeHtml(answer)}</pre>
      </div>
      <div class="output-region output-region--expected">
        <h3>Expected output</h3>
        <pre class="output-block" tabindex="0" role="region" aria-label="Expected output">${escapeHtml(expected)}</pre>
      </div>
    </div>${difference ? tokenComparisonHtml(answer, expected) : ''}`;
  }

  function caseListHtml(results) {
    if (!Array.isArray(results) || !results.length) return '';
    const rows = results.map((row) => {
      const millis = Number(row.ms || 0);
      const parts = [row.status, row.reason && row.reason !== 'pass' ? row.reason : ''].filter(Boolean).join(', ');
      return `<li><span class="case-list__name">Case ${escapeHtml(row.test || '?')}</span>
        <span class="case-list__meta">${escapeHtml(parts)} · ${escapeHtml(String(millis))} ms</span></li>`;
    }).join('');
    return `<ul class="case-list">${rows}</ul>`;
  }

  function firstCompilerLine(diagnostics) {
    const lines = String(diagnostics || '').split('\n').map(line => line.trim()).filter(Boolean);
    const notable = lines.find(line => /error:/i.test(line)) || lines.find(line => /\berror\b/i.test(line));
    return notable || '';
  }

  function codeFeedbackHtml(feedback) {
    const kind = String(feedback.failureKind || '');
    const passed = Number(feedback.passedCount || 0);
    const total = Number(feedback.totalCount || 0);
    const test = feedback.failedTest ? `test case ${feedback.failedTest}` : 'test case';
    const caseName = feedback.failedTest || 'the first failing case';
    let lead = '';
    let detail = '';
    let extra = '';

    if (kind === 'compile') {
      lead = 'Compilation failed';
      const line = firstCompilerLine(feedback.diagnostics);
      detail = line ? `First compiler diagnostic: ${line}` : 'The compiler stopped before any test case ran.';
    } else if (kind === 'wrong-output') {
      lead = `Test case ${caseName} failed`;
      const mismatch = feedback.mismatch || null;
      if (mismatch) {
        const expectedLine = mismatch.expectedPresent === false
          ? 'the expected output ended before that line'
          : `expected "${mismatch.expectedLine}"`;
        const actualLine = mismatch.actualPresent === false
          ? 'your program printed too few lines'
          : `got "${mismatch.actualLine}"`;
        detail = `Line ${mismatch.line}: ${expectedLine}, ${actualLine}.`;
      } else {
        detail = 'The case output did not match what the checker expected.';
      }
      extra = caseListHtml(feedback.results);
    } else if (kind === 'runtime') {
      lead = `Test case ${caseName} failed while running`;
      const cause = Number.isFinite(Number(feedback.signal)) && Number(feedback.signal) > 0
        ? `killed by signal ${feedback.signal}`
        : Number.isFinite(Number(feedback.exitCode)) ? `exit code ${feedback.exitCode}` : 'the program stopped unexpectedly';
      detail = `This is not a wrong answer: ${cause}.`;
    } else if (kind === 'timeout') {
      lead = `Test case ${caseName} timed out`;
      detail = feedback.timeoutMs ? `The configured limit for one case is ${feedback.timeoutMs} ms.` : 'The case exceeded its time limit.';
    } else if (kind === 'sanitizer') {
      lead = `Sanitizer error on test case ${caseName}`;
      const summary = String(feedback.diagnostics || '').split('\n').map(line => line.trim()).filter(Boolean).find(line => /ERROR|runtime error/i.test(line));
      detail = summary || 'The sanitizers reported undefined behavior while this case ran.';
    } else if (kind === 'output-limit') {
      lead = `Test case ${caseName} printed more output than the checker captures`;
      detail = 'The case counts as failed: the program printed more than the capture limit.';
    } else if (kind === 'infra') {
      lead = 'Could not run this check';
      detail = 'The judge could not run your code, so nothing about this answer was measured.';
    } else {
      lead = feedback.summary || 'The check finished with a failure';
      detail = feedback.details || '';
    }

    const count = total > 0 ? `<p class="feedback__count">${escapeHtml(String(passed))} of ${escapeHtml(String(total))} supplied test cases passed.</p>` : '';
    const retry = kind === 'infra' ? '<div class="feedback__actions"><button class="button button--secondary" data-action="retry-check">Retry check</button></div>' : '';
    const diagnostics = feedback.diagnostics
      ? `<details class="feedback__details"><summary>Compiler and test output</summary><pre class="entry-block" tabindex="0" role="region" aria-label="Compiler and test output">${escapeHtml(feedback.diagnostics)}</pre>${caseListHtml(feedback.results) ? '<div class="case-list-wrap"><h4>Cases</h4>' + caseListHtml(feedback.results) + '</div>' : ''}</details>`
      : (caseListHtml(feedback.results) ? `<details class="feedback__details"><summary>Cases</summary>${caseListHtml(feedback.results)}</details>` : '');
    return `<h3 class="feedback__lead">${escapeHtml(lead)}</h3>
      ${detail ? `<p class="feedback__detail">${escapeHtml(detail)}</p>` : ''}
      <p class="feedback__detail feedback__detail--muted">${escapeHtml(feedback.summary || '')}</p>
      ${count}${extra ? `<div class="case-list-wrap"><h4>Cases</h4>${extra}</div>` : ''}${retry}${diagnostics}`;
  }

  function feedbackBodyHtml(attempt, feedback) {
    const kind = attempt.exercise?.answerKind || 'explain';
    if (kind === 'code') return codeFeedbackHtml(feedback);
    if (feedback.kind === 'self-review') {
      const checklist = Array.isArray(feedback.checklist) && feedback.checklist.length
        ? `<ul class="self-review__list">${feedback.checklist.map(item => `<li>${escapeHtml(item)}</li>`).join('')}</ul>`
        : '';
      return `<h3 class="feedback__lead">Self-review</h3>
        <p class="feedback__detail">${escapeHtml(feedback.summary || 'Compare your answer with this checklist.')}</p>
        ${checklist}
        <div class="feedback__choice">
          <label for="ring-outcome">How did it go?</label>
          <select id="ring-outcome">
            <option value="">Choose an outcome</option>
            <option value="pass">Completed</option>
            <option value="partial">Partly completed</option>
            <option value="fail">Not completed</option>
          </select>
        </div>
        <p class="feedback__note">This is your own judgement, not a machine check. It is recorded as a self-review.</p>`;
    }
    const expected = feedback.expectedOutput !== undefined && feedback.expectedOutput !== null
      ? String(feedback.expectedOutput)
      : '';
    if (feedback.kind === 'correct') {
      return `<h3 class="feedback__lead">Output matches</h3>
        <p class="feedback__detail">Compared against the exercise output.</p>
        ${feedback.details ? `<p class="feedback__detail feedback__detail--muted">${escapeHtml(feedback.details)}</p>` : ''}`;
    }
    return `<h3 class="feedback__lead">${escapeHtml(feedback.summary || 'Output does not match')}</h3>
      ${expected ? outputRegionsHtml(attempt.answer || '', expected) : ''}
      ${feedback.details ? `<details class="feedback__details"><summary>How the output is produced</summary><p>${escapeHtml(feedback.details)}</p></details>` : ''}`;
  }

  function feedbackHtml() {
    const attempt = state.ring;
    if (!attempt) return '';
    const running = state.ringUi.check === 'running';
    if (running) {
      return `<p class="feedback__status"><span class="status-dot status-dot--pulse" aria-hidden="true"></span>Checking code…</p>
        <p class="feedback__detail">Checking your code against the test suite…</p>
        <div class="feedback__actions"><button class="button button--secondary" data-action="cancel-check">Cancel check</button></div>`;
    }
    const feedback = attempt.feedback;
    if (!feedback) return '';
    const tone = feedback.kind === 'correct' ? 'feedback--match'
      : feedback.kind === 'error' ? 'feedback--infra'
        : feedback.kind === 'self-review' ? 'feedback--self-review' : 'feedback--mismatch';
    const stale = answerIsStale() ? ' feedback--stale' : '';
    const heading = attempt.exercise?.answerKind === 'code' && feedback.kind === 'correct'
      ? '<h2 class="feedback__title">Passed the supplied tests</h2>'
      : `<h2 class="feedback__title">${feedback.kind === 'correct' ? 'Output matches' : feedback.kind === 'error' ? 'Could not run this check' : attempt.exercise?.answerKind === 'code' ? 'Code check' : 'Answer checked'}</h2>`;
    const sanitizer = attempt.exercise?.answerKind === 'code' && feedback.kind === 'correct'
      ? `<p class="feedback__detail">Passed all ${escapeHtml(String(Number(feedback.totalCount || 0)))} supplied test cases with AddressSanitizer and UndefinedBehaviorSanitizer.</p>
         <p class="feedback__detail feedback__detail--muted">${escapeHtml(feedback.summary || '')} These cases do not prove correctness for every input.</p>`
      : '';
    return `${heading}
      ${sanitizer}
      ${!sanitizer || attempt.exercise?.answerKind !== 'code' ? feedbackBodyHtml(attempt, feedback) : ''}`;
  }

  function renderResetConfirm() {
    const holder = document.getElementById('reset-confirm');
    if (!holder) return;
    if (!state.ringUi.resetConfirm) { holder.innerHTML = ''; return; }
    holder.innerHTML = `<div class="reset-confirm" role="group" aria-label="Confirm restore starter template">
      <p class="reset-confirm__message">Restore starter template?</p>
      <div class="reset-confirm__actions">
        <button class="button button--secondary" data-action="confirm-reset">Restore</button>
        <button class="button button--secondary" data-action="cancel-reset">Keep my edits</button>
      </div>
    </div>`;
  }

  // Everything except the answer textarea itself is synced here, so typing and
  // async responses never rebuild the editor DOM.
  function syncRingInteractive() {
    const attempt = state.ring;
    if (!attempt) return;
    const feedback = document.getElementById('ring-feedback');
    if (feedback) feedback.innerHTML = feedbackHtml();
    staleBanner();
    const running = state.ringUi.check === 'running';
    const check = document.getElementById('ring-check');
    if (check) {
      check.hidden = feedbackIsRecordable();
      check.textContent = ringCheckLabel();
      check.disabled = running || state.ringUi.closing || state.ringUi.resultState !== 'idle';
    }
    const save = document.getElementById('ring-save-result');
    if (save) {
      save.hidden = !feedbackIsRecordable();
      save.disabled = state.ringUi.closing;
    }
    const reset = document.getElementById('ring-reset');
    if (reset) reset.hidden = !starterAvailable();
    const undo = document.getElementById('ring-undo-reset');
    if (undo) undo.hidden = !state.ringUi.undoReset;
    const leave = document.getElementById('ring-save-leave');
    if (leave) leave.disabled = state.ringUi.closing;
    syncSaveStatus();
    const note = document.getElementById('ring-timer-note');
    if (note) note.textContent = timerNote();
  }

  function renderRing() {
    if (state.ringUi.result) { stopRingTimer(); renderResult(); return; }
    const attempt = state.ring;
    if (!attempt) {
      state.currentView = 'setup';
      viewRoot().innerHTML = renderToday();
      return;
    }

    const exercise = attempt.exercise || {};
    const answerKind = exercise.answerKind || 'explain';
    const answerLabel = answerKind === 'code' ? 'Your code' : 'Your answer';
    const modeText = attempt.mode === 'mock' ? 'Mock interview' : 'Practice';
    const twoColumn = answerKind !== 'explain';
    // The gutter is a second pre with the same font metrics, so numbers sit on
    // their lines without runtime syncing. aria-hidden keeps it out of the
    // region's reading order; the code pre remains the single label target.
    const source = exercise.code
      ? (() => {
          const count = String(exercise.code).split('\n').length;
          const numbers = Array.from({ length: count }, (_, i) => i + 1).join('\n');
          return `<div class="exercise-source">
           <p class="field-label" id="source-label">Source</p>
           <div class="exercise-source__frame">
             <pre class="exercise-source__gutter" aria-hidden="true">${numbers}</pre>
             <pre class="exercise-code" tabindex="0" role="region" aria-labelledby="source-label"><code>${highlightHtml(exercise.code)}</code></pre>
           </div>
         </div>`;
        })()
      : '';
    const format = String(exercise.placeholder || '').trim()
      ? `<p class="exercise-format">Answer format: ${escapeHtml(exercise.placeholder)}</p>`
      : '';
    const notes = String(attempt.notes || '');
    const divider = source && twoColumn
      ? `<div class="column-divider" id="column-divider" role="separator" tabindex="0" aria-orientation="vertical" aria-label="Resize source and answer panes" aria-valuemin="30" aria-valuemax="70"></div>`
      : '';
    const columnsClass = source && twoColumn ? ' exercise-columns--split' : '';
    const variantCount = Number(exercise.variantCount) || 0;
    const variantIndex = Number(exercise.variantIndex) || 0;
    const kicker = exercise.moduleTitle
      ? `<p class="exercise-heading__kicker">${escapeHtml(exercise.moduleTitle)}${variantCount > 1 ? ` · Variant ${variantIndex} of ${variantCount}` : ''}</p>`
      : '';

    viewRoot().innerHTML = `
      <section class="exercise-layout exercise-layout--${escapeHtml(answerKind)}${twoColumn ? ' exercise-layout--split' : ''}">
        <header class="exercise-heading">
          ${kicker}
          <h1 class="page-title" id="exercise-title" tabindex="-1">${escapeHtml(exercise.title || attempt.title)}</h1>
          <p class="exercise-heading__summary">${escapeHtml(exercise.summary || '')}</p>
        </header>
        <p class="exercise-status">
          <span class="exercise-status__mode">${escapeHtml(modeText)}</span>
          <span class="exercise-status__timer"><span id="ring-timer-value" class="mono">${escapeHtml(ringTimerText())}</span> <span id="ring-timer-note" class="exercise-status__note">${escapeHtml(timerNote())}</span></span>
          <span class="save-status" id="draft-status" role="status" aria-live="polite">Draft saved</span>
          <button id="draft-retry" class="button button--secondary save-status__retry" type="button" data-action="retry-save" hidden>Retry save</button>
        </p>
        ${isTimeUp() ? '<p class="exercise-timeup" id="ring-timeup" role="status">Time limit reached - you can still check and save your work</p>' : '<p class="exercise-timeup" id="ring-timeup" role="status" hidden></p>'}
        <section class="exercise-task">
          <p class="field-label">Task</p>
          <p class="ring-prompt">${escapeHtml(exercise.prompt || attempt.prompt)}</p>
          ${format}
        </section>
        <div class="exercise-columns${columnsClass}">
          ${source}
          ${divider}
          <div class="answer-field">
            <label for="ring-answer">${answerLabel}</label>
            <textarea id="ring-answer" rows="9" spellcheck="false" placeholder="${escapeHtml(exercise.placeholder || 'Write your answer here.')}">${escapeHtml(attempt.answer ?? '')}</textarea>
            <p class="answer-hint">Cmd+Enter to check</p>
            <p id="answer-hint" class="answer-hint answer-hint--error" role="alert" hidden></p>
          </div>
        </div>
        <details class="practice-notes"><summary>Add a note</summary>
          <label for="ring-notes">What to remember</label>
          <textarea id="ring-notes" class="notes-input" rows="3">${escapeHtml(notes)}</textarea>
        </details>
        <p id="feedback-banner" class="feedback__banner" role="status" hidden></p>
        <section class="feedback" id="ring-feedback" aria-live="polite"></section>
        <div id="reset-confirm"></div>
        <div class="action-row">
          <button class="button button--primary" id="ring-check" data-action="check-answer">${escapeHtml(ringCheckLabel())}</button>
          <button class="button button--primary" id="ring-save-result" data-action="save-result" hidden>Save result</button>
          <button class="button button--secondary" id="ring-reset" data-action="reset-starter" hidden>Reset to starter</button>
          <button class="button button--secondary" id="ring-undo-reset" data-action="undo-reset" hidden>Undo reset</button>
          <button class="button button--secondary" id="ring-save-leave" data-action="save-leave">Save and leave</button>
        </div>
      </section>`;

    syncRingInteractive();
    initColumnDivider();
    if (!attempt.paused) startRingTimer();
    else stopRingTimer();
  }

  // ---------------------------------------------------------------------------
  // Exercise column divider
  // ---------------------------------------------------------------------------

  // The divider is rebuilt with the rest of the workspace on every render, so
  // this wires fresh handlers each time and re-applies the saved ratio.
  function initColumnDivider() {
    const divider = document.getElementById('column-divider');
    if (!divider) return;
    const columns = divider.closest('.exercise-columns');
    if (!columns) return;
    let ratio = storedSourceRatio() ?? 0.5;
    const apply = () => {
      // Flex tracks need the fr unit on the substituted value, so the vars
      // carry "0.5fr"-style strings rather than bare numbers.
      columns.style.setProperty('--source-fr', `${ratio.toFixed(4)}fr`);
      columns.style.setProperty('--answer-fr', `${(1 - ratio).toFixed(4)}fr`);
      const percent = Math.round(ratio * 100);
      divider.setAttribute('aria-valuenow', String(percent));
      divider.setAttribute('aria-valuetext', `Source pane ${percent} percent`);
    };
    const setRatio = (value, persist) => {
      ratio = Math.min(SOURCE_RATIO_MAX, Math.max(SOURCE_RATIO_MIN, value));
      apply();
      if (persist) rememberSourceRatio(ratio);
    };
    apply();

    // Dragging measures the pointer against the columns box. The minmax(280px)
    // floors in the stylesheet keep both panes readable past the clamp ends.
    let dragging = false;
    divider.addEventListener('pointerdown', (event) => {
      if (event.button !== 0) return;
      dragging = true;
      divider.setPointerCapture(event.pointerId);
      divider.classList.add('column-divider--dragging');
      event.preventDefault();
    });
    divider.addEventListener('pointermove', (event) => {
      if (!dragging) return;
      const rect = columns.getBoundingClientRect();
      if (rect.width > 0) setRatio((event.clientX - rect.left) / rect.width, false);
    });
    const endDrag = () => {
      if (!dragging) return;
      dragging = false;
      divider.classList.remove('column-divider--dragging');
      rememberSourceRatio(ratio);
    };
    divider.addEventListener('pointerup', endDrag);
    divider.addEventListener('pointercancel', endDrag);

    divider.addEventListener('keydown', (event) => {
      if (event.key === 'ArrowLeft') { setRatio(ratio - 0.05, true); event.preventDefault(); }
      else if (event.key === 'ArrowRight') { setRatio(ratio + 0.05, true); event.preventDefault(); }
      else if (event.key === 'Home') { setRatio(0.5, true); event.preventDefault(); }
    });
    divider.addEventListener('dblclick', () => setRatio(0.5, true));
  }

  // ---------------------------------------------------------------------------
  // Coach panel
  // ---------------------------------------------------------------------------

  function railStatusLine() {
    if (state.assistant?.status === 'error') return 'Coach unavailable';
    return 'Coach ready';
  }

  // Rail mode line: what an ask does with the current mode.
  function railModeLine() {
    const mode = assistantMode();
    if (mode === 'mock') return 'Mock interview. Use Request help for a hint or answer.';
    if (mode === 'practice') return 'Questions count as help for this exercise.';
    return 'Ask freely. Nothing is graded here.';
  }

  function assistantMode() {
    if (state.ring && (state.ring.mode === 'practice' || state.ring.mode === 'mock')) return state.ring.mode;
    return 'learn';
  }

  const MOCK_RAIL_NOTE = 'Help during a mock goes through Request help. It gets recorded.';

  function helpActionsHtml() {
    if (!state.ring) return '';
    const mockOpen = assistantMode() === 'mock';
    if (mockOpen && !state.ringUi.helpOpen) {
      return '<button class="button button--secondary" data-action="request-help">Request help</button>';
    }
    if (state.rail.confirmingReveal && !state.ring.answerRevealed) {
      return `<div class="help-confirm" role="group" aria-label="Confirm showing the answer">
        <p class="help-confirm__message">Showing the answer will record this attempt as assisted.</p>
        <div class="help-confirm__actions">
          <button class="button button--secondary" data-action="ring-help" data-kind="answer">Show answer</button>
          <button class="button button--secondary" data-action="dismiss-reveal">Keep working</button>
        </div>
      </div>`;
    }
    return `${mockOpen ? '<p class="section-copy">This help will be recorded with your mock interview.</p>' : ''}
      <button class="button button--secondary" data-action="ring-help" data-kind="hint">Get a hint</button>
      <button class="button button--secondary help-action--lower" data-action="ring-help" data-kind="answer">Show answer</button>
      ${mockOpen ? '<button class="button button--secondary" data-action="dismiss-help">Cancel</button>' : ''}`;
  }

  function renderRailTranscript(options = {}) {
    const list = document.getElementById('rail-transcript');
    if (!list) return;
    const target = options.stickToBottom ? null : options.scrollTop;
    const persistedHelp = (state.ring?.helpHistory || []).filter(entry => entry.text).map(entry => ({
      role: entry.kind?.endsWith('-request') ? 'you' : 'coach',
      mode: assistantMode(),
      text: entry.kind === 'hint-request' ? 'Can I have a hint?'
        : entry.kind === 'answer-request' ? 'Show the answer.' : String(entry.text),
    }));
    const transient = state.rail.transcript.filter(entry => (entry.scope || null) === (state.ring?.id || null));
    const transcript = state.ring
      ? [...persistedHelp, ...transient.filter(entry => !persistedHelp.some(saved => saved.role === entry.role && saved.text === entry.text))]
      : transient;

    if (!transcript.length && !state.ring) {
      const empty = document.createElement('p');
      empty.className = 'rail__empty';
      empty.textContent = 'Ask a C++ question or work through an example.';
      list.appendChild(empty);
    }

    transcript.forEach((entry) => {
      const article = document.createElement('article');
      if (entry.role === 'you') article.className = 'rail__entry rail__entry--you';
      else if (entry.role === 'system') article.className = 'rail__entry rail__entry--note';
      else article.className = 'rail__entry';

      const label = document.createElement('div');
      label.className = 'rail__entry-label';
      if (entry.role === 'you') label.textContent = `You · ${modeLabel(entry.mode)}`;
      else if (entry.role === 'system') label.textContent = 'Note';
      else label.textContent = 'Coach';
      article.appendChild(label);

      const body = document.createElement('div');
      body.className = entry.failed ? 'rail__entry-body rail__entry-body--failed' : 'rail__entry-body';
      appendAssistantBody(body, entry.text);
      article.appendChild(body);

      list.appendChild(article);
      if (entry.failed && entry.question) {
        const retry = document.createElement('button');
        retry.type = 'button';
        retry.className = 'button button--secondary';
        retry.dataset.action = 'retry-question';
        retry.textContent = 'Retry';
        retry.addEventListener('click', () => {
          state.rail.draft = entry.question;
          renderRail();
          document.getElementById('rail-input')?.focus();
        });
        article.appendChild(retry);
      }
    });

    if (state.rail.pending && state.rail.purpose !== 'check') {
      const pending = document.createElement('p');
      pending.className = 'rail__pending';
      pending.textContent = 'Coach is answering…';
      list.appendChild(pending);
    }

    if (target === null || target === undefined) list.scrollTop = list.scrollHeight;
    else list.scrollTop = target;
  }

  function syncAssistantMode() {
    const mode = assistantMode();
    const line = document.getElementById('rail-mode');
    if (line) line.textContent = railModeLine();

    const mockOpen = mode === 'mock';
    const input = document.getElementById('rail-input');
    if (input) input.disabled = mockOpen;
    const askButton = document.getElementById('rail-ask');
    if (askButton) askButton.disabled = mockOpen || state.rail.pending;
    const note = document.getElementById('rail-note');
    if (note) note.textContent = mockOpen ? MOCK_RAIL_NOTE : 'Cmd+Enter sends';
    const status = document.getElementById('rail-status');
    if (status) status.textContent = railStatusLine();
  }

  function renderRail() {
    const rail = railRoot();
    if (!rail) return;

    const previousList = document.getElementById('rail-transcript');
    const previousScroll = previousList ? previousList.scrollTop : 0;
    const nearBottom = previousList ? (previousList.scrollHeight - previousList.scrollTop - previousList.clientHeight) <= 48 : true;
    const previousInput = document.getElementById('rail-input');
    const hadFocus = Boolean(previousInput) && document.activeElement === previousInput;
    const caret = previousInput ? previousInput.selectionStart : 0;

    const collapsed = state.rail.collapsed;
    const mockOpen = assistantMode() === 'mock';
    state.rail.renderedScope = state.ring?.id || 'learn';
    const shell = appShell();
    if (shell) shell.classList.toggle('app-shell--coach-open', !collapsed);

    rail.innerHTML = `
      <div class="rail__head">
        <div>
          <h2 class="rail__title">Coach</h2>
          <p class="rail__status" id="rail-status" role="status" aria-live="polite">${escapeHtml(railStatusLine())}</p>
        </div>
        <button class="button button--secondary" data-action="toggle-rail" aria-controls="rail-root" aria-expanded="${String(!collapsed)}">Close coach</button>
      </div>
      <div class="rail__body">
        <p id="rail-mode" class="rail__mode">${escapeHtml(railModeLine())}</p>
        ${state.ring ? `<div class="coach-help-actions">${helpActionsHtml()}</div>` : ''}
        <div class="rail__transcript" id="rail-transcript" role="log" aria-label="Coach conversation"></div>
        <form class="rail__form" data-form="rail">
          <label for="rail-input">Ask the coach</label>
          <textarea id="rail-input" class="rail__input" rows="3" ${mockOpen ? 'disabled' : ''} placeholder="Ask about this exercise.">${escapeHtml(state.rail.draft)}</textarea>
          <div class="rail__form-actions">
            <span id="rail-note" class="rail__hint">${mockOpen ? MOCK_RAIL_NOTE : 'Cmd+Enter sends'}</span>
            <span class="rail__buttons">
              ${state.rail.pending ? '<button class="button button--secondary" type="button" data-action="cancel-response">Cancel response</button>' : ''}
              <button id="rail-ask" class="button button--secondary" type="submit" ${mockOpen || state.rail.pending ? 'disabled' : ''}>Ask</button>
            </span>
          </div>
        </form>
      </div>`;

    syncCoachVisibility();
    const stick = nearBottom || state.rail.justSubmitted;
    state.rail.justSubmitted = false;
    renderRailTranscript({ stickToBottom: stick, scrollTop: previousScroll });
    syncAssistantMode();
    fitCoach();
    updateCoachStatus();
    if (hadFocus) {
      const next = document.getElementById('rail-input');
      if (next && !next.disabled) { next.focus(); next.setSelectionRange(caret, caret); }
    }
  }

  function fitCoach() {
    const panel = railRoot();
    if (!panel || state.rail.collapsed) return;
    if (isNarrow()) { panel.style.height = ''; return; }
    panel.style.height = `${Math.max(220, window.innerHeight - Math.max(16, panel.getBoundingClientRect().top) - 16)}px`;
  }

  // ---------------------------------------------------------------------------
  // Result confirmation
  // ---------------------------------------------------------------------------

  const OUTCOME_LABELS = { pass: 'Completed', partial: 'Partly completed', fail: 'Not completed' };

  function renderResult() {
    const result = state.ringUi.result || {};
    const summary = result.summary || {};
    const outcome = OUTCOME_LABELS[summary.outcome || result.outcome] || 'Recorded';
    const verified = Boolean(summary.verified);
    const reviewWindow = formatReviewWindow(summary.nextReview);
    const recommendation = state.queue.top;
    const primary = outcome === 'Completed' && recommendation
      ? `<button class="button button--primary" data-action="next-exercise">Next exercise</button>`
      : `<button class="button button--primary" data-action="leave-ring">Back to today</button>`;
    const repeat = Number(result.variantCount) > 1
      ? `<button class="button button--secondary" data-action="try-another-variant">Try another variant</button>`
      : `<button class="button button--secondary" data-action="try-again-exercise">Try this exercise again</button>`;
    const secondary = outcome === 'Completed'
      ? `<button class="button button--secondary" data-action="leave-ring">Back to today</button>
         ${repeat}`
      : `${repeat}
         <button class="button button--secondary" data-action="view-saved-result">View the saved result in History</button>`;

    viewRoot().innerHTML = `<section class="page-stack result-summary">
      <h1 class="page-title">Practice saved</h1>
      <section class="card">
        <h2 class="section-title">${escapeHtml(outcome)}</h2>
        <dl class="fact-list">
          <div class="fact"><dt>Outcome</dt><dd>${escapeHtml(outcome)}</dd></div>
          <div class="fact"><dt>Verification source</dt><dd>${verified ? 'Checked against the exercise output or test cases' : 'Recorded from your self-review'}</dd></div>
          <div class="fact"><dt>Assistance</dt><dd>${escapeHtml(result.assistance || 'No help used')}</dd></div>
          <div class="fact"><dt>Next review</dt><dd>${reviewWindow ? escapeHtml(reviewWindow) : 'Not scheduled yet'}</dd></div>
        </dl>
      </section>
      <div class="action-row">
        ${primary}
        ${secondary}
        ${recommendation ? '' : '<button class="button button--secondary" data-action="retry-bootstrap">Retry loading recommendations</button>'}
      </div>
    </section>`;
  }

  // ---------------------------------------------------------------------------
  // History
  // ---------------------------------------------------------------------------

  const BANK_OUTCOME_LABELS = {
    'solved clean': 'Completed independently',
    'solved messy': 'Completed with help',
    partial: 'Partly completed',
    failed: 'Not completed',
  };
  const LEGACY_OUTCOME_LABELS = {
    'solved clean': 'Solved clean',
    'solved messy': 'Solved messy',
    partial: 'Partly completed',
    failed: 'Not completed',
  };

  function outcomeLabel(record, result) {
    const map = record?.isBankAttempt ? BANK_OUTCOME_LABELS : LEGACY_OUTCOME_LABELS;
    return map[String(result || '')] || String(result || 'Not recorded');
  }

  function renderHistory() {
    if (!state.bootstrap) {
      viewRoot().innerHTML = `<section class="page-stack history-view"><h1 class="page-title">History</h1><div class="empty-state" aria-busy="true"><p class="muted">Loading saved practice…</p></div></section>`;
      return;
    }
    if (!state.bootstrap.ok) {
      viewRoot().innerHTML = `<section class="page-stack history-view"><h1 class="page-title">History</h1>
        <div class="error-state" role="alert"><p>History could not load. ${escapeHtml(state.bootstrap.error || '')}</p>
        <button class="button button--primary" data-action="retry-bootstrap">Try again</button></div></section>`;
      return;
    }
    if (!state.history.length) {
      viewRoot().innerHTML = `<section class="page-stack history-view"><h1 class="page-title">History</h1>
        <div class="empty-state"><p>No practice saved yet.</p>
        <p class="muted">Saved results from bank attempts and timed reviews appear here.</p>
        <button class="button button--primary" data-action="leave-ring">Back to today</button></div></section>`;
      return;
    }

    const selectedIndex = Math.min(Math.max(0, state.selectedHistoryIndex), state.history.length - 1);
    state.selectedHistoryIndex = selectedIndex;
    const selected = state.history[selectedIndex];
    const sessionList = state.history.map((session, index) => `
      <button class="session-list__item ${index === selectedIndex ? 'is-active' : ''}" data-action="select-session" data-index="${index}" aria-current="${index === selectedIndex ? 'true' : 'false'}">
        <span class="session-list__title">${escapeHtml(session.displayTitle || session.fileName)}</span>
        <span class="session-list__meta">${escapeHtml(session.date)} · ${escapeHtml(session.modeName)} · ${escapeHtml(formatElapsed(session.elapsedSeconds))} · ${escapeHtml(outcomeLabel(session, outcomeField(session)))}</span>
      </button>`).join('');

    const questions = (selected.questions || []).map((question) => `
      <div class="question-list__row">
        <strong>${escapeHtml(question.title || question.slug)}</strong>
        <span class="muted">${escapeHtml(question.category || '')}${question.category ? ' • ' : ''}${escapeHtml(outcomeLabel(selected, question.result))}</span>
      </div>`).join('');

    const evidence = String(selected.evidenceExcerpt || '').trim()
      ? `<section class="evidence"><h3 class="section-title">Retained evidence excerpt</h3>
           <pre class="entry-block" tabindex="0" role="region" aria-label="Retained evidence excerpt">${escapeHtml(selected.evidenceExcerpt)}</pre></section>`
      : `<p class="muted">Detailed answer and review evidence was not retained with this session record.</p>`;
    const assistance = String(selected.assistanceSummary || '').trim()
      ? `<p class="muted">Recorded assistance: ${escapeHtml(selected.assistanceSummary)}</p>`
      : `<p class="muted">Assistance was not recorded with this session record.</p>`;

    viewRoot().innerHTML = `<section class="page-stack history-view">
      <h1 class="page-title">History</h1>
      <div class="history-layout">
        <section class="card">
          <h2 class="section-title">Saved sessions</h2>
          <p class="section-copy">Newest sessions first.</p>
          <div class="session-list" id="session-list">${sessionList}</div>
        </section>
        <section class="card detail-stack">
          <h2 class="section-title">${escapeHtml(selected.displayTitle || selected.fileName)}</h2>
          <p class="section-copy">${escapeHtml(selected.summary || '')}</p>
          <div class="detail-grid">
            <div class="detail-item"><span class="detail-item__label">Date</span>${escapeHtml(selected.date)}</div>
            <div class="detail-item"><span class="detail-item__label">Mode</span>${escapeHtml(selected.modeName)}</div>
            <div class="detail-item"><span class="detail-item__label">Elapsed</span>${escapeHtml(formatElapsed(selected.elapsedSeconds))}</div>
            <div class="detail-item"><span class="detail-item__label">Outcome</span>${escapeHtml(outcomeLabel(selected, outcomeField(selected)))}</div>
          </div>
          <div class="question-list">${questions}</div>
          ${assistance}
          ${evidence}
          <details class="technical-details"><summary>Technical details</summary>
            <p class="mono">${escapeHtml(selected.fileName || '')}</p>
            <p class="mono">${escapeHtml(selected.startedAt || '')}</p>
          </details>
        </section>
      </div></section>`;

    const list = document.getElementById('session-list');
    if (list) list.scrollTop = state.historyScrollTop;
  }

  function outcomeField(session) {
    const results = (session.questions || []).map(question => question.result).filter(Boolean);
    if (!results.length) return '';
    if (results.every(result => result === results[0])) return results[0];
    return 'partial';
  }

  // ---------------------------------------------------------------------------
  // Roadmap
  // ---------------------------------------------------------------------------

  function stageLabel(stage) {
    if (stage.state === 'Current step') return 'Current stage';
    if (stage.state === 'Earlier step') return 'Earlier step';
    if (stage.state === 'Optional') return stage.defaultStatus === 'Deferred' ? 'Deferred' : 'Optional';
    if (stage.defaultStatus === 'Locked') return 'Later';
    return 'Up next';
  }

  function stageModifier(stage) {
    if (stage.state === 'Current step') return 'current';
    if (stage.state === 'Earlier step') return 'earlier';
    if (stage.state === 'Optional') return stage.defaultStatus === 'Deferred' ? 'deferred' : 'optional';
    return 'upcoming';
  }

  function statusChipHtml(row) {
    const status = row.deferred ? 'deferred' : (row.status || 'new');
    return `<span class="status-chip status-chip--${escapeHtml(status)}">${status === 'deferred' ? 'Deferred' : escapeHtml(status)}</span>`;
  }

  function anchorRowHtml(row) {
    const title = row.title || row.id;
    const open = openAttemptForBank(row.id);
    const variants = Number(row.variantCount) || 0;
    const action = open
      ? `<button class="button button--secondary" data-action="resume" data-attempt-id="${escapeHtml(open.id)}" aria-label="Resume ${escapeHtml(row.id)}">Resume</button>`
      : `<button class="button button--secondary" data-action="start-attempt" data-bank-id="${escapeHtml(row.id)}" data-mode="practice" aria-label="Start ${escapeHtml(row.id)}">Start</button>`;
    const fresh = open && variants > 1
      ? `<button class="button button--secondary" data-action="start-fresh" data-bank-id="${escapeHtml(row.id)}" aria-label="New variant for ${escapeHtml(row.id)}">New variant</button>`
      : '';
    const count = variants > 1 ? `<span class="anchor-row__variants">${variants} variants</span>` : '';
    return `<li class="anchor-row" data-bank-id="${escapeHtml(row.id)}">
      <span class="anchor-row__id">${escapeHtml(row.id)}</span>
      <span class="anchor-row__title">${escapeHtml(title)}</span>
      ${count}
      ${statusChipHtml(row)}
      ${action}
      ${fresh}
    </li>`;
  }

  function anchorProgressLabel(rows) {
    const counts = rows.reduce((acc, row) => {
      const status = row.deferred ? 'deferred' : (row.status || 'new');
      acc[status] = (acc[status] || 0) + 1;
      return acc;
    }, {});
    return Object.entries(counts).map(([status, count]) => `${count} ${status}`).join(' · ');
  }

  function stageNodeHtml(stage, expanded) {
    const anchors = Array.isArray(stage.anchorRows) ? stage.anchorRows : [];
    const anchorProgress = anchors.length
      ? `<span class="stage-progress" aria-hidden="true" title="${escapeHtml(anchorProgressLabel(anchors))}">${anchors.map((row) => {
          const status = row.deferred ? 'deferred' : (row.status || 'new');
          return `<span class="stage-progress__seg stage-progress__seg--${escapeHtml(status)}"></span>`;
        }).join('')}</span>`
      : '';
    const anchorSection = anchors.length
      ? `<details class="stage-node__details" ${expanded ? 'open' : ''}>
          <summary>${anchors.length} anchor ${anchors.length === 1 ? 'prompt' : 'prompts'}</summary>
          <ul class="stage-anchors">${anchors.map(anchorRowHtml).join('')}</ul>
        </details>`
      : '';
    return `<li class="stage-node stage-node--${stageModifier(stage)}" data-stage="${escapeHtml(String(stage.number))}">
      <div class="stage-node__marker" aria-hidden="true"><span class="stage-node__number">${escapeHtml(String(stage.number))}</span></div>
      <div class="stage-node__body">
        <h2 class="stage-node__title">${escapeHtml(stage.title || '')} <span class="stage-node__status">${escapeHtml(stageLabel(stage))}</span>${anchorProgress}</h2>
        ${stage.anchors ? `<p class="stage-node__meta"><span class="meta-label">Anchors:</span> ${escapeHtml(stage.anchors)}</p>` : ''}
        ${stage.readyGate ? `<p class="stage-node__gate"><span class="meta-label">Ready gate:</span> ${escapeHtml(stage.readyGate)}</p>` : ''}
        ${stage.calibrationPrerequisite ? `<p class="stage-node__calibration">${escapeHtml(stage.calibrationPrerequisite)}</p>` : ''}
        ${anchorSection}
        ${stage.details ? `<details class="stage-node__details"><summary>What this stage asks for</summary><p>${escapeHtml(stage.details)}</p></details>` : ''}
        ${stage.state === 'Current step' ? '<p class="stage-node__review">Readiness needs review. Compare your recorded work with the requirements above.</p>' : ''}
      </div>
    </li>`;
  }

  function renderRoadmap() {
    if (!state.roadmapMeta || state.roadmapMeta.ok === false) {
      const error = state.roadmapMeta?.error || 'The roadmap file could not be read.';
      viewRoot().innerHTML = `<section class="page-stack"><h1 class="page-title">Roadmap</h1>
        <div class="error-state" role="alert">
          <h2 class="section-title">Could not load the roadmap</h2>
          <p class="muted">${escapeHtml(error)}</p>
          <button class="button button--primary" data-action="retry-bootstrap">Try again</button>
        </div></section>`;
      return;
    }

    const stages = state.roadmap || [];
    const current = stages.find((stage) => stage.state === 'Current step') || stages[0] || null;
    const solid = state.roadmapMeta?.solidRuleSummary || '';

    viewRoot().innerHTML = `<section class="page-stack">
      <h1 class="page-title">Roadmap</h1>
      ${stages.length
        ? `<ol class="stage-path">${stages.map((stage) => stageNodeHtml(stage, stage === current)).join('')}</ol>`
        : '<div class="empty-state"><p>The roadmap has no stages yet.</p></div>'}
      <p class="stage-path__note">Stages are route order, not permission. Practice any row from the Library at any time.</p>
      ${solid ? `<section class="card policy-key"><h2 class="section-title">Policy key</h2>
        <p class="muted">A prompt is <strong>solid</strong> after ${escapeHtml(solid)} An <strong>independent review</strong> is one recorded without hints or a revealed answer.</p></section>` : ''}
    </section>`;
  }

  // ---------------------------------------------------------------------------
  // Custom review (legacy timed review)
  // ---------------------------------------------------------------------------

  function currentTimerMinutes() {
    return state.custom.timerPreset === 'custom' ? Number(state.custom.timerMinutes) : Number(state.custom.timerPreset);
  }

  function currentQuestionCount() {
    return state.custom.countPreset === 'custom' ? Number(state.custom.questionCount) : Number(state.custom.countPreset);
  }

  function presetSummary(name) {
    if (name === 'Light Review') return '15 min • 1 question • Easy / Medium';
    if (name === 'Standard Interview') return '30 min • 2 questions • Medium-focused';
    return '45 min • 3 questions • Medium / Hard';
  }

  function selectedCategoriesArray() {
    return Array.from(state.selectedCategories.values()).sort();
  }

  function customPanelHtml() {
    if (state.currentTest) {
      return `<section class="card"><p>Your timed review is still open. Finish it before starting another.</p>
        <button class="button button--primary" data-action="resume-review">Resume review</button></section>`;
    }
    const data = state.bootstrap || {};
    const categories = data.categories || [];
    const questionLibrary = data.questionLibrary || [];
    const presetMode = state.modeType === 'preset';

    const customFields = `
      <div class="field-grid">
        <div class="field">
          <label for="timerPreset">Timer</label>
          <div class="control-shell control-shell--select">
            <select id="timerPreset" data-field="timerPreset">
              <option value="15" ${state.custom.timerPreset === '15' ? 'selected' : ''}>15 min</option>
              <option value="30" ${state.custom.timerPreset === '30' ? 'selected' : ''}>30 min</option>
              <option value="45" ${state.custom.timerPreset === '45' ? 'selected' : ''}>45 min</option>
              <option value="custom" ${state.custom.timerPreset === 'custom' ? 'selected' : ''}>Custom</option>
            </select>
          </div>
        </div>
        ${state.custom.timerPreset === 'custom'
          ? `<div class="field"><label for="timerCustom">Custom minutes</label><div class="control-shell control-shell--number"><input id="timerCustom" data-field="timerMinutes" type="number" min="1" max="240" value="${escapeHtml(String(state.custom.timerMinutes))}" /></div></div>`
          : '<div></div>'}
        <div class="field">
          <label for="difficultyFilter">Difficulty</label>
          <div class="control-shell control-shell--select">
            <select id="difficultyFilter" data-field="difficultyFilter" ${state.library.selected.length ? 'disabled' : ''}>
              <option value="Any" ${state.custom.difficultyFilter === 'Any' ? 'selected' : ''}>Any / Mixed</option>
              <option value="Easy" ${state.custom.difficultyFilter === 'Easy' ? 'selected' : ''}>Easy</option>
              <option value="Medium" ${state.custom.difficultyFilter === 'Medium' ? 'selected' : ''}>Medium</option>
              <option value="Hard" ${state.custom.difficultyFilter === 'Hard' ? 'selected' : ''}>Hard</option>
            </select>
          </div>
        </div>
        <div class="field">
          <label for="countPreset">Question count</label>
          <div class="control-shell control-shell--select">
            <select id="countPreset" data-field="countPreset" ${state.library.selected.length ? 'disabled' : ''}>
              <option value="1" ${state.custom.countPreset === '1' ? 'selected' : ''}>1</option>
              <option value="2" ${state.custom.countPreset === '2' ? 'selected' : ''}>2</option>
              <option value="3" ${state.custom.countPreset === '3' ? 'selected' : ''}>3</option>
              <option value="custom" ${state.custom.countPreset === 'custom' ? 'selected' : ''}>Custom</option>
            </select>
          </div>
        </div>
        ${state.custom.countPreset === 'custom'
          ? `<div class="field"><label for="countCustom">Custom count</label><div class="control-shell control-shell--number"><input id="countCustom" data-field="questionCount" type="number" min="1" max="50" value="${escapeHtml(String(state.custom.questionCount))}" ${state.library.selected.length ? 'disabled' : ''} /></div></div>`
          : '<div></div>'}
      </div>`;

    const presets = ['Light Review', 'Standard Interview', 'Start Praying'].map((name) => `
      <button class="preset-card ${state.selectedPreset === name ? 'is-selected' : ''}" data-action="select-preset" data-preset="${escapeHtml(name)}">
        <span class="preset-card__title">${escapeHtml(name)}</span>
        <span class="preset-card__summary">${escapeHtml(presetSummary(name))}</span>
      </button>`).join('');

    const categoryButtons = categories.map((category) => `
      <button class="chip-button ${state.selectedCategories.has(category.name) ? 'is-active' : ''}" data-action="toggle-category" data-category="${escapeHtml(category.name)}">
        <span>${escapeHtml(category.name)}</span>
        <span class="chip-button__meta">${escapeHtml(String(category.count))} questions</span>
      </button>`).join('');

    const problems = state.libraryData?.problems || [];
    const selected = state.library.selected;
    const selectedHtml = selected.length
      ? `<ul class="review-selected" id="review-selected">${selected.map((slug) => {
          const problem = problems.find((item) => item.slug === slug);
          return `<li class="review-selected__item">
            <span>${escapeHtml(problem?.title || slug)}</span>
            <button class="button button--secondary" data-action="library-toggle-problem" data-slug="${escapeHtml(slug)}">Remove</button>
          </li>`;
        }).join('')}</ul>
        <button class="button button--secondary" data-action="clear-review-selection">Clear selection</button>`
      : '<p class="section-copy" id="review-selected-empty">No problems selected. A review picks from your solved pool by category, or add specific problems from the Problems tab.</p>';

    const selectedNote = selected.length
      ? '<p class="section-copy">Your selection replaces difficulty and question count. Clear it to change those controls; the timer still applies.</p>'
      : '';

    return `
      <div class="setup-shell">
        <div class="setup-top">
          <section class="card mode-card">
            <h2 class="section-title">Review mode</h2>
            <p class="section-copy">Preset for quick starts. Custom for manual control.</p>
            <div class="segmented" role="group" aria-label="Review mode type">
              <button class="${state.modeType === 'custom' ? 'is-active' : ''}" data-action="set-mode" data-mode="custom">Custom</button>
              <button class="${state.modeType === 'preset' ? 'is-active' : ''}" data-action="set-mode" data-mode="preset">Preset</button>
            </div>
            ${presetMode ? `<div class="preset-grid">${presets}</div>` : customFields}
            <div class="action-row">
              <button class="button button--secondary" data-action="open-history">Open history</button>
              <button class="button button--primary" data-action="start-review">Start review test</button>
            </div>
          </section>
          ${renderQuestionLibrary(questionLibrary)}
        </div>
        <section class="card">
          <h2 class="section-title">Categories</h2>
          <p class="section-copy">Limit the review pool by topic.</p>
          <div class="chip-actions">
            <button class="button button--secondary" data-action="select-all-categories">Select all</button>
            <button class="button button--secondary" data-action="clear-categories">Clear all</button>
          </div>
          <div class="chip-grid">${categoryButtons}</div>
        </section>
        <section class="card">
          <h2 class="section-title">Selected problems</h2>
          ${selectedNote}
          ${selectedHtml}
        </section>
      </div>`;
  }

  function matchesSearch(text, search) {
    return !search || String(text).toLowerCase().includes(search);
  }

  function libraryCountText(shown, total, capped) {
    const head = capped ? `Showing the first 200 of ${total} matches` : `${total} ${total === 1 ? 'entry' : 'entries'}`;
    return shown === 0 ? 'No matches' : head;
  }

  function libraryEmptyHtml(scope, search) {
    return `<li class="empty-state">${search ? `No ${scope} match this search.` : `No ${scope} are available.`}</li>`;
  }

  function problemRowHtml(problem) {
    const selected = state.library.selected.includes(problem.slug);
    const solved = problem.solved ? `solved · ${Number(problem.submissionCount || 0)} submission${Number(problem.submissionCount || 0) === 1 ? '' : 's'}` : 'not solved yet';
    return `<li class="library-item" data-library-kind="problem" data-library-id="${escapeHtml(problem.slug)}">
      <div class="library-item__body">
        <span class="library-item__title">${escapeHtml(problem.title || problem.slug)}</span>
        <span class="library-item__meta">${escapeHtml(problem.category || 'Uncategorised')} · ${escapeHtml(problem.difficulty || 'Unknown')} · ${escapeHtml(solved)}</span>
      </div>
      <div class="library-item__actions">
        <button class="button button--secondary" data-action="library-toggle-problem" data-slug="${escapeHtml(problem.slug)}">${selected ? 'Remove' : 'Add to review'}</button>
        <button class="button button--secondary" data-action="open-url" data-url="${escapeHtml(problem.neetcodeUrl)}" aria-label="Open ${escapeHtml(problem.title || problem.slug)} on NeetCode">Open on NeetCode</button>
      </div>
    </li>`;
  }

  function bankRowHtml(row) {
    const title = row.title || row.prompt || row.id;
    const open = openAttemptForBank(row.id);
    const variants = Number(row.variantCount) || 0;
    const variantNote = variants > 1 ? ` · ${variants} variants` : '';
    const deferredNote = row.deferred ? '<span class="library-item__note">Opt-in practice. The default route does not select these.</span>' : '';
    const practice = open
      ? `<button class="button button--secondary" data-action="resume" data-attempt-id="${escapeHtml(open.id)}" aria-label="Resume ${escapeHtml(row.id)}">Resume practice</button>`
      : `<button class="button button--secondary" data-action="start-attempt" data-bank-id="${escapeHtml(row.id)}" data-mode="practice" aria-label="Start ${escapeHtml(row.id)}">Start practice</button>`;
    const fresh = open && variants > 1
      ? `<button class="button button--secondary" data-action="start-fresh" data-bank-id="${escapeHtml(row.id)}" aria-label="New variant for ${escapeHtml(row.id)}">New variant</button>`
      : '';
    return `<li class="library-item" data-library-kind="bank" data-library-id="${escapeHtml(row.id)}">
      <div class="library-item__body">
        <span class="library-item__title"><span class="library-item__id">${escapeHtml(row.id)}</span> ${escapeHtml(title)}</span>
        <span class="library-item__meta">${escapeHtml(row.bank || '')} · ${escapeHtml(row.mode || 'practice')} · ${escapeHtml(row.difficulty || 'unrated')}${escapeHtml(variantNote)}</span>
        <span class="library-item__badges">${statusChipHtml(row)}${row.exerciseKind ? `<span class="status-chip status-chip--kind">${escapeHtml(row.exerciseKind)}</span>` : ''}</span>
        ${deferredNote}
      </div>
      <div class="library-item__actions">
        ${practice}
        ${fresh}
        <button class="button button--secondary" data-action="start-attempt" data-bank-id="${escapeHtml(row.id)}" data-mode="mock" aria-label="Mock interview on ${escapeHtml(row.id)}">Mock</button>
      </div>
    </li>`;
  }

  function lessonRowHtml(lesson, bankById) {
    const bankRow = bankById.get(lesson.bankId);
    const rungs = (lesson.rungs || []).map((rung) => rung.title
      ? `<span class="lesson-rung" title="${escapeHtml(rung.title)}">${escapeHtml(rung.id)}</span>`
      : `<span class="lesson-rung">${escapeHtml(rung.id)}</span>`).join('');
    return `<li class="library-item" data-library-kind="lesson" data-library-id="${escapeHtml(lesson.id)}">
      <div class="library-item__body">
        <span class="library-item__title">${escapeHtml(lesson.id)} ${escapeHtml(lesson.title || '')}</span>
        <span class="library-item__meta">Lesson ${escapeHtml(String(lesson.order))}${rungs ? ` · rungs: ${rungs}` : ''}</span>
        <span class="library-item__badges">${bankRow ? statusChipHtml(bankRow) : ''}</span>
      </div>
      <div class="library-item__actions">
        <button class="button button--secondary" data-action="start-attempt" data-bank-id="${escapeHtml(lesson.bankId)}" data-mode="practice" aria-label="Start ${escapeHtml(lesson.id)}">Start practice</button>
      </div>
    </li>`;
  }

  function libraryRowsFor(data) {
    const tab = state.library.tab;
    const search = state.library.search.trim().toLowerCase();

    if (tab === 'banks') {
      const bank = state.library.bank;
      const difficulty = state.library.difficulty;
      const status = state.library.status;
      const matches = (data.banks || []).filter((row) =>
        (bank === 'All' || row.bank === bank)
        && (difficulty === 'All' || row.difficulty === difficulty)
        && (status === 'All' || (status === 'deferred' ? row.deferred : row.status === status))
        && matchesSearch(`${row.id} ${row.prompt} ${row.bank} ${row.passCondition}`, search));
      const capped = matches.slice(0, 200);
      return {
        rows: capped.length ? capped.map(bankRowHtml).join('') : libraryEmptyHtml('bank rows', search),
        countText: libraryCountText(capped.length, matches.length, matches.length > 200),
      };
    }

    if (tab === 'lessons') {
      const bankById = new Map((data.banks || []).map((row) => [row.id, row]));
      const matches = (data.lessons || []).filter((lesson) =>
        matchesSearch(`${lesson.id} ${lesson.title} ${(lesson.rungs || []).map((rung) => rung.id).join(' ')}`, search));
      return {
        rows: matches.length ? matches.map((lesson) => lessonRowHtml(lesson, bankById)).join('') : libraryEmptyHtml('lessons', search),
        countText: libraryCountText(matches.length, matches.length, false),
      };
    }

    const difficulty = state.library.difficulty;
    const matches = (data.problems || []).filter((problem) =>
      (difficulty === 'All' || problem.difficulty === difficulty)
      && matchesSearch(`${problem.title} ${problem.slug} ${problem.category}`, search));
    const capped = matches.slice(0, 200);
    return {
      rows: capped.length ? capped.map(problemRowHtml).join('') : libraryEmptyHtml('problems', search),
      countText: libraryCountText(capped.length, matches.length, matches.length > 200),
    };
  }

  function libraryTabsHtml() {
    const tabs = [['problems', 'Problems'], ['banks', 'Banks'], ['lessons', 'Lessons'], ['review', 'Timed review']];
    return tabs.map(([key, label]) => `<button type="button" role="tab" id="library-tab-${key}" aria-controls="library-panel" class="library-tab ${state.library.tab === key ? 'is-active' : ''}"
      data-action="library-tab" data-library-tab="${key}" aria-selected="${state.library.tab === key ? 'true' : 'false'}" tabindex="${state.library.tab === key ? '0' : '-1'}">${label}</button>`).join('');
  }

  function libraryFiltersHtml(data) {
    const options = (values, current) => values.map((value) =>
      `<option value="${escapeHtml(value)}" ${current === value ? 'selected' : ''}>${escapeHtml(value)}</option>`).join('');
    const difficulty = options(['All', 'Easy', 'Medium', 'Hard'], state.library.difficulty);

    if (state.library.tab === 'banks') {
      const banks = ['All', ...Array.from(new Set((data.banks || []).map((row) => row.bank).filter(Boolean))).sort()];
      const statuses = ['All', 'new', 'drilling', 'solid', 'deferred'];
      return `<div class="library-filters">
        <div class="field">
          <label for="library-bank">Bank</label>
          <div class="control-shell control-shell--select"><select id="library-bank" data-field="libraryBank">${options(banks, state.library.bank)}</select></div>
        </div>
        <div class="field">
          <label for="library-difficulty">Difficulty</label>
          <div class="control-shell control-shell--select"><select id="library-difficulty" data-field="libraryDifficulty">${options(['All', 'foundation', 'intermediate', 'advanced'], state.library.difficulty)}</select></div>
        </div>
        <div class="field">
          <label for="library-status">Status</label>
          <div class="control-shell control-shell--select"><select id="library-status" data-field="libraryStatus">${options(statuses, state.library.status)}</select></div>
        </div>
      </div>`;
    }
    if (state.library.tab === 'lessons') return '';
    return `<div class="library-filters">
      <div class="field">
        <label for="library-difficulty">Difficulty</label>
        <div class="control-shell control-shell--select"><select id="library-difficulty" data-field="libraryDifficulty">${difficulty}</select></div>
      </div>
    </div>`;
  }

  function refreshLibraryList() {
    const data = state.libraryData;
    if (!data) return;
    const list = document.getElementById('library-list');
    const count = document.getElementById('library-count');
    if (!list) return;
    const rendered = libraryRowsFor(data);
    list.innerHTML = rendered.rows;
    if (count) count.textContent = rendered.countText;
  }

  function renderLibrary() {
    const data = state.libraryData;
    if (!data || data.ok === false) {
      const error = data?.error || 'The library data is missing from this response.';
      viewRoot().innerHTML = `<section class="page-stack"><h1 class="page-title">Library</h1>
        <div class="error-state" role="alert">
          <h2 class="section-title">Could not load the library</h2>
          <p class="muted">${escapeHtml(error)}</p>
          <button class="button button--primary" data-action="retry-bootstrap">Try again</button>
        </div></section>`;
      return;
    }

    if (state.library.tab === 'review') {
      viewRoot().innerHTML = `<section class="page-stack library-view">
        <h1 class="page-title">Library</h1>
        <div class="library-toolbar">
          <div class="library-controls">
            <div class="library-tabs" role="tablist" aria-label="Library sections">${libraryTabsHtml()}</div>
          </div>
        </div>
        <section class="card review-panel" role="tabpanel" id="library-panel" aria-labelledby="library-tab-review" tabindex="0">
          <h2 class="section-title">Timed review</h2>
          ${customPanelHtml()}
        </section>
      </section>`;
      return;
    }

    const rendered = libraryRowsFor(data);
    const counts = data.counts || {};
    viewRoot().innerHTML = `<section class="page-stack library-view">
      <h1 class="page-title">Library</h1>
      <p class="section-copy">${escapeHtml(`${counts.problems ?? 0} problems (${counts.solved ?? 0} solved in the repo) · ${counts.banks ?? 0} bank rows · ${counts.lessons ?? 0} lessons`)}</p>
      <div class="library-toolbar">
        <label class="visually-hidden" for="library-search">Search</label>
        <input id="library-search" class="library-search" type="search" value="${escapeHtml(state.library.search)}" placeholder="Search problems, banks, and lessons" />
        <div class="library-controls">
          <div class="library-tabs" role="tablist" aria-label="Library sections">${libraryTabsHtml()}</div>
          <p id="library-count" class="library-count" aria-live="polite">${escapeHtml(rendered.countText)}</p>
        </div>
        ${libraryFiltersHtml(data)}
      </div>
      <div role="tabpanel" id="library-panel" aria-labelledby="library-tab-${escapeHtml(state.library.tab)}" tabindex="0"><ul class="library-list" id="library-list">${rendered.rows}</ul></div>
    </section>`;
  }

  function renderQuestionLibrary(questionLibrary) {
    if (!questionLibrary.length) {
      return `<section class="card library-pane">
        <h2 class="section-title">Solved question library</h2>
        <p class="section-copy">No solved questions were detected in the repo.</p>
      </section>`;
    }

    const categories = questionLibrary.map((group) => {
      const collapsed = state.collapsedLibraryCategories.has(group.category);
      return `<section class="library-group">
        <button class="library-group__trigger" data-action="toggle-library-group" data-category="${escapeHtml(group.category)}" aria-expanded="${collapsed ? 'false' : 'true'}">
          <span>${escapeHtml(group.category)}</span>
          <span class="library-group__meta">
            <span class="library-group__count">${escapeHtml(String(group.count))}</span>
            <span class="library-group__toggle">${collapsed ? '+' : '−'}</span>
          </span>
        </button>
        ${collapsed ? '' : `<div class="library-table">
          <div class="library-table__head"><span>Name</span><span>Difficulty</span><span>Solved</span></div>
          ${group.questions.map((question) => `
            <div class="library-row">
              <div class="library-row__name"><span>${escapeHtml(question.title)}</span></div>
              <span class="library-row__difficulty">${escapeHtml(question.difficulty)}</span>
              <span class="library-row__count mono">${escapeHtml(String(question.submissionCount || 0))}</span>
            </div>`).join('')}
        </div>`}
      </section>`;
    }).join('');

    return `<aside class="card library-pane">
      <h2 class="section-title">Solved question library</h2>
      <p class="section-copy">Grouped by category. Count by submissions.</p>
      <div class="library-scroll">${categories}</div>
    </aside>`;
  }

  function renderQuestionCard(question) {
    return `<article class="card question-card">
      <div class="card-title-row">
        <h3 class="card-title">${escapeHtml(question.title)}</h3>
        <span class="${badgeClass(question.difficulty)}">${escapeHtml(question.difficulty)}</span>
      </div>
      <div class="meta-row">
        <span class="badge">${escapeHtml(question.category)}</span>
        <span class="badge">${question.solved ? 'Solved in repo' : 'New problem'}</span>
      </div>
      ${question.repoPath ? `<div class="mono">${escapeHtml(question.repoPath)}</div>` : ''}
      <div class="button-row">
        <button class="button button--primary" data-action="open-url" data-url="${escapeHtml(question.neetcodeUrl)}">Open NeetCode</button>
        ${question.leetcodeUrl ? `<button class="button button--secondary" data-action="open-url" data-url="${escapeHtml(question.leetcodeUrl)}">Open LeetCode</button>` : ''}
      </div>
    </article>`;
  }

  function renderTest() {
    const test = state.currentTest;
    const categories = (test.config.selectedCategories || []).join(', ');

    viewRoot().innerHTML = `
      <section class="page-stack">
        <section class="card test-header">
          <div class="test-headline">
            <p class="muted">Review in progress</p>
            <h1 class="page-title">${escapeHtml(test.config.modeName)}</h1>
            <div class="test-summary">
              <span>${escapeHtml(String(test.config.questionCount))} questions</span>
              <span>${escapeHtml(String(test.config.timerMinutes))} minute timer</span>
              <span>${escapeHtml(test.config.difficultyFilter)}</span>
              <span>${escapeHtml(categories || 'All categories')}</span>
            </div>
          </div>
          <div class="timer-block">
            <p class="timer-block__label">Time remaining</p>
            <div id="timer-value" class="timer-block__value">${formatDuration(test.durationSeconds)}</div>
            <button class="button button--secondary" data-action="finish-test">End test</button>
          </div>
        </section>
        <section class="question-grid">${test.questions.map(renderQuestionCard).join('')}</section>
      </section>`;

    startTimer();
  }

  function renderResults() {
    const test = state.currentTest;
    const elapsed = elapsedSeconds();

    const cards = test.questions.map((question) => {
      const current = state.results[question.slug] || 'partial';
      return `<article class="card result-card">
        <div class="card-title-row">
          <h3 class="card-title">${escapeHtml(question.title)}</h3>
          <span class="${badgeClass(question.difficulty)}">${escapeHtml(question.difficulty)}</span>
        </div>
        <div class="meta-row">
          <span class="badge">${escapeHtml(question.category)}</span>
          ${question.repoPath ? `<span class="mono">${escapeHtml(question.repoPath)}</span>` : ''}
        </div>
        <div class="results-status">
          ${['solved clean', 'solved messy', 'partial', 'failed'].map((result) => `
            <button class="status-pill ${current === result ? 'is-selected' : ''}" data-action="set-result" data-slug="${escapeHtml(question.slug)}" data-result="${escapeHtml(result)}">${escapeHtml(LEGACY_OUTCOME_LABELS[result] || result)}</button>`).join('')}
        </div>
      </article>`;
    }).join('');

    viewRoot().innerHTML = `
      <section class="page-stack">
        <section class="card">
          <h1 class="page-title">Mark the session</h1>
          <p class="section-copy">Save the result for each question.</p>
          <div class="test-summary">
            <span>${escapeHtml(test.config.modeName)}</span>
            <span>${escapeHtml(String(test.questions.length))} questions</span>
            <span>Elapsed ${escapeHtml(formatElapsed(elapsed))}</span>
          </div>
        </section>
        <section class="result-grid">${cards}</section>
        <div class="action-row">
          <button class="button button--secondary" data-action="back-to-setup">Back to setup</button>
          <button class="button button--primary" data-action="save-session">Save session</button>
        </div>
      </section>`;
  }

  function renderErrorState() {
    const message = state.bootstrap?.error || 'Unknown bootstrap error.';
    viewRoot().innerHTML = `<section class="page-stack"><h1 class="page-title">Could not load dojo</h1>
      <div class="error-state" role="alert"><p class="muted">${escapeHtml(message)}</p>
      <button class="button button--primary" data-action="retry-bootstrap">Try again</button></div></section>`;
  }

  // ---------------------------------------------------------------------------
  // Render dispatch
  // ---------------------------------------------------------------------------

  function render() {
    renderNavState();
    setDocumentTitle();

    const scopeChanged = state.rail.renderedScope !== (state.ring?.id || 'learn');
    const shell = appShell();
    if (shell) shell.classList.toggle('app-shell--coach-open', !state.rail.collapsed);
    if (scopeChanged) renderRail();
    else { syncCoachVisibility(); updateCoachStatus(); syncAssistantMode(); }
    fitCoach();

    if (!state.bootstrap) { viewRoot().innerHTML = renderToday(); return; }
    if (!state.bootstrap.ok) { renderErrorState(); return; }

    if (state.currentView === 'roadmap') { renderRoadmap(); return; }
    if (state.currentView === 'library' || state.currentView === 'custom') { renderLibrary(); return; }
    if (state.currentView === 'setup') { viewRoot().innerHTML = renderToday(); return; }
    if (state.currentView === 'ring') { renderRing(); return; }
    if (state.currentView === 'test') { renderTest(); return; }
    if (state.currentView === 'results') { renderResults(); return; }
    renderHistory();
  }

  function markWorkspaceReady() {
    const shell = appShell();
    if (shell) shell.dataset.workspaceReady = 'true';
  }

  // ---------------------------------------------------------------------------
  // Legacy timed review timers
  // ---------------------------------------------------------------------------

  function elapsedSeconds() {
    if (!state.currentTest) return 0;
    return Math.max(0, Math.floor((Date.now() - state.currentTest.startedAtMs) / 1000));
  }

  function remainingSeconds() {
    if (!state.currentTest) return 0;
    return Math.max(0, state.currentTest.durationSeconds - elapsedSeconds());
  }

  function stopTimer() {
    if (state.timerHandle) {
      window.clearInterval(state.timerHandle);
      state.timerHandle = null;
    }
  }

  function transitionToResults() {
    if (state.currentTest) state.currentTest.phase = 'results';
    stopTimer();
    state.currentView = 'results';
    render();
  }

  function startTimer() {
    stopTimer();
    const update = () => {
      const node = document.getElementById('timer-value');
      if (!node || !state.currentTest) { stopTimer(); return; }
      const seconds = remainingSeconds();
      node.textContent = formatDuration(seconds);
      if (seconds <= 0) transitionToResults();
    };
    update();
    state.timerHandle = window.setInterval(update, 1000);
  }

  function stopRingTimer() {
    if (state.ringTimerHandle) {
      window.clearInterval(state.ringTimerHandle);
      state.ringTimerHandle = null;
    }
  }

  function startRingTimer() {
    stopRingTimer();
    const update = () => {
      const node = document.getElementById('ring-timer-value');
      if (!node || !state.ring) { stopRingTimer(); return; }
      const timer = state.ringUi.timer;
      node.textContent = ringTimerText();
      const note = document.getElementById('ring-timer-note');
      if (note) note.textContent = timerNote();
      const timeUp = document.getElementById('ring-timeup');
      if (timeUp) timeUp.hidden = !isTimeUp();
      if (timer.kind === 'countdown' && timer.deadlineMs - Date.now() <= 0 && !timer.notified) {
        timer.notified = true;
        announce('Time limit reached. You can still check and save your work.');
      }
    };
    update();
    state.ringTimerHandle = window.setInterval(update, 1000);
  }

  // ---------------------------------------------------------------------------
  // Bootstrap and attempt lifecycle
  // ---------------------------------------------------------------------------

  function applyBootstrap(payload) {
    state.bootstrap = payload;
    state.history = payload.history || [];
    state.assistant = payload.assistant || null;
    state.queue = payload.queue || { top: null, next: [] };
    state.roadmap = payload.roadmap || [];
    state.roadmapMeta = payload.roadmapMeta || null;
    state.libraryData = payload.library || null;
  }

  async function refreshBootstrap() {
    const payload = await safeCallBridge('bootstrap');
    if (!payload) return false;
    applyBootstrap(payload);
    renderRail();
    return true;
  }

  function setRingTimer(attempt) {
    const remaining = Math.max(0, Number(attempt.remainingSeconds ?? attempt.durationSeconds ?? 720));
    state.ringUi.timer = {
      kind: attempt.paused ? 'paused' : 'countdown',
      deadlineMs: Date.now() + remaining * 1000,
      startedAtMs: parseStartMs(attempt.startedAt),
      notified: false,
    };
  }

  async function startAttempt(bankId, modeType, options = {}) {
    if (!bankId) { showToast('That queue row has no id to start.', 'error'); return; }
    const transition = ++attemptTransition;
    requestEpoch += 1;
    clearTimeout(ringSaveTimer);
    if (state.ring && !state.ring.paused) {
      const saved = await saveAndLeave();
      if (!saved || transition !== attemptTransition) return;
    }
    const payload = { bankId, mode: modeType };
    if (options.fresh) payload.fresh = true;
    if (options.exerciseId) payload.exerciseId = options.exerciseId;
    const response = await safeCallBridge('ringStart', payload);
    if (transition !== attemptTransition) return;
    if (!response || !response.ok) {
      showToast((response && response.error) || 'Could not start the attempt.', 'error');
      return;
    }
    let attempt = normalizeAttempt(response.attempt);
    if (!attempt) { showToast('The attempt came back without a record.', 'error'); return; }

    // A duplicate start can return an existing paused attempt. Reopen it instead
    // of presenting a paused timer as active practice.
    if (attempt.paused) {
      const resumed = await safeCallBridge('ringSave', { attemptId: attempt.id, paused: false });
      if (transition !== attemptTransition) return;
      if (!resumed?.ok) { showToast(resumed?.error || 'Could not resume practice.', 'error'); return; }
      attempt = normalizeAttempt(resumed.attempt) || { ...attempt, paused: false };
    }

    state.ring = attempt;
    state.rail.draft = attempt.coachDraft ?? '';
    state.ringUi = freshRingUi();
    if (attempt.feedback) {
      state.ringUi.check = attempt.feedback.failureKind === 'infra' && attempt.feedback.verified === false ? 'infra' : 'current';
      state.ringUi.checkedAnswer = attempt.answer;
    }
    setRingTimer(attempt);
    state.currentView = 'ring';
    await refreshAttempts();
    render();
    document.getElementById('exercise-title')?.focus();

    // Starting something else pauses the attempt that was running. Nothing is
    // lost, so this is a quiet status line, never an error.
    const pausedIds = Array.isArray(response.pausedAttemptIds) ? response.pausedAttemptIds : [];
    if (pausedIds.length) {
      const dismissed = pausedIds
        .map((id) => state.attempts.find((item) => item.id === id)?.bankId || '')
        .filter(Boolean)
        .join(', ');
      showToast(`${dismissed || 'Another attempt'} paused. Your draft is kept.`, 'info');
    }
  }

  let attemptTransition = 0;
  let attemptsRefreshSequence = 0;

  async function refreshAttempts() {
    const sequence = ++attemptsRefreshSequence;
    const status = await safeCallBridge('ringStatus');
    if (sequence !== attemptsRefreshSequence) return false;
    if (!status || !status.ok) { state.attemptsError = status?.error || 'The attempt store could not be read. Your drafts may still be on disk.'; return false; }
    state.attemptsError = '';
    if ((status.attempts !== undefined && !Array.isArray(status.attempts)) || (status.attempts === undefined && !Object.hasOwn(status, 'attempt'))) {
      state.attemptsError = 'The attempt store returned an unreadable list. Your drafts may still be on disk.';
      return false;
    }
    const rows = Array.isArray(status.attempts) ? status.attempts : (status.attempt ? [status.attempt] : []);
    state.attempts = rows.map(normalizeAttempt).filter(Boolean);
    if (rows.length && !state.attempts.length) {
      state.attemptsError = 'The attempt store returned unreadable records. Your drafts may still be on disk.';
      return false;
    }
    state.focusedAttemptId = status.attempt ? String(status.attempt.id) : '';
    return true;
  }

  // Opens one specific attempt from the set. Resuming runs its clock and pauses
  // whichever attempt was running.
  async function resumeAttemptById(attemptId) {
    const transition = ++attemptTransition;
    requestEpoch += 1;
    if (state.ring?.id === attemptId) clearTimeout(ringSaveTimer);
    const status = await safeCallBridge('ringStatus');
    if (transition !== attemptTransition) return false;
    if (!status || !status.ok) {
      showToast(status?.error || 'Could not load your practice.', 'error');
      return false;
    }
    const rows = Array.isArray(status.attempts) ? status.attempts : (status.attempt ? [status.attempt] : []);
    const attempt = normalizeAttempt(rows.find((item) => item.id === attemptId));
    if (!attempt) {
      showToast('That attempt is no longer open.', 'error');
      await refreshAttempts();
      render();
      return false;
    }
    const started = await safeCallBridge('ringSave', { attemptId, paused: false });
    if (transition !== attemptTransition) return false;
    if (!started || !started.ok) {
      showToast(started?.error || 'Could not resume practice.', 'error');
      return false;
    }
    state.ring = normalizeAttempt(started.attempt) || { ...attempt, paused: false };
    state.rail.draft = state.ring.coachDraft ?? '';
    state.ringUi = freshRingUi();
    if (state.ring.feedback) {
      state.ringUi.check = state.ring.feedback.failureKind === 'infra' && state.ring.feedback.verified === false ? 'infra' : 'current';
      state.ringUi.checkedAnswer = state.ring.answer;
    }
    setRingTimer(state.ring);
    state.currentView = 'ring';
    await refreshAttempts();
    render();
    document.getElementById('exercise-title')?.focus();
    return true;
  }

  // Opening a closing attempt cannot resume it: the server refuses every save
  // on a result that is still being written. Load it without touching its clock
  // and retry the result write directly, which reuses the frozen output.
  async function loadClosingAttempt(attemptId) {
    const transition = ++attemptTransition;
    requestEpoch += 1;
    if (state.ring?.id === attemptId) clearTimeout(ringSaveTimer);
    const status = await safeCallBridge('ringStatus');
    if (transition !== attemptTransition) return false;
    if (!status || !status.ok) {
      showToast(status?.error || 'Could not load your practice.', 'error');
      return false;
    }
    const rows = Array.isArray(status.attempts) ? status.attempts : (status.attempt ? [status.attempt] : []);
    const attempt = normalizeAttempt(rows.find((item) => item.id === attemptId));
    if (!attempt) {
      showToast('That attempt is no longer open.', 'error');
      await refreshAttempts();
      render();
      return false;
    }
    if (!attempt.savingResult) return resumeAttemptById(attemptId);

    state.ring = attempt;
    state.rail.draft = attempt.coachDraft ?? '';
    state.ringUi = freshRingUi();
    state.ringUi.resultState = 'incomplete';
    if (attempt.feedback) {
      state.ringUi.check = attempt.feedback.failureKind === 'infra' && attempt.feedback.verified === false ? 'infra' : 'current';
      state.ringUi.checkedAnswer = attempt.answer;
    }
    setRingTimer(attempt);
    state.currentView = 'ring';
    render();
    await closeAttempt(attempt.feedback?.outcome || 'partial');
    return true;
  }

  async function discardAttempt(attemptId) {
    const transition = ++attemptTransition;
    if (state.ring?.id === attemptId) clearTimeout(ringSaveTimer);
    const response = await safeCallBridge('ringDiscard', { attemptId });
    if (transition !== attemptTransition) return false;
    if (!response || !response.ok) {
      // A refused discard leaves the attempt, its job, and this page untouched.
      showToast((response && response.error) || 'Could not discard that attempt.', 'error');
      return false;
    }
    // The server cancels a job owned by the discarded attempt, so this page must
    // stop waiting for a reply that can never land. A job owned by another
    // attempt, or a free-form ask, keeps polling: its request epoch is untouched.
    if (state.rail.jobAttemptId === attemptId) {
      state.rail.pending = false;
      state.rail.jobId = null;
      state.rail.purpose = '';
      state.rail.jobAttemptId = '';
      state.ringUi.helpPending = false;
      requestEpoch += 1;
      updateCoachStatus();
    }
    if (state.ring?.id === attemptId) {
      state.ring = null;
      state.ringUi = freshRingUi();
      stopRingTimer();
    }
    state.pendingDiscard = '';
    await refreshAttempts();
    render();
    showToast('Attempt discarded. No record was written.', 'info');
    return true;
  }

  let requestEpoch = 0;

  async function requestHelp(kind) {
    if (!state.ring || state.ringUi.helpPending) return;
    const epoch = ++requestEpoch;
    const attemptId = state.ring.id;
    if (!await saveRingDraft()) return;
    if (epoch !== requestEpoch || state.ring?.id !== attemptId) return;

    state.ringUi.helpOpen = false;
    state.ringUi.helpPending = true;
    state.rail.pending = true;
    state.rail.purpose = 'coach';
    renderRail();

    const response = await safeCallBridge('ringHelp', { attemptId, kind });
    if (epoch !== requestEpoch || state.ring?.id !== attemptId) return;
    mergeAttemptResponse(response?.attempt);
    if (response?.state === 'running') {
      state.rail.pending = true;
      state.rail.jobId = response.jobId;
      state.rail.purpose = 'coach';
      state.rail.helpKind = kind;
      renderRail();
      pollJob(response.jobId, 'help');
      return;
    }
    state.ringUi.helpPending = false;
    state.rail.pending = false;
    state.rail.purpose = '';
    state.rail.jobId = null;
    state.rail.jobAttemptId = '';

    if (!response || !response.ok) {
      showToast((response && response.error) || 'The coach did not answer the help request.', 'error');
      render();
      return;
    }

    if (!response.attempt && kind === 'answer') {
      state.ring.answerRevealed = true;
      state.ring.assisted = true;
    } else if (!response.attempt) {
      state.ring.hintCount += 1;
      state.ring.assisted = true;
    }

    const reply = String(response.reply ?? '').trim();
    state.ringUi.help.push({ kind: kind === 'answer' ? 'answer' : 'hint', text: reply || 'The coach returned an empty reply.' });
    addMessage({ role: 'coach', text: reply || 'The coach returned an empty reply.' });
    renderRail();
    render();
  }

  // A synchronous claim on the execution slot: two rapid presses must not
  // submit two checks, even before the first response is awaited.
  let checkInFlight = false;

  async function checkAnswer() {
    if (!state.ring || state.ringUi.closing || checkInFlight) return;
    if (state.rail.pending || state.ringUi.check === 'running') { showToast('Finish or cancel the current response first.'); return; }
    if (state.ringUi.resultState !== 'idle') { showToast('Finish saving this result first.'); return; }
    checkInFlight = true;
    try {
      const epoch = ++requestEpoch;
      const checkedAttemptId = state.ring.id;
      if (!await saveRingDraft()) return;
      if (epoch !== requestEpoch || state.ring?.id !== checkedAttemptId) return;
      const answer = currentAnswer();
      if (!String(answer).trim()) {
        setAnswerHint('Write an answer before checking.');
        document.getElementById('ring-answer')?.focus();
        return;
      }
      state.ringUi.checkedAnswer = answer;
      state.ringUi.check = 'running';
      state.rail.pending = true;
      state.rail.purpose = 'check';
      syncRingInteractive();
      renderRail();

      const response = await safeCallBridge('ringCheck', { attemptId: checkedAttemptId, answer });
      if (epoch !== requestEpoch || state.ring?.id !== checkedAttemptId) return;
      mergeAttemptResponse(response?.attempt);
      if (response?.state === 'running') {
        state.rail.jobId = response.jobId;
        state.rail.purpose = 'check';
        pollJob(response.jobId, 'check');
        return;
      }
      state.rail.pending = false;
      state.rail.purpose = '';
      state.rail.jobId = null;
      state.rail.jobAttemptId = '';
      if (response?.feedback && currentAnswer() === state.ringUi.checkedAnswer) {
        state.ring.feedback = response.feedback;
        state.ringUi.check = response.feedback.failureKind === 'infra' && response.feedback.verified === false ? 'infra'
          : response.feedback.kind === 'error' && response.feedback.failureKind ? 'infra' : 'current';
        announce(response.feedback.kind === 'correct' ? 'Output matches.' : 'Check finished. Review the feedback below the answer.');
      } else if (response?.error) {
        showToast(response.error, 'error');
        state.ringUi.check = state.ring.feedback ? 'stale' : 'absent';
      } else {
        state.ringUi.check = state.ring.feedback ? 'current' : 'stale';
      }
      syncRingInteractive();
      updateCoachStatus();
      renderRail();
    } finally {
      checkInFlight = false;
    }
  }

  async function saveAndLeave() {
    requestEpoch += 1;
    const jobId = state.rail.jobId;
    state.rail.jobId = null;
    state.rail.jobAttemptId = '';
    state.rail.purpose = '';
    if (jobId) await safeCallBridge('assistantCancel', { jobId });
    state.rail.pending = false;
    state.ringUi.helpPending = false;
    state.ringUi.helpOpen = false;
    state.rail.confirmingReveal = false;
    const saved = await saveRingDraft(true);
    if (!saved) {
      // A failed save must not masquerade as successful navigation.
      syncRingInteractive();
      return false;
    }
    state.ring.paused = true;
    state.ringUi.check = state.ring.feedback ? state.ringUi.check : 'absent';
    stopRingTimer();
    state.currentView = 'setup';
    await refreshAttempts();
    renderRail();
    render();
    return true;
  }

  async function navigateTo(view) {
    if (state.ring && state.currentView === 'ring' && view !== 'ring') {
      const ok = await saveAndLeave();
      if (!ok) return false;
    }
    state.currentView = view;
    render();
    return true;
  }

  async function closeAttempt(outcome) {
    if (!state.ring || state.ringUi.closing) return;
    if (state.ringUi.resultState === 'saving') { showToast('This result is still saving.', 'error'); return; }
    if (!state.ring.savingResult && !await saveRingDraft()) return;

    const attempt = state.ring;
    state.ringUi.closing = true;
    state.ringUi.resultState = 'saving';
    syncRingInteractive();

    const payload = { attemptId: attempt.id, outcome };
    const notes = String(attempt.notes || state.ringUi.notes || '').trim();
    if (notes) payload.notes = notes;

    const response = await safeCallBridge('ringClose', payload);
    if (state.ring?.id !== attempt.id) return;
    state.ringUi.closing = false;

    if (!response || !response.ok) {
      const message = (response && response.error) || 'Could not close the attempt.';
      showToast(message, 'error');
      announce('Could not save this result. Retry from the status area.');
      const savedState = await safeCallBridge('ringStatus');
      if (savedState?.attempt?.id === state.ring?.id) state.ring = normalizeAttempt(savedState.attempt);
      // The server is the truth about whether a result write is still open.
      state.ringUi.resultState = state.ring?.savingResult ? 'incomplete' : 'idle';
      if (response && response.error === 'attempt already closed') {
        state.ring = null;
        state.ringUi = freshRingUi();
        state.currentView = 'setup';
        await refreshBootstrap();
        render();
        return;
      }
      syncRingInteractive();
      render();
      return;
    }

    state.ringUi.result = {
      outcome,
      sessionFile: String(response.sessionFile ?? ''),
      entry: response.reviewLogEntry,
      summary: response.summary || {},
      title: attempt.exercise?.title || attempt.title,
      bankId: attempt.bankId,
      variantCount: Number(attempt.exercise?.variantCount || 0),
      assistance: assistanceLabel(attempt),
    };
    state.ringUi.resultState = 'idle';
    state.ring = null;
    stopRingTimer();
    // Refresh first, then render once: a second paint would replace the result
    // screen's nodes under the pointer.
    await Promise.all([refreshAttempts(), refreshBootstrap()]);
    render();
  }

  async function restoreAttempt() {
    const listed = await refreshAttempts();
    if (!listed) return false;

    const raw = state.attempts.find((item) => item.savingResult)
      || state.attempts.find((item) => item.id === state.focusedAttemptId)
      || state.attempts[0] || null;
    const attempt = normalizeAttempt(raw);
    if (!attempt) return false;

    state.ring = attempt;
    state.rail.draft = attempt.coachDraft ?? '';
    state.ringUi = freshRingUi();
    if (attempt.feedback) {
      state.ringUi.check = attempt.feedback.failureKind === 'infra' && attempt.feedback.verified === false ? 'infra' : 'current';
      state.ringUi.checkedAnswer = attempt.answer;
    }
    if (attempt.savingResult) state.ringUi.resultState = 'incomplete';
    setRingTimer(attempt);
    // Paused work stays on Today; only a running attempt reopens its workspace.
    state.currentView = attempt.paused ? 'setup' : 'ring';
    return true;
  }

  async function askAssistant() {
    if (state.rail.pending) return;

    if (assistantMode() === 'mock') {
      addMessage({ role: 'system', text: MOCK_RAIL_NOTE });
      renderRail();
      return;
    }

    const input = document.getElementById('rail-input');
    const text = (input ? input.value : '').trim();
    if (!text) { showToast('Type a question before asking the coach.', 'error'); return; }

    const epoch = ++requestEpoch;
    if (state.ring && !await saveRingDraft()) return;
    if (epoch !== requestEpoch) return;

    const mode = assistantMode();
    state.rail.lastQuestion = text;
    addMessage({ role: 'you', text, mode });
    state.rail.pending = true;
    state.rail.purpose = 'coach';
    state.rail.justSubmitted = true;
    state.rail.draft = '';
    if (input) input.value = '';
    renderRail();

    const attemptId = state.ring?.id || '';
    const payload = { text, mode, ...(attemptId ? { attemptId } : {}) };
    let response = await safeCallBridge('assistantAsk', payload);
    if (epoch !== requestEpoch) return;
    if (!response?.ok && /busy/i.test(response?.error || '')) {
      const current = await safeCallBridge('assistantJob');
      if (current?.state && current.state !== 'running') {
        await new Promise(resolve => setTimeout(resolve, 250));
        if (epoch !== requestEpoch) return;
        response = await safeCallBridge('assistantAsk', payload);
      }
    }
    if (epoch !== requestEpoch) return;
    mergeAttemptResponse(response?.attempt);
    if (response?.state === 'running') {
      state.rail.jobId = response.jobId;
      state.rail.purpose = 'coach';
      pollJob(response.jobId, 'coach');
      return;
    }
    state.rail.pending = false;
    state.rail.purpose = '';
    state.rail.jobAttemptId = '';

    let attemptUpdated = false;
    if (!response || !response.ok) {
      // A refusal (for example a mock-mode ask routed at the rail) belongs in the transcript.
      addMessage({ role: 'system', text: (response && response.error) || 'The coach did not answer.', failed: true, question: text });
      state.rail.draft = text;
      showToast((response && response.error) || 'The coach did not answer.', 'error');
    } else {
      attemptUpdated = mergeAttemptResponse(response.attempt);
      const reply = String(response.reply ?? '').trim();
      addMessage({ role: 'coach', text: reply || 'The coach returned an empty reply.', failed: !reply });
    }

    renderRail();
    if (attemptUpdated) syncRingInteractive();

    const nextInput = document.getElementById('rail-input');
    if (nextInput && !nextInput.disabled) nextInput.focus();
    rememberConversation();
  }

  async function pollJob(jobId, purpose) {
    if (!jobId) return;
    const epoch = requestEpoch;
    const attemptId = state.ring?.id || '';
    state.rail.jobId = jobId;
    state.rail.jobAttemptId = attemptId;
    state.rail.pending = true;
    state.rail.purpose = purpose === 'check' ? 'check' : 'coach';
    renderRail();
    syncRingInteractive();
    updateCoachStatus();
    const deadline = Date.now() + 330000;
    while (state.rail.jobId === jobId && Date.now() < deadline) {
      await new Promise(resolve => setTimeout(resolve, 500));
      if (state.rail.jobId !== jobId) return;
      const result = await safeCallBridge('assistantJob');
      // A cancellation or a newer request can occur while this fetch is in
      // flight. Never let its old reply change the newer job's controls.
      if (state.rail.jobId !== jobId || requestEpoch !== epoch || (attemptId && state.ring?.id !== attemptId)) return;
      if (!result) continue;
      if (result.jobId !== jobId) {
        if (!attemptId || state.ring?.id === attemptId) addMessage({ role: 'system', text: 'This response was replaced in another window. Try again.', failed: true });
        break;
      }
      if (result.attemptId && attemptId && result.attemptId !== attemptId) return;
      if (result.state === 'running') continue;
      state.rail.pending = false;
      state.rail.jobId = null;
      state.rail.jobAttemptId = '';
      state.rail.purpose = '';
      state.ringUi.helpPending = false;
      const localAnswer = currentAnswer();
      mergeAttemptResponse(result.attempt);
      if (result.state === 'done') {
        if (purpose === 'check' && state.ring) {
          if (localAnswer === state.ringUi.checkedAnswer) {
            state.ring.feedback = result.feedback || null;
            state.ringUi.check = result.feedback ? (result.feedback.failureKind === 'infra' && result.feedback.verified === false ? 'infra' : 'current') : 'absent';
            if (result.feedback) announce(result.feedback.kind === 'correct' ? 'Check finished: passed.' : 'Check finished. Review the feedback below the answer.');
          } else {
            state.ring.feedback = null;
            state.ringUi.check = 'stale';
            showToast('Your answer changed. Check it again.');
          }
          syncRingInteractive();
        } else if (result.reply) {
          addMessage({ role: 'coach', text: result.reply });
        }
      } else if (result.state === 'cancelled') {
        addMessage({ role: 'system', text: 'Response cancelled.' });
      } else {
        addMessage({ role: 'system', text: result.error || 'Could not finish the response. Try again.', failed: true, question: state.rail.lastQuestion });
        state.rail.draft = state.rail.lastQuestion || state.rail.draft;
      }
      renderRail();
      updateCoachStatus();
      return;
    }
    if (state.rail.jobId !== jobId) return;
    await safeCallBridge('assistantCancel', { jobId });
    state.rail.pending = false;
    state.rail.jobId = null;
    state.rail.jobAttemptId = '';
    state.rail.purpose = '';
    state.ringUi.helpPending = false;
    if (purpose === 'check' && state.ring && state.ringUi.check === 'running') {
      state.ringUi.check = state.ring.feedback ? 'current' : 'absent';
      syncRingInteractive();
    }
    addMessage({ role: 'system', text: 'The response took too long. Your question is ready to retry.', failed: true, question: state.rail.lastQuestion });
    state.rail.draft = state.rail.lastQuestion || state.rail.draft;
    renderRail();
    updateCoachStatus();
  }

  async function cancelJob() {
    requestEpoch += 1;
    const jobId = state.rail.jobId;
    state.rail.jobId = null;
    state.rail.jobAttemptId = '';
    const purpose = state.rail.purpose;
    state.rail.purpose = '';
    if (!jobId) {
      state.rail.pending = false;
      renderRail();
      return;
    }
    const result = await safeCallBridge('assistantCancel', { jobId });
    mergeAttemptResponse(result?.attempt);
    state.rail.pending = false;
    state.ringUi.helpPending = false;
    if (purpose === 'check' && state.ring) {
      state.ringUi.check = state.ring.feedback ? 'current' : 'absent';
      announce('Check cancelled.');
      syncRingInteractive();
    } else {
      addMessage({ role: 'system', text: result?.ok ? 'Response cancelled.' : 'Could not cancel. Try again.', failed: !result?.ok });
    }
    renderRail();
    updateCoachStatus();
  }

  // ---------------------------------------------------------------------------
  // Legacy review actions
  // ---------------------------------------------------------------------------

  async function startReview() {
    const selected = state.library.selected.slice();
    if (!state.selectedCategories.size && !selected.length) {
      showToast('Choose at least one category before starting a review.', 'error');
      return;
    }
    const payload = {
      modeType: state.modeType,
      presetName: state.selectedPreset,
      timerMinutes: currentTimerMinutes(),
      questionCount: currentQuestionCount(),
      difficultyFilter: state.custom.difficultyFilter,
      selectedCategories: selectedCategoriesArray(),
    };
    if (selected.length) { payload.slugs = selected; payload.questionCount = selected.length; }
    if (await applyGeneratedTest(payload)) render();
  }

  async function applyGeneratedTest(payload) {
    const response = await callBridge('generateTest', payload);
    if (!response.ok) {
      showToast(response.error || 'Could not generate the review test.', 'error');
      return false;
    }
    state.currentTest = {
      config: response.config,
      questions: response.questions,
      startedAtMs: Date.now(),
      durationSeconds: Number(response.config.timerMinutes) * 60,
      phase: 'test',
    };
    state.results = Object.fromEntries(response.questions.map((question) => [question.slug, 'partial']));
    state.currentView = 'test';
    return true;
  }

  async function applyPreparedTestFromUrl() {
    const params = new URLSearchParams(window.location.search);
    const slugParam = params.get('slugs');
    if (!slugParam) return false;
    const slugs = slugParam.split(',').map(slug => slug.trim()).filter(Boolean);
    if (!slugs.length) return false;
    const minutes = Number(params.get('minutes') || 30);
    const started = await applyGeneratedTest({
      modeType: 'custom',
      slugs,
      timerMinutes: Number.isFinite(minutes) && minutes > 0 ? minutes : 30,
      questionCount: slugs.length,
    });
    window.history.replaceState({}, '', window.location.pathname);
    return started;
  }

  async function saveSession() {
    if (!state.currentTest) return;
    const payload = {
      elapsedSeconds: elapsedSeconds(),
      results: state.currentTest.questions.map((question) => ({
        slug: question.slug,
        result: state.results[question.slug] || 'partial',
      })),
    };
    const response = await callBridge('saveSession', payload);
    if (!response.ok) {
      showToast(response.error || 'Could not save the review session.', 'error');
      return;
    }
    state.history = response.history || [];
    state.currentTest = null;
    state.results = {};
    state.selectedHistoryIndex = 0;
    state.currentView = 'history';
    await refreshBootstrap();
    render();
    showToast(`Saved ${response.fileName}`, 'success');
  }

  function setAllCategories(enabled) {
    const categories = state.bootstrap?.categories || [];
    state.selectedCategories = enabled ? new Set(categories.map((item) => item.name)) : new Set();
    render();
  }

  // ---------------------------------------------------------------------------
  // Answer editing, reset, and keyboard checks
  // ---------------------------------------------------------------------------

  function markAnswerEdited() {
    if (!state.ring) return;
    if (state.ring.feedback || state.ringUi.check === 'current' || state.ringUi.check === 'infra') {
      state.ringUi.check = 'stale';
      // The old verdict is only reference material now; it cannot be saved.
    }
    state.ringUi.undoReset = '';
    syncRingInteractive();
  }

  function resetToStarter() {
    if (!state.ring) return;
    const starter = String(state.ring.exercise?.starter || '');
    if (!starter) return;
    const area = document.getElementById('ring-answer');
    const previous = area ? area.value : (state.ring.answer || '');
    if (area) area.value = starter;
    state.ring.answer = starter;
    state.ringUi.undoReset = previous;
    state.ringUi.resetConfirm = false;
    state.ring.feedback = null;
    state.ringUi.check = 'absent';
    state.ringUi.checkedAnswer = '';
    draftRevision += 1;
    queueRingSave();
    syncRingInteractive();
  }

  function undoReset() {
    if (!state.ring || !state.ringUi.undoReset) return;
    const previous = state.ringUi.undoReset;
    const area = document.getElementById('ring-answer');
    if (area) area.value = previous;
    state.ring.answer = previous;
    state.ringUi.undoReset = '';
    draftRevision += 1;
    queueRingSave();
    syncRingInteractive();
  }

  function handleRingAnswerKeydown(event) {
    if (event.target.id !== 'ring-answer') return;
    if (event.key !== 'Enter' || !(event.metaKey || event.ctrlKey)) return;
    event.preventDefault();
    // Never submit an outcome from the shortcut: it runs the check step only.
    if (event.isComposing || event.keyCode === 229 || event.repeat) return;
    if (state.rail.pending || state.ringUi.closing) return;
    checkAnswer();
  }

  // ---------------------------------------------------------------------------
  // Events
  // ---------------------------------------------------------------------------

  function handleClick(event) {
    const target = event.target.closest('[data-action]');
    if (!target) return;
    const action = target.dataset.action;

    if (action === 'resume-review') {
      state.currentView = state.currentTest?.phase === 'results' ? 'results' : 'test';
      render();
      return;
    }
    if (action === 'retry-bootstrap') { retryBootstrap(); return; }
    if (action === 'retry-result') {
      state.currentView = 'ring';
      if (state.ringUi.result) state.ringUi.result = null;
      closeAttempt(state.ring?.feedback?.outcome || state.ringUi.outcome || 'partial');
      return;
    }
    if (action === 'retry-save') { saveRingDraft(); return; }
    if (action === 'check-answer') { checkAnswer(); return; }
    if (action === 'retry-check') { state.ring.feedback = null; state.ringUi.check = 'absent'; syncRingInteractive(); checkAnswer(); return; }
    if (action === 'cancel-check') { cancelJob(); return; }
    if (action === 'save-leave') { saveAndLeave(); return; }
    if (action === 'reset-starter') { state.ringUi.resetConfirm = true; renderResetConfirm(); return; }
    if (action === 'cancel-reset') { state.ringUi.resetConfirm = false; renderResetConfirm(); return; }
    if (action === 'confirm-reset') { resetToStarter(); return; }
    if (action === 'undo-reset') { undoReset(); return; }
    if (action === 'save-result') {
      const feedback = state.ring?.feedback;
      if (!feedback || feedback.kind === 'error') { showToast('Check your answer before saving a result.', 'error'); return; }
      const outcome = feedback.kind === 'self-review' ? document.getElementById('ring-outcome')?.value : feedback.outcome;
      if (!outcome) { showToast('Choose how the self-review went.', 'error'); return; }
      state.ringUi.outcome = outcome;
      closeAttempt(outcome);
      return;
    }
    if (action === 'next-exercise') {
      const next = state.queue.top;
      if (!next) { showToast('No next exercise is available yet.', 'error'); return; }
      state.ringUi.result = null;
      state.ringUi = freshRingUi();
      startAttempt(next.id, 'practice');
      return;
    }
    if (action === 'try-again-exercise') {
      const bankId = state.ringUi.result?.bankId;
      if (!bankId) { showToast('This exercise is no longer available.', 'error'); return; }
      state.ringUi.result = null;
      state.ringUi = freshRingUi();
      startAttempt(bankId, 'practice');
      return;
    }
    if (action === 'try-another-variant') {
      const bankId = state.ringUi.result?.bankId;
      if (!bankId) { showToast('This exercise is no longer available.', 'error'); return; }
      state.ringUi.result = null;
      state.ringUi = freshRingUi();
      startAttempt(bankId, 'practice', { fresh: true });
      return;
    }
    if (action === 'view-saved-result') {
      const fileName = state.ringUi.result?.sessionFile || '';
      const index = state.history.findIndex(session => session.fileName === fileName);
      state.selectedHistoryIndex = index >= 0 ? index : 0;
      state.historyScrollTop = 0;
      state.currentView = 'history';
      render();
      return;
    }

    if (action === 'resume') {
      const id = target.dataset.attemptId || state.focusedAttemptId;
      if (id) resumeAttemptById(id);
      return;
    }
    if (action === 'retry-attempt-result') {
      const id = target.dataset.attemptId;
      if (id) loadClosingAttempt(id);
      return;
    }
    if (action === 'discard-attempt') { state.pendingDiscard = target.dataset.attemptId || ''; render(); return; }
    if (action === 'cancel-discard') { state.pendingDiscard = ''; render(); return; }
    if (action === 'confirm-discard') {
      const id = target.dataset.attemptId || state.pendingDiscard;
      if (id) discardAttempt(id);
      return;
    }
    if (action === 'toggle-theme') { cycleTheme(); return; }
    if (action === 'library-tab') {
      const nextTab = target.dataset.libraryTab || 'problems';
      if (nextTab !== state.library.tab) {
        state.library.bank = 'All';
        state.library.difficulty = 'All';
        state.library.status = 'All';
        state.library.search = '';
      }
      state.library.tab = nextTab;
      render();
      return;
    }
    if (action === 'library-toggle-problem') {
      const slug = target.dataset.slug || '';
      const index = state.library.selected.indexOf(slug);
      if (index >= 0) state.library.selected.splice(index, 1);
      else state.library.selected.push(slug);
      if (state.library.tab === 'review') render();
      else refreshLibraryList();
      return;
    }
    if (action === 'clear-review-selection') { state.library.selected = []; render(); return; }
    if (action === 'nav-view') {
      const view = target.dataset.view;
      const targetView = view === 'roadmap' ? 'roadmap' : view === 'library' ? 'library' : 'setup';
      navigateTo(targetView);
      return;
    }
    if (action === 'open-history') { navigateTo('history'); return; }
    if (action === 'toggle-rail') { toggleCoach(); return; }
    if (action === 'set-mode') { state.modeType = target.dataset.mode; render(); return; }
    if (action === 'select-preset') { state.selectedPreset = target.dataset.preset; render(); return; }
    if (action === 'toggle-category') {
      const category = target.dataset.category;
      if (state.selectedCategories.has(category)) state.selectedCategories.delete(category);
      else state.selectedCategories.add(category);
      render();
      return;
    }
    if (action === 'toggle-library-group') {
      const category = target.dataset.category;
      if (state.collapsedLibraryCategories.has(category)) state.collapsedLibraryCategories.delete(category);
      else state.collapsedLibraryCategories.add(category);
      render();
      return;
    }
    if (action === 'select-all-categories') { setAllCategories(true); return; }
    if (action === 'clear-categories') { setAllCategories(false); return; }
    if (action === 'start-review') { startReview(); return; }
    if (action === 'back-to-setup') {
      stopTimer();
      stopRingTimer();
      state.currentView = 'setup';
      render();
      return;
    }
    if (action === 'start-floor') {
      const top = state.queue.top;
      if (!top) { showToast('The queue has no top row to start.', 'error'); return; }
      startAttempt(top.id, 'practice');
      return;
    }
    if (action === 'start-attempt') {
      startAttempt(target.dataset.bankId, target.dataset.mode === 'mock' ? 'mock' : 'practice');
      return;
    }
    if (action === 'start-fresh') {
      startAttempt(target.dataset.bankId, 'practice', { fresh: true });
      return;
    }
    if (action === 'open-ring') {
      const id = target.dataset.attemptId || state.focusedAttemptId || state.ring?.id;
      if (id) resumeAttemptById(id);
      return;
    }
    if (action === 'open-help') { state.ringUi.helpOpen = true; renderRail(); return; }
    if (action === 'cancel-help') { state.ringUi.helpOpen = false; renderRail(); return; }
    if (action === 'ring-help') {
      const kind = target.dataset.kind === 'answer' ? 'answer' : 'hint';
      if (kind === 'answer' && state.ring && !state.ring.answerRevealed && !state.rail.confirmingReveal) {
        state.rail.confirmingReveal = true;
        renderRail();
        railRoot()?.querySelector('[data-action="dismiss-reveal"]')?.focus();
        return;
      }
      state.rail.confirmingReveal = false;
      requestHelp(kind);
      return;
    }
    if (action === 'dismiss-reveal') {
      // Dismissal changes neither assistance state nor answer visibility.
      state.rail.confirmingReveal = false;
      renderRail();
      return;
    }
    if (action === 'set-ring-outcome') { state.ringUi.outcome = target.dataset.outcome; syncRingInteractive(); return; }
    if (action === 'close-attempt') { closeAttempt(state.ringUi.outcome); return; }
    if (action === 'give-up') { closeAttempt('fail'); return; }
    if (action === 'leave-ring') {
      state.ringUi = freshRingUi();
      state.currentView = 'setup';
      render();
      return;
    }
    if (action === 'open-url') { callBridge('openUrl', { url: target.dataset.url }); return; }
    if (action === 'finish-test') { transitionToResults(); return; }
    if (action === 'set-result') { state.results[target.dataset.slug] = target.dataset.result; render(); return; }
    if (action === 'save-session') { saveSession(); return; }
    if (action === 'select-session') {
      const list = document.getElementById('session-list');
      if (list) state.historyScrollTop = list.scrollTop;
      state.selectedHistoryIndex = Number(target.dataset.index || '0');
      render();
      return;
    }
  }

  function handleChange(event) {
    const target = event.target;
    if (target.id === 'ring-outcome') return;
    if (target.id === 'ring-answer') { state.ring.answer = target.value; markAnswerEdited(); queueRingSave(); return; }
    if (target.id === 'ring-notes') { state.ring.notes = target.value; queueRingSave(); return; }
    const field = target.dataset.field;
    if (!field) return;
    if (field === 'timerPreset') state.custom.timerPreset = target.value;
    if (field === 'timerMinutes') state.custom.timerMinutes = Number(target.value || 30);
    if (field === 'countPreset') state.custom.countPreset = target.value;
    if (field === 'questionCount') state.custom.questionCount = Number(target.value || 2);
    if (field === 'difficultyFilter') state.custom.difficultyFilter = target.value;
    if (field === 'libraryBank') { state.library.bank = target.value; refreshLibraryList(); return; }
    if (field === 'libraryDifficulty') { state.library.difficulty = target.value; refreshLibraryList(); return; }
    if (field === 'libraryStatus') { state.library.status = target.value; refreshLibraryList(); return; }
    render();
  }

  // Typing must never rebuild the editor: this updates the banner, the feedback
  // region, and the action row in place, and leaves the textarea untouched.
  function handleInput(event) {
    const target = event.target;
    if (target.id === 'library-search') { state.library.search = target.value; refreshLibraryList(); return; }
    if (target.id === 'ring-answer') {
      if (!state.ring) return;
      state.ring.answer = target.value;
      setAnswerHint('');
      markAnswerEdited();
      queueRingSave();
      return;
    }
    if (target.id === 'ring-notes') {
      if (!state.ring) return;
      state.ring.notes = target.value;
      queueRingSave();
      return;
    }
    if (target.id !== 'rail-input') return;
    state.rail.draft = target.value;
    rememberDraft(state.rail.draft);
    if (state.ring) queueRingSave();
  }

  function handleRailClick(event) {
    const target = event.target.closest('[data-action]');
    if (!target) return;
    const action = target.dataset.action;
    if (action === 'toggle-rail') { toggleCoach(); return; }
    if (action === 'ring-help') {
      const kind = target.dataset.kind === 'answer' ? 'answer' : 'hint';
      if (kind === 'answer' && state.ring && !state.ring.answerRevealed && !state.rail.confirmingReveal) {
        state.rail.confirmingReveal = true;
        renderRail();
        return;
      }
      state.rail.confirmingReveal = false;
      requestHelp(kind);
      return;
    }
    if (action === 'dismiss-reveal') { state.rail.confirmingReveal = false; renderRail(); return; }
    if (action === 'request-help') { state.ringUi.helpOpen = true; renderRail(); return; }
    if (action === 'dismiss-help') { state.ringUi.helpOpen = false; renderRail(); return; }
    if (action === 'cancel-response') { cancelJob(); return; }
    if (action === 'retry-save') { saveRingDraft(); return; }
  }

  function handleRailSubmit(event) {
    if (!event.target.matches('[data-form="rail"]')) return;
    event.preventDefault();
    askAssistant();
  }

  function handleRailKeydown(event) {
    if (event.target.id !== 'rail-input') return;
    if (event.key === 'Enter' && (event.metaKey || event.ctrlKey)) {
      if (event.isComposing || event.keyCode === 229 || event.repeat) return;
      event.preventDefault();
      askAssistant();
    }
  }

  function handleGlobalKeydown(event) {
    trapFocus(event);
    const tab = event.target.closest?.('[role="tab"][data-library-tab]');
    if (tab && ['ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(event.key)) {
      event.preventDefault();
      const tabs = Array.from(document.querySelectorAll('[role="tab"][data-library-tab]'));
      const index = tabs.indexOf(tab);
      const next = event.key === 'Home' ? tabs[0]
        : event.key === 'End' ? tabs[tabs.length - 1]
          : tabs[(index + (event.key === 'ArrowRight' ? 1 : -1) + tabs.length) % tabs.length];
      next?.click();
      next?.focus();
      return;
    }
    if (event.key !== 'Escape') return;
    if (state.ringUi?.resetConfirm) {
      state.ringUi.resetConfirm = false;
      renderResetConfirm();
      return;
    }
    if (state.rail.confirmingReveal) {
      state.rail.confirmingReveal = false;
      renderRail();
      return;
    }
    if (!state.rail.collapsed) closeCoach();
  }

  async function retryBootstrap() {
    const payload = await safeCallBridge('bootstrap');
    if (payload) applyBootstrap(payload);
    await refreshAttempts();
    render();
  }

  // ---------------------------------------------------------------------------
  // Start
  // ---------------------------------------------------------------------------

  async function init() {
    viewRoot().addEventListener('click', handleClick);
    viewRoot().addEventListener('change', handleChange);
    viewRoot().addEventListener('input', handleInput);
    viewRoot().addEventListener('keydown', handleRingAnswerKeydown);
    document.querySelector('.topbar')?.addEventListener('click', handleClick);

    const rail = railRoot();
    if (rail) {
      rail.addEventListener('click', handleRailClick);
      rail.addEventListener('submit', handleRailSubmit);
      rail.addEventListener('keydown', handleRailKeydown);
      rail.addEventListener('input', handleInput);
    }
    document.addEventListener('keydown', handleGlobalKeydown);
    document.getElementById('coach-backdrop')?.addEventListener('click', () => closeCoach());

    state.theme.choice = storedThemeChoice();
    applyTheme();
    window.matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => {
      if (state.theme.choice === 'system') applyTheme();
    });

    window.addEventListener('resize', () => { syncCoachVisibility(); fitCoach(); });
    window.addEventListener('scroll', fitCoach, { passive: true });

    const payload = await safeCallBridge('bootstrap');
    if (payload) applyBootstrap(payload);
    else state.bootstrap = { ok: false, error: 'The local server did not answer. Check that the app is still running.' };

    state.selectedCategories = new Set((state.bootstrap.categories || []).map((item) => item.name));
    renderRail();

    if (state.bootstrap.ok) {
      await applyPreparedTestFromUrl();
      if (state.currentView === 'setup') {
        await restoreAttempt();
        renderRail();
      }
    }

    render();
    markWorkspaceReady();

    const job = await safeCallBridge('assistantJob');
    if (job?.state === 'running') {
      state.rail.lastQuestion = state.rail.transcript.filter(entry => entry.role === 'you').at(-1)?.text || '';
      if (job.purpose === 'check') {
        state.ringUi.checkedAnswer = state.ring?.answer || '';
        state.ringUi.check = 'running';
      }
      pollJob(job.jobId, job.purpose);
    } else if (isNarrow() && !state.rail.collapsed) {
      focusCoachStart();
    }
  }

  document.addEventListener('DOMContentLoaded', init);
})();
