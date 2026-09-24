(function () {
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
    collapsedLibraryCategories: new Set(),
    timerHandle: null,
  };

  const viewRoot = () => document.getElementById('view-root');
  const toastHost = () => document.getElementById('toast-host');

  function escapeHtml(value) {
    return String(value ?? '')
      .replaceAll('&', '&amp;')
      .replaceAll('<', '&lt;')
      .replaceAll('>', '&gt;')
      .replaceAll('"', '&quot;')
      .replaceAll("'", '&#39;');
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

  function formatElapsed(seconds) {
    const safe = Math.max(0, seconds || 0);
    const mins = Math.floor(safe / 60);
    const secs = safe % 60;
    return `${mins}m ${String(secs).padStart(2, '0')}s`;
  }

  function showToast(message, type = 'info') {
    const node = document.createElement('div');
    node.className = `toast toast--${type}`;
    node.textContent = message;
    toastHost().appendChild(node);
    window.setTimeout(() => node.remove(), 3200);
  }

  function callBridge(method, ...args) {
    const routeMap = {
      bootstrap: ['/api/bootstrap', 'GET'],
      generateTest: ['/api/generate-test', 'POST'],
      saveSession: ['/api/save-session', 'POST'],
      loadHistory: ['/api/history', 'GET'],
      openUrl: ['/api/open-url', 'POST'],
    };

    const [path, methodType] = routeMap[method];
    const options = { method: methodType, headers: {} };
    if (methodType === 'POST') {
      options.headers['Content-Type'] = 'application/json';
      options.body = JSON.stringify(args[0] || {});
    }

    return fetch(path, options).then((response) => response.json());
  }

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

  function syncTopMeta() {
    return;
  }

  function renderQuestionLibrary(questionLibrary) {
    if (!questionLibrary.length) {
      return `
        <section class="card library-pane">
          <div class="section-head section-head--tight">
            <div>
              <h3 class="section-title">Solved question library</h3>
              <p class="section-copy">No solved questions were detected in the repo.</p>
            </div>
          </div>
        </section>
      `;
    }

    const categories = questionLibrary
      .map(
        (group) => {
          const collapsed = state.collapsedLibraryCategories.has(group.category);
          return `
          <section class="library-group">
            <button class="library-group__trigger" data-action="toggle-library-group" data-category="${escapeHtml(group.category)}" aria-expanded="${collapsed ? 'false' : 'true'}">
              <span>${escapeHtml(group.category)}</span>
              <span class="library-group__meta">
                <span class="library-group__count">${escapeHtml(String(group.count))}</span>
                <span class="library-group__toggle">${collapsed ? '+' : '−'}</span>
              </span>
            </button>
            ${collapsed
              ? ''
              : `<div class="library-table">
              <div class="library-table__head">
                <span>Name</span>
                <span>Difficulty</span>
                <span>Solved</span>
              </div>
              ${group.questions
                .map(
                  (question) => `
                    <div class="library-row">
                      <div class="library-row__name">
                        <span>${escapeHtml(question.title)}</span>
                      </div>
                      <span class="library-row__difficulty">${escapeHtml(question.difficulty)}</span>
                      <span class="library-row__count mono">${escapeHtml(String(question.submissionCount || 0))}</span>
                    </div>
                  `,
                )
                .join('')}
            </div>`}
          </section>
        `;
        },
      )
      .join('');

    return `
      <aside class="card library-pane">
        <div class="section-head section-head--tight">
          <div>
            <h3 class="section-title">Solved question library</h3>
            <p class="section-copy">Grouped by category. Count by submissions.</p>
          </div>
        </div>
        <div class="library-scroll">${categories}</div>
      </aside>
    `;
  }

  function renderSetup() {
    const data = state.bootstrap;
    const categories = data.categories || [];
    const difficulty = data.difficultyCounts || {};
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
            <select id="difficultyFilter" data-field="difficultyFilter">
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
            <select id="countPreset" data-field="countPreset">
              <option value="1" ${state.custom.countPreset === '1' ? 'selected' : ''}>1</option>
              <option value="2" ${state.custom.countPreset === '2' ? 'selected' : ''}>2</option>
              <option value="3" ${state.custom.countPreset === '3' ? 'selected' : ''}>3</option>
              <option value="custom" ${state.custom.countPreset === 'custom' ? 'selected' : ''}>Custom</option>
            </select>
          </div>
        </div>
        ${state.custom.countPreset === 'custom'
          ? `<div class="field"><label for="countCustom">Custom count</label><div class="control-shell control-shell--number"><input id="countCustom" data-field="questionCount" type="number" min="1" max="50" value="${escapeHtml(String(state.custom.questionCount))}" /></div></div>`
          : '<div></div>'}
      </div>
    `;

    const presets = ['Light Review', 'Standard Interview', 'Start Praying']
      .map(
        (name) => {
          const toneClass =
            name === 'Light Review'
              ? 'preset-card--light'
              : name === 'Standard Interview'
                ? 'preset-card--standard'
                : 'preset-card--brutal';

          return `
          <button class="preset-card ${toneClass} ${state.selectedPreset === name ? 'is-selected' : ''}" data-action="select-preset" data-preset="${escapeHtml(name)}">
            <div class="preset-card__title">${escapeHtml(name)}</div>
            <div class="preset-card__summary">${escapeHtml(presetSummary(name))}</div>
          </button>
        `;
        },
      )
      .join('');

    const categoryButtons = categories
      .map(
        (category) => `
          <button class="chip-button ${state.selectedCategories.has(category.name) ? 'is-active' : ''}" data-action="toggle-category" data-category="${escapeHtml(category.name)}">
            <span>${escapeHtml(category.name)}</span>
            <span class="chip-button__meta">${escapeHtml(String(category.count))} questions</span>
          </button>
        `,
      )
      .join('');

    viewRoot().innerHTML = `
      <div class="page-stack">
        <section class="hero card">
          <div>
            <h2>Build today’s review block</h2>
            <p>Pick a mode, narrow the pool, and open the selected problems on NeetCode.</p>
          </div>
          <div class="stats-grid">
            <div class="stat"><span class="stat__label">Solved pool</span><span class="stat__value">${escapeHtml(String(data.questionCount))}</span></div>
            <div class="stat"><span class="stat__label">Categories</span><span class="stat__value">${escapeHtml(String(categories.length))}</span></div>
            <div class="stat"><span class="stat__label">Saved sessions</span><span class="stat__value">${escapeHtml(String(state.history.length))}</span></div>
            <div class="stat"><span class="stat__label">Difficulty</span><span class="stat__value stat__value--split">${escapeHtml(String(difficulty.Easy || 0))}<span>E</span> ${escapeHtml(String(difficulty.Medium || 0))}<span>M</span> ${escapeHtml(String(difficulty.Hard || 0))}<span>H</span></span></div>
          </div>
        </section>

        <div class="setup-shell">
          <div class="setup-top">
              <section class="card mode-card">
                <div class="section-head">
                  <div>
                    <h3 class="section-title">Review mode</h3>
                    <p class="section-copy">Preset for quick starts. Custom for manual control.</p>
                  </div>
                </div>

                <div class="segmented" role="tablist" aria-label="Review mode type">
                  <button class="${state.modeType === 'custom' ? 'is-active' : ''}" data-action="set-mode" data-mode="custom">Custom</button>
                  <button class="${state.modeType === 'preset' ? 'is-active' : ''}" data-action="set-mode" data-mode="preset">Preset</button>
                </div>

                ${presetMode
                  ? `
                    <div class="preset-grid">${presets}</div>
                  `
                  : customFields}

                <div class="action-row">
                  <button class="button button--secondary" data-action="open-history">Open history</button>
                  <button class="button button--primary" data-action="start-review">Start review test</button>
                </div>
              </section>

              ${renderQuestionLibrary(questionLibrary)}
          </div>

          <section class="card">
                <div class="section-head">
                  <div>
                    <h3 class="section-title">Categories</h3>
                    <p class="section-copy">Limit the review pool by topic.</p>
                  </div>
                  <div class="chip-actions">
                    <button class="button button--secondary" data-action="select-all-categories">Select all</button>
                    <button class="button button--secondary" data-action="clear-categories">Clear all</button>
                  </div>
                </div>
                <div class="chip-grid">${categoryButtons}</div>
          </section>
        </div>
      </div>
    `;
  }

  function renderQuestionCard(question) {
    return `
      <article class="card question-card">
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
      </article>
    `;
  }

  function renderTest() {
    const test = state.currentTest;
    const categories = (test.config.selectedCategories || []).join(', ');

    viewRoot().innerHTML = `
      <div class="page-stack">
        <section class="card test-header">
          <div class="test-headline">
            <div class="muted">Review in progress</div>
            <h2 class="page-title">${escapeHtml(test.config.modeName)}</h2>
            <div class="test-summary">
              <span>${escapeHtml(String(test.config.questionCount))} questions</span>
              <span>${escapeHtml(String(test.config.timerMinutes))} minutes</span>
              <span>${escapeHtml(test.config.difficultyFilter)}</span>
              <span>${escapeHtml(categories || 'All categories')}</span>
            </div>
          </div>

          <div class="timer-block">
            <div class="timer-block__label">Time remaining</div>
            <div id="timer-value" class="timer-block__value">${formatDuration(test.durationSeconds)}</div>
            <button class="button button--secondary" data-action="finish-test">End test</button>
          </div>
        </section>

        <section class="question-grid">
          ${test.questions.map(renderQuestionCard).join('')}
        </section>
      </div>
    `;

    startTimer();
  }

  function renderResults() {
    const test = state.currentTest;
    const elapsed = elapsedSeconds();

    const cards = test.questions
      .map((question) => {
        const current = state.results[question.slug] || 'partial';
        return `
          <article class="card result-card">
            <div class="card-title-row">
              <h3 class="card-title">${escapeHtml(question.title)}</h3>
              <span class="${badgeClass(question.difficulty)}">${escapeHtml(question.difficulty)}</span>
            </div>
            <div class="meta-row">
              <span class="badge">${escapeHtml(question.category)}</span>
              ${question.repoPath ? `<span class="mono">${escapeHtml(question.repoPath)}</span>` : ''}
            </div>
            <div class="results-status">
              ${['solved clean', 'solved messy', 'partial', 'failed']
                .map(
                  (result) => `
                    <button class="status-pill ${current === result ? 'is-selected' : ''}" data-action="set-result" data-slug="${escapeHtml(question.slug)}" data-result="${escapeHtml(result)}">${escapeHtml(result)}</button>
                  `,
                )
                .join('')}
            </div>
          </article>
        `;
      })
      .join('');

    viewRoot().innerHTML = `
      <div class="page-stack">
        <section class="card">
          <div class="section-head">
            <div>
              <h2 class="page-title">Mark the session</h2>
              <p class="section-copy">Save the result for each question.</p>
            </div>
          </div>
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
      </div>
    `;
  }

  function renderHistory() {
    if (!state.history.length) {
      viewRoot().innerHTML = `
        <div class="page-stack">
          <section class="empty-state">
            <h3>No sessions yet</h3>
            <p class="muted">Save a review block to populate history.</p>
            <button class="button button--primary" data-action="back-to-setup">Back to setup</button>
          </section>
        </div>
      `;
      return;
    }

    const selected = state.history[Math.min(state.selectedHistoryIndex, state.history.length - 1)];
    const sessionList = state.history
      .map(
        (session, index) => `
          <button class="session-list__item ${index === state.selectedHistoryIndex ? 'is-active' : ''}" data-action="select-session" data-index="${index}">
            <span class="session-list__title">${escapeHtml(session.fileName)}</span>
            <span class="session-list__meta">${escapeHtml(session.date)} • ${escapeHtml(session.modeName)} • ${escapeHtml(session.summary)}</span>
          </button>
        `,
      )
      .join('');

    const questions = (selected.questions || [])
      .map(
        (question) => `
          <div class="question-list__row">
            <strong>${escapeHtml(question.title)}</strong>
            <span class="muted">${escapeHtml(question.category)} • ${escapeHtml(question.difficulty)} • ${escapeHtml(question.result)}</span>
          </div>
        `,
      )
      .join('');

    viewRoot().innerHTML = `
      <div class="page-stack">
        <div class="section-head">
          <div>
            <h2 class="page-title">Session history</h2>
            <p class="section-copy">Saved review sessions.</p>
          </div>
          <button class="button button--secondary" data-action="back-to-setup">Back to setup</button>
        </div>

        <div class="history-layout">
          <section class="card">
            <div class="section-head">
              <div>
                <h3 class="section-title">Saved sessions</h3>
                <p class="section-copy">Newest sessions first.</p>
              </div>
            </div>
            <div class="session-list">${sessionList}</div>
          </section>

          <section class="card detail-stack">
            <div>
              <h3 class="section-title">${escapeHtml(selected.fileName)}</h3>
              <p class="section-copy">${escapeHtml(selected.summary)}</p>
            </div>

            <div class="detail-grid">
              <div class="detail-item"><span class="detail-item__label">Date</span>${escapeHtml(selected.date)}</div>
              <div class="detail-item"><span class="detail-item__label">Mode</span>${escapeHtml(selected.modeName)}</div>
              <div class="detail-item"><span class="detail-item__label">Timer</span>${escapeHtml(String(selected.timerMinutes))} min</div>
              <div class="detail-item"><span class="detail-item__label">Elapsed</span>${escapeHtml(formatElapsed(selected.elapsedSeconds))}</div>
            </div>

            <div class="card card--subtle">
              <div class="section-head">
                <div>
                  <h3 class="section-title">Questions</h3>
                  <p class="section-copy">Question set and recorded result.</p>
                </div>
              </div>
              <div class="question-list">${questions}</div>
            </div>
          </section>
        </div>
      </div>
    `;
  }

  function renderError(message) {
    viewRoot().innerHTML = `
      <div class="error-state">
        <h3>Could not load reviewer</h3>
        <p class="muted">${escapeHtml(message)}</p>
      </div>
    `;
  }

  function render() {
    syncTopMeta();

    if (!state.bootstrap) {
      viewRoot().innerHTML = `
        <div class="empty-state">
          <h3>Loading reviewer</h3>
          <p class="muted">Connecting the local C++ core to the frontend.</p>
        </div>
      `;
      return;
    }

    if (!state.bootstrap.ok) {
      renderError(state.bootstrap.error || 'Unknown bootstrap error.');
      return;
    }

    if (state.currentView === 'setup') {
      renderSetup();
      return;
    }
    if (state.currentView === 'test') {
      renderTest();
      return;
    }
    if (state.currentView === 'results') {
      renderResults();
      return;
    }
    renderHistory();
  }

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
    stopTimer();
    state.currentView = 'results';
    render();
  }

  function startTimer() {
    stopTimer();
    const update = () => {
      const node = document.getElementById('timer-value');
      if (!node || !state.currentTest) {
        stopTimer();
        return;
      }
      const seconds = remainingSeconds();
      node.textContent = formatDuration(seconds);
      if (seconds <= 0) {
        transitionToResults();
      }
    };
    update();
    state.timerHandle = window.setInterval(update, 1000);
  }

  async function startReview() {
    if (!state.selectedCategories.size) {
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

    await applyGeneratedTest(payload);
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
    };
    state.results = Object.fromEntries(response.questions.map((question) => [question.slug, 'partial']));
    state.currentView = 'test';
    return true;
  }

  async function applyPreparedTestFromUrl() {
    const params = new URLSearchParams(window.location.search);
    const slugParam = params.get('slugs');
    if (!slugParam) return false;

    const slugs = slugParam
      .split(',')
      .map((slug) => slug.trim())
      .filter(Boolean);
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
    render();
    showToast(`Saved ${response.fileName}`, 'success');
  }

  function setAllCategories(enabled) {
    const categories = state.bootstrap.categories || [];
    state.selectedCategories = enabled ? new Set(categories.map((item) => item.name)) : new Set();
    render();
  }

  function handleClick(event) {
    const target = event.target.closest('[data-action]');
    if (!target) return;

    const { action } = target.dataset;
    if (action === 'set-mode') {
      state.modeType = target.dataset.mode;
      render();
      return;
    }
    if (action === 'select-preset') {
      state.selectedPreset = target.dataset.preset;
      render();
      return;
    }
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
    if (action === 'select-all-categories') {
      setAllCategories(true);
      return;
    }
    if (action === 'clear-categories') {
      setAllCategories(false);
      return;
    }
    if (action === 'start-review') {
      startReview();
      return;
    }
    if (action === 'open-history') {
      state.currentView = 'history';
      render();
      return;
    }
    if (action === 'back-to-setup') {
      stopTimer();
      state.currentView = 'setup';
      render();
      return;
    }
    if (action === 'open-url') {
      callBridge('openUrl', { url: target.dataset.url });
      return;
    }
    if (action === 'finish-test') {
      transitionToResults();
      return;
    }
    if (action === 'set-result') {
      state.results[target.dataset.slug] = target.dataset.result;
      render();
      return;
    }
    if (action === 'save-session') {
      saveSession();
      return;
    }
    if (action === 'select-session') {
      state.selectedHistoryIndex = Number(target.dataset.index || '0');
      render();
    }
  }

  function handleChange(event) {
    const target = event.target;
    const field = target.dataset.field;
    if (!field) return;

    if (field === 'timerPreset') state.custom.timerPreset = target.value;
    if (field === 'timerMinutes') state.custom.timerMinutes = Number(target.value || 30);
    if (field === 'countPreset') state.custom.countPreset = target.value;
    if (field === 'questionCount') state.custom.questionCount = Number(target.value || 2);
    if (field === 'difficultyFilter') state.custom.difficultyFilter = target.value;

    render();
  }

  async function init() {
    viewRoot().addEventListener('click', handleClick);
    viewRoot().addEventListener('change', handleChange);

    state.bootstrap = await callBridge('bootstrap');
    state.history = state.bootstrap.history || [];
    state.selectedCategories = new Set((state.bootstrap.categories || []).map((item) => item.name));
    if (state.bootstrap.ok) {
      await applyPreparedTestFromUrl();
    }
    render();
  }

  document.addEventListener('DOMContentLoaded', init);
})();
