// Charter: a learner completes one real exercise without losing their work.
// Start: isolated Qt app, empty records, shipped exercise content, stub coach.
// Journey: start, answer, pause, reload, resume, check, save the verified result.
// Evidence: actual code and labelled answer field; saved draft/time; feedback;
// one result. Also cover coach cancellation and narrow-screen reachability.
// Stop: result confirmation. No real model calls or user records are touched.

const { test: base, expect } = require('@playwright/test');
const { spawn } = require('node:child_process');
const { once } = require('node:events');
const fs = require('node:fs');
const path = require('node:path');
const readline = require('node:readline');

const repo = path.resolve(__dirname, '..');
const exerciseDocument = JSON.parse(fs.readFileSync(path.join(repo, 'practice/exercises.json'), 'utf8'));
const exercises = exerciseDocument.modules.flatMap(module => module.variants);
const d01Module = exerciseDocument.modules.find(module => module.id === 'D01');
const first = exercises.find(e => e.id === 'D01');
const second = exercises.find(e => e.id === 'D01-2');
const debugExercise = exercises.find(e => e.id === 'D02');

const test = base.extend({
  workspace: async ({}, use) => {
    const child = spawn('python3', ['-u', 'tests/support/workspace_fixture.py'], { cwd: repo });
    let errors = '';
    child.stderr.on('data', data => { errors += data; });
    const lines = readline.createInterface({ input: child.stdout });
    try {
      const endpoint = await new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error('Fixture startup timeout: ' + errors)), 15000);
        child.once('exit', code => { clearTimeout(timer); reject(new Error(`Fixture exited ${code}: ${errors}`)); });
        lines.once('line', line => {
          clearTimeout(timer);
          try { resolve(JSON.parse(line)); } catch (error) { reject(error); }
        });
      });
      await use(endpoint);
    } finally {
      lines.close();
      if (child.exitCode === null) {
        child.kill('SIGTERM');
        await once(child, 'exit');
      }
    }
  },
});

async function begin(page, workspace) {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Start practice', exact: true }).click();
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
}

async function openCoach(page) {
  // Navigation finishes before the async workspace bootstrap. Inspecting the
  // empty rail earlier can make this helper close the coach as it first opens.
  await expect(page.getByRole('main').getByRole('heading', { level: 1 })).toBeVisible();
  const question = page.getByLabel('Ask the coach', { exact: true });
  if (!(await question.isVisible())) {
    await page.getByRole('button', { name: 'Coach', exact: true }).click();
  }
  await expect(question).toBeInViewport();
  return question;
}

// The coach is a side panel above 1180px and a modal dialog at or below it.
async function coachPanel(page) {
  const complementary = page.getByRole('complementary', { name: 'Coach', exact: true });
  if (await complementary.count()) return complementary;
  const dialog = page.getByRole('dialog', { name: 'Coach', exact: true });
  await expect(dialog).toBeVisible();
  return dialog;
}

// Revealing an answer requires the inline confirmation before any request.
async function revealAnswer(page) {
  await page.getByRole('button', { name: 'Show answer', exact: true }).click();
  const keepWorking = page.getByRole('button', { name: 'Keep working', exact: true });
  if (await keepWorking.isVisible()) {
    await page.getByRole('button', { name: 'Show answer', exact: true }).click();
  }
}

// ---------------------------------------------------------------------------
// Shared measurements for the refinement checks (UX-01 .. UX-22)
// ---------------------------------------------------------------------------

function relativeLuminance(rgb) {
  const channels = rgb.match(/[\d.]+/g).slice(0, 3).map(Number).map(c => c / 255)
    .map(c => (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4));
  return channels[0] * 0.2126 + channels[1] * 0.7152 + channels[2] * 0.0722;
}

function contrastRatio(a, b) {
  const first = relativeLuminance(a);
  const second = relativeLuminance(b);
  return (Math.max(first, second) + 0.05) / (Math.min(first, second) + 0.05);
}

async function noPageOverflow(page) {
  expect(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth)).toBeTruthy();
}

async function savedSessionFiles(workspace) {
  return fs.readdirSync(path.join(workspace.root, 'Review sessions')).filter(n => /^session.*\.json$/.test(n));
}

function reviewLog(workspace) {
  return fs.readFileSync(path.join(workspace.root, 'practice/review-log.md'), 'utf8');
}

// The judge trip compiles with two sanitizer builds and reruns every case, so
// every browser assertion that waits on it uses this budget.
const JUDGE_TRIP = { timeout: 20000 };

// Workspace actions move under the pointer while a check or a save settles, and
// a coordinate click that lands mid-shift can hit a neighbour. This still proves
// the control is the real hit target inside the viewport (no overlap, no
// off-screen), then dispatches the click to the element itself.
async function clickAction(page, name) {
  const target = page.getByRole('button', { name, exact: true });
  await expect(target).toBeVisible();
  await target.scrollIntoViewIfNeeded();
  await target.evaluate(node => node.scrollIntoView({ block: 'center', behavior: 'auto' }));
  const geometry = await target.evaluate((node) => {
    const box = node.getBoundingClientRect();
    const x = box.x + box.width / 2;
    const y = box.y + box.height / 2;
    const hit = document.elementFromPoint(x, y);
    return {
      hitIsSelf: hit === node || node.contains(hit),
      centerInside: x >= 0 && x <= window.innerWidth && y >= 0 && y <= window.innerHeight,
    };
  });
  expect(geometry.hitIsSelf).toBeTruthy();
  expect(geometry.centerInside).toBeTruthy();
  await target.dispatchEvent('click');
  return target;
}

async function startBankRow(page, workspace, bankId, mode = 'practice') {
  const response = await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId, mode } });
  expect((await response.json()).ok).toBeTruthy();
}

test('answer survives pause and reload, then saves a verified result', async ({ page, workspace }) => {
  await begin(page, workspace);
  await expect(page.getByRole('main')).toContainText('#include');
  const answer = page.getByLabel('Your answer', { exact: true });
  await answer.fill(first.expectedOutput);
  await page.getByRole('button', { name: 'Save and leave', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Resume practice', exact: true })).toBeVisible();
  await page.reload();
  await page.getByRole('button', { name: 'Resume practice', exact: true }).click();
  await expect(answer).toHaveValue(first.expectedOutput);
  await page.getByRole('button', { name: 'Check answer', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();
  await page.getByRole('button', { name: 'Save result', exact: true }).click();
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
  const files = fs.readdirSync(path.join(workspace.root, 'Review sessions')).filter(n => /^session.*\.json$/.test(n));
  expect(files).toHaveLength(1);
  const saved = JSON.parse(fs.readFileSync(path.join(workspace.root, 'Review sessions', files[0]), 'utf8'));
  expect(saved.questions[0].result).toBe('solved clean');
});

test('checking a wrong answer gives feedback before self-assessment', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.getByLabel('Your answer', { exact: true }).fill('not the program output');
  await page.getByRole('button', { name: 'Check answer', exact: true }).click();
  await expect(page.getByRole('main')).toContainText(/expected|not quite|does not match|try again/i);
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();
  expect(fs.readdirSync(path.join(workspace.root, 'Review sessions')).filter(n => /^session.*\.json$/.test(n))).toHaveLength(0);
});

test('coach can be cancelled while the answer is saved', async ({ page, workspace }) => {
  await begin(page, workspace);
  const question = await openCoach(page);
  await question.fill('__slow__ Explain what a reference is.');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();
  await page.getByLabel('Your answer', { exact: true }).fill('I can still type while the coach is working.');
  await page.getByRole('button', { name: 'Cancel response', exact: true }).click();
  await page.getByRole('button', { name: 'Save and leave', exact: true }).click();
  await page.getByRole('button', { name: 'Resume practice', exact: true }).click();
  await expect(page.getByLabel('Your answer', { exact: true })).toHaveValue('I can still type while the coach is working.');
});

test('390px layout keeps the primary task and coach reachable without page overflow', async ({ page, workspace }, testInfo) => {
  await page.setViewportSize({ width: 390, height: 844 });
  await page.goto(workspace.url);
  await expect(page.getByRole('button', { name: 'Start practice', exact: true })).toBeInViewport();
  await page.screenshot({ path: testInfo.outputPath('today-390.png') });
  expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBeTruthy();
  const question = await openCoach(page);
  const coach = await coachPanel(page);
  await question.fill('__hostile__');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect(coach).toContainText('<img');
  expect(await page.evaluate(() => window.__unsafe)).toBeUndefined();
  expect(await coach.locator('img').count()).toBe(0);
  await expect(page.getByLabel('Ask the coach', { exact: true })).toBeInViewport();
  await page.screenshot({ path: testInfo.outputPath('coach-390.png') });
});

test('primary action is keyboard reachable and its text meets contrast', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  const start = page.getByRole('button', { name: 'Start practice', exact: true });
  await expect(start).toBeVisible();
  // Walk the real tab order. Do not programmatically focus the target.
  let reached = false;
  for (let i = 0; i < 24; i += 1) {
    await page.keyboard.press('Tab');
    reached = await start.evaluate(e => document.activeElement === e);
    if (reached) break;
  }
  expect(reached).toBeTruthy();
  const textContrast = e => {
    const s = getComputedStyle(e);
    const luminance = rgb => {
      const v = rgb.match(/[\d.]+/g).slice(0, 3).map(Number).map(c => c / 255).map(c => c <= .04045 ? c / 12.92 : ((c + .055) / 1.055) ** 2.4);
      return v[0] * .2126 + v[1] * .7152 + v[2] * .0722;
    };
    const a = luminance(s.color), b = luminance(s.backgroundColor);
    return (Math.max(a, b) + .05) / (Math.min(a, b) + .05);
  };
  expect(await start.evaluate(textContrast)).toBeGreaterThanOrEqual(4.5);
  await start.hover();
  expect(await start.evaluate(textContrast)).toBeGreaterThanOrEqual(4.5);
  await page.keyboard.press('Enter');
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
});

test('roadmap and library do not compete with the home exercise', async ({ page, workspace }, testInfo) => {
  await page.goto(workspace.url);
  await expect(page.getByRole('button', { name: 'Start practice', exact: true })).toBeVisible();
  await page.screenshot({ path: testInfo.outputPath('today-desktop.png') });
  await expect(page.getByRole('button', { name: 'Start review test', exact: true })).not.toBeVisible();
  await page.getByRole('button', { name: 'Roadmap', exact: true }).click();
  await expect(page.getByRole('main')).toContainText(/C\+\+|ownership|memory|starting point/i);
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await expect(page.getByRole('main')).toContainText(/problems/i);
  await page.getByRole('tab', { name: 'Timed review' }).click();
  await expect(page.getByRole('main')).toContainText(/timer|minutes|difficulty/i);
  await page.getByRole('button', { name: 'Today', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Start practice', exact: true })).toBeVisible();
});

test('a failed coach response keeps the question available for recovery', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  const question = await openCoach(page);
  await question.fill('__fail__');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  const coach = page.getByRole('complementary', { name: 'Coach', exact: true });
  await expect(coach).toContainText(/failure|could not|couldn't|try again/i);
  await expect(page.getByRole('button', { name: /retry/i })).toBeVisible();
  await expect(question).toHaveValue('__fail__');
  await question.fill('What does RAII do?');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect(coach).toContainText('RAII ties cleanup to object lifetime.');
});

test('requesting an answer immediately after typing does not erase the draft', async ({ page, workspace }) => {
  await begin(page, workspace);
  const answer = page.getByLabel('Your answer', { exact: true });
  await answer.fill('My partial answer stays here.');
  await openCoach(page);
  await revealAnswer(page);
  await expect(answer).toHaveValue('My partial answer stays here.');
  await expect(await coachPanel(page)).toContainText('Expected output');
  await page.getByRole('button', { name: 'Save and leave', exact: true }).click();
  await page.reload();
  await page.getByRole('button', { name: 'Resume practice', exact: true }).click();
  await expect(answer).toHaveValue('My partial answer stays here.');
  const coach = await openCoach(page);
  await expect(await coachPanel(page)).toContainText('Expected output');
  await expect(coach).toBeVisible();
});

test('desktop coach input and send button fit wholly in the viewport', async ({ page, workspace }, testInfo) => {
  await begin(page, workspace);
  await openCoach(page);
  const ask = page.getByRole('button', { name: 'Ask', exact: true });
  const box = await ask.boundingBox();
  expect(box.y + box.height).toBeLessThanOrEqual(800);
  await page.screenshot({ path: testInfo.outputPath('exercise-desktop.png') });
});

test('mock help is explicit and a revealed answer is saved as guided', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByText('Choose another exercise', { exact: true }).click();
  await expect(page.getByRole('main')).toContainText('Mock interview runs under interview rules');
  await page.getByRole('button', { name: 'Mock interview', exact: true }).click();
  const question = page.getByLabel('Ask the coach', { exact: true });
  await expect(question).toBeDisabled();
  await openCoach(page);
  await expect(await coachPanel(page)).toContainText('Mock interview. Use Request help');
  await page.getByRole('button', { name: 'Request help', exact: true }).click();
  await revealAnswer(page);
  await expect(await coachPanel(page)).toContainText('Expected output');
  await page.getByLabel('Your answer', { exact: true }).fill(first.expectedOutput);
  await page.getByRole('button', { name: 'Check answer', exact: true }).click();
  await page.getByRole('button', { name: 'Save result', exact: true }).click();
  await expect(page.getByRole('heading', { name: 'Practice saved' })).toBeVisible();
  const log = fs.readFileSync(path.join(workspace.root, 'practice/review-log.md'), 'utf8');
  expect(log).toContain('Attempt: guided');
});

test('code can be repaired after compiler feedback without revealing a solution', async ({ page, workspace }) => {
  await page.request.post(workspace.url + '/api/ring/start', { data: { bankId: 'D04', mode: 'practice' } });
  await page.goto(workspace.url);
  const code = page.getByLabel('Your code', { exact: true });
  await code.fill('this is not valid C++');
  await page.getByRole('button', { name: 'Check answer', exact: true }).click();
  await expect(page.getByRole('main')).toContainText('Your code did not compile.', { timeout: 15000 });
  const correct = fs.readFileSync(path.join(repo, 'judge/problems/two-sum/solutions/correct.cpp'), 'utf8');
  await code.fill(correct);
  await page.getByRole('button', { name: 'Check answer', exact: true }).click();
  // A full judge trip compiles with both sanitizers and reruns every case twice
  // (sanity build, then a warmed -O2 build), which is several seconds even warm.
  await expect(page.getByRole('main')).toContainText('All 3 test cases passed.', { timeout: 20000 });
  await page.getByRole('button', { name: 'Save result', exact: true }).click();
  await expect(page.getByRole('heading', { name: 'Practice saved' })).toBeVisible();
  expect(fs.readFileSync(path.join(workspace.root, 'practice/review-log.md'), 'utf8')).toContain('Attempt: independent');
});

test('an output exercise can be completed using only the keyboard', async ({ page, workspace }) => {
  async function tabTo(locator) {
    for (let i = 0; i < 25; i += 1) {
      await page.keyboard.press('Tab');
      if (await locator.evaluate(element => element === document.activeElement)) return;
    }
    throw new Error('The control was not reachable through the tab order');
  }
  await page.goto(workspace.url);
  await tabTo(page.getByRole('button', { name: 'Start practice', exact: true }));
  await page.keyboard.press('Enter');
  const answer = page.getByLabel('Your answer', { exact: true });
  await expect(answer).toBeVisible();
  await tabTo(answer);
  await page.keyboard.insertText(first.expectedOutput);
  await tabTo(page.getByRole('button', { name: 'Check answer', exact: true }));
  await page.keyboard.press('Enter');
  const save = page.getByRole('button', { name: 'Save result', exact: true });
  await expect(save).toBeVisible();
  await tabTo(save);
  await page.keyboard.press('Enter');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
});

test('a delayed help response cannot replace typing done while it was in flight', async ({ page, workspace }) => {
  let release;
  let responseHeld = false;
  const gate = new Promise(resolve => { release = resolve; });
  await page.route('**/api/ring/help', async route => {
    const response = await route.fetch();
    responseHeld = true;
    await gate;
    await route.fulfill({ response });
  });
  try {
    await begin(page, workspace);
    await openCoach(page);
    const answer = page.getByLabel('Your answer', { exact: true });
    await answer.fill('original draft');
    await revealAnswer(page);
    await expect.poll(() => responseHeld).toBeTruthy();
    await answer.fill('newer typing must survive');
    release();
    await expect(await coachPanel(page)).toContainText('Expected output');
    await expect(answer).toHaveValue('newer typing must survive');
    await page.getByRole('button', { name: 'Save and leave', exact: true }).click();
    await page.reload();
    await page.getByRole('button', { name: 'Resume practice', exact: true }).click();
    await expect(answer).toHaveValue('newer typing must survive');
  } finally { release(); }
});

test('pausing during a hint leaves help usable after resuming', async ({ page, workspace }) => {
  let requests = 0;
  page.on('request', request => { if (request.url().endsWith('/api/ring/help')) requests += 1; });
  await begin(page, workspace);
  await openCoach(page);
  await page.getByRole('button', { name: 'Get a hint', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();
  await page.getByRole('button', { name: 'Save and leave', exact: true }).click();
  await page.getByRole('button', { name: 'Resume practice', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).not.toBeVisible();
  await page.getByRole('button', { name: 'Get a hint', exact: true }).click();
  await expect.poll(() => requests).toBeGreaterThanOrEqual(2);
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).not.toBeVisible();
  await revealAnswer(page);
  await expect.poll(() => requests).toBeGreaterThanOrEqual(3);
  await expect(await coachPanel(page)).toContainText('Expected output');
});

test('the timed review starts, resumes after navigation, and saves into history', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.getByRole('tab', { name: 'Timed review' }).click();
  await page.getByLabel('Question count', { exact: true }).selectOption('1');
  await page.getByRole('button', { name: 'Start review test', exact: true }).click();
  await expect(page.getByRole('button', { name: 'End test', exact: true })).toBeVisible();
  await page.getByRole('button', { name: 'Roadmap', exact: true }).click();
  await page.getByRole('button', { name: 'Today', exact: true }).click();
  await page.getByRole('button', { name: 'Resume review', exact: true }).click();
  await page.getByRole('button', { name: 'End test', exact: true }).click();
  await page.getByRole('button', { name: 'Save session', exact: true }).click();
  await expect(page.getByRole('heading', { name: 'History', exact: true })).toBeVisible();
  expect(fs.readdirSync(path.join(workspace.root, 'Review sessions')).filter(name => /^session.*\.json$/.test(name))).toHaveLength(1);
});

test('a delayed old poll cannot hide the cancellation control for a newer job', async ({ page, workspace }) => {
  let release;
  let held = false;
  let oldJobId = '';
  const gate = new Promise(resolve => { release = resolve; });
  await page.route('**/api/assistant/job', async route => {
    const response = await route.fetch();
    const result = await response.json();
    if (!held && result.state === 'done' && result.jobId) {
      held = true;
      oldJobId = result.jobId;
      await gate;
    }
    await route.fulfill({ response });
  });
  try {
    await page.goto(workspace.url);
    const question = await openCoach(page);
    await question.fill('First question');
    await page.getByRole('button', { name: 'Ask', exact: true }).click();
    await expect.poll(() => held).toBeTruthy();
    await page.getByRole('button', { name: 'Cancel response', exact: true }).click();
    await question.fill('__slow__ second question');
    const secondResponse = page.waitForResponse(response => response.url().endsWith('/api/assistant/ask'));
    await page.getByRole('button', { name: 'Ask', exact: true }).click();
    const secondJob = await (await secondResponse).json();
    const oldResponse = page.waitForResponse(async response => response.url().endsWith('/api/assistant/job') && (await response.json()).jobId === oldJobId);
    release();
    await (await oldResponse).finished();
    // Observe after the released fetch and a browser rendering opportunity,
    // rather than sleeping an arbitrary amount of model time.
    await page.evaluate(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))));
    await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();
    await expect(page.getByRole('button', { name: 'Ask', exact: true })).toBeDisabled();
    const serverJob = await (await page.request.get(workspace.url + '/api/assistant/job')).json();
    expect(serverJob.jobId).toBe(secondJob.jobId);
    expect(serverJob.state).toBe('running');
    await page.getByRole('button', { name: 'Cancel response', exact: true }).click();
  } finally { release(); }
});

// ---------------------------------------------------------------------------
// Workspace UX refinement acceptance checks (spec Section 14)
// ---------------------------------------------------------------------------

test('UX-01 fresh Today has one primary action, no coach column, no counters or estimate', async ({ page, workspace }, testInfo) => {
  await page.goto(workspace.url);
  const start = page.getByRole('button', { name: 'Start practice', exact: true });
  await expect(start).toBeVisible();
  expect(await page.locator('.button--primary').count()).toBe(1);

  // The coach starts closed: no empty reserved column on desktop.
  expect(await page.locator('#rail-root').isVisible()).toBeFalsy();
  const tracks = await page.evaluate(() => getComputedStyle(document.querySelector('.app-shell')).gridTemplateColumns.trim().split(/\s+/));
  expect(tracks).toHaveLength(1);

  // No streak or zero-due counters in the header; no fixed completion estimate.
  const header = await page.getByRole('banner').innerText();
  expect(header).not.toMatch(/streak/i);
  expect(header).not.toMatch(/\bdue\b/i);
  expect(header).not.toMatch(/\d+\s+due/i);
  const main = await page.getByRole('main').innerText();
  expect(main).not.toMatch(/about\s+\d+\s+minutes/i);
  expect(main).not.toMatch(/\d+\s+minutes?\b/i);

  // Grounded recommendation facts: title, description, task label, reason.
  await expect(page.getByRole('main')).toContainText('Output prediction');
  await expect(page.getByRole('main')).toContainText('Next in your current stage');
  await expect(page.getByRole('main')).toContainText(d01Module.title);

  // Each alternative names its exercise and its task kind, and the mock
  // restriction is stated before it can be started.
  await page.getByText('Choose another exercise', { exact: true }).click();
  const alternatives = page.locator('.candidate-row:not(.candidate-row--mock)');
  expect(await alternatives.count()).toBeGreaterThanOrEqual(1);
  const labels = await alternatives.locator('button').evaluateAll(nodes => nodes.map(n => n.getAttribute('aria-label')));
  expect(labels.every(label => /^Choose .+/.test(label || ''))).toBeTruthy();
  await expect(page.getByRole('main')).toContainText('C++ code');
  await expect(page.getByRole('main')).toContainText('Mock interview runs under interview rules');
  await page.getByText('Choose another exercise', { exact: true }).click();

  // Content-sized primary action on desktop.
  const box = await start.boundingBox();
  expect(box.width).toBeLessThan(420);
  expect(await page.title()).toBe('Today · dojo');
  await noPageOverflow(page);
  await page.screenshot({ path: testInfo.outputPath('today-ux-desktop.png') });
});

test('UX-02 unfinished work stays visible and never blocks the next exercise', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.getByLabel('Your answer', { exact: true }).fill('half an answer');
  await clickAction(page, 'Save and leave');
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  await expect(page.getByRole('main')).toContainText('In progress');
  await expect(page.getByRole('button', { name: 'Resume practice', exact: true })).toBeVisible();
  await expect(page.getByRole('button', { name: 'Start practice', exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Draft saved');

  // Finish the attempt, then make the result write fail exactly as the API
  // suite does, so the record stays incomplete across a reload.
  await clickAction(page, 'Resume practice');
  await page.getByLabel('Your answer', { exact: true }).fill(first.expectedOutput);
  await clickAction(page, 'Check answer');
  const log = path.join(workspace.root, 'practice/review-log.md');
  fs.unlinkSync(log);
  fs.mkdirSync(log);
  await clickAction(page, 'Save result');
  await expect(page.getByRole('main')).toContainText('Result not fully saved', { timeout: 15000 });
  await expect(page.getByRole('button', { name: 'Finish saving result', exact: true })).toBeVisible();
  const other = await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D02', mode: 'practice' } })).json();
  expect(other.ok).toBeTruthy();
  await page.reload();
  await expect(page.getByRole('button', { name: 'Finish saving result', exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Choose another exercise');
  await expect(page.getByRole('button', { name: 'Browse the library', exact: true })).toBeVisible();
  expect(await page.locator('.button--primary:visible').count()).toBe(1);
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempts.some(attempt => attempt.savingResult)).toBe(true);

  // A closing attempt that is no longer selected offers the direct retry in its
  // row. Resuming it would be refused before ringClose ever ran.
  const d01 = status.attempts.find(attempt => attempt.bankId === 'D01');
  expect(d01.savingResult).toBe(true);
  const d01row = page.locator(`.attempt-row[data-attempt-id="${d01.id}"]`);
  await expect(d01row.getByRole('button', { name: 'Finish saving result', exact: true })).toHaveCount(0);
  await page.locator(`.attempt-row[data-attempt-id="${other.attempt.id}"]`).getByRole('button', { name: 'Resume practice' }).click();
  await expect(page.locator('#exercise-title')).toBeVisible();
  await page.getByRole('button', { name: 'Today', exact: true }).click();
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(2);
  await expect(d01row.getByRole('button', { name: 'Finish saving result', exact: true })).toBeVisible();

  // Let the result write succeed this time, and watch that the retry never
  // resumes the attempt: a save attempt would be refused before the close.
  fs.rmdirSync(log);
  fs.writeFileSync(log, '# Review log\n\n');
  const saves = [];
  page.on('request', request => {
    if (request.method() !== 'POST' || !request.url().endsWith('/api/ring/save')) return;
    try { saves.push(JSON.parse(request.postData() || '{}')); } catch { saves.push({}); }
  });
  // Toasts remove themselves, so watch the host instead of sampling it later.
  await page.evaluate(() => {
    window.__toastText = [];
    new MutationObserver(records => {
      records.forEach(record => record.addedNodes.forEach(node => {
        if (node.nodeType === 1 && node.classList.contains('toast')) window.__toastText.push(node.textContent);
      }));
    }).observe(document.getElementById('toast-host'), { childList: true });
  });
  await clickAction(page, 'Finish saving result');
  await expect(page.getByRole('main')).toContainText('Practice saved', { timeout: 15000 });
  expect(saves.filter(payload => payload.attemptId === d01.id)).toHaveLength(0);
  expect(await page.evaluate(() => window.__toastText)).toEqual([]);
  const written = await savedSessionFiles(workspace);
  expect(written).toHaveLength(1);
  const session = JSON.parse(fs.readFileSync(path.join(workspace.root, 'Review sessions', written[0]), 'utf8'));
  expect(session.elapsed_seconds).toBe(d01.elapsedSeconds);
  expect(reviewLog(workspace).match(/attempt-id=/g)).toHaveLength(1);
  const closed = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(closed.attempts.map(attempt => attempt.bankId)).toEqual(['D02']);
  expect(closed.attempts.filter(attempt => attempt.running)).toHaveLength(0);
});

test('starting D02 from the library keeps D01 draft and both attempts resumable', async ({ page, workspace }) => {
  await begin(page, workspace);
  const d01 = page.getByLabel('Your answer', { exact: true });
  await d01.fill('D01 private draft');
  await clickAction(page, 'Save and leave');
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.getByRole('tab', { name: 'Banks' }).click();
  await page.getByRole('searchbox', { name: 'Search' }).fill('D02');
  const row = page.locator('.library-item[data-library-id="D02"]');
  await expect(row).toBeVisible();
  await row.getByRole('button', { name: 'Start D02', exact: true }).click();
  await expect(page.locator('#exercise-title')).toBeVisible();
  const editor = page.locator('#ring-answer');
  await expect(editor).toBeVisible();
  await editor.fill('D02 separate draft');
  await clickAction(page, 'Save and leave');
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(2);
  await page.reload();
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempts.map(attempt => attempt.bankId)).toEqual(expect.arrayContaining(['D01', 'D02']));
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(2);
  const d01id = status.attempts.find(attempt => attempt.bankId === 'D01').id;
  const d02id = status.attempts.find(attempt => attempt.bankId === 'D02').id;
  const d01row = page.locator(`.attempt-row[data-attempt-id="${d01id}"]`);
  await d01row.getByRole('button', { name: 'Resume practice' }).click();
  await expect(page.locator('#ring-answer')).toHaveValue('D01 private draft');
  await clickAction(page, 'Save and leave');
  const d02row = page.locator(`.attempt-row[data-attempt-id="${d02id}"]`);
  await d02row.getByRole('button', { name: 'Resume practice' }).click();
  await expect(page.locator('#ring-answer')).toHaveValue('D02 separate draft');
  await clickAction(page, 'Save and leave');
  await page.getByRole('button', { name: 'Roadmap', exact: true }).click();
  const roadmapStart = page.getByRole('button', { name: 'Resume D01', exact: true });
  await expect(roadmapStart).toBeVisible();
  await roadmapStart.click();
  await expect(page.locator('#exercise-title')).toBeVisible();
  await expect(page.locator('#ring-answer')).toHaveValue('D01 private draft');
  const laterStatus = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(laterStatus.attempts.map(attempt => attempt.bankId)).toContain('D01');
});

test('legacy status.attempt fallback remains visible and resumable when attempts is absent', async ({ page, workspace }) => {
  const started = await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D01', mode: 'practice' } })).json();
  expect(started.ok).toBeTruthy();
  const id = started.attempt.id;
  await page.request.post(`${workspace.url}/api/ring/save`, { data: { attemptId: id, answer: 'legacy draft', paused: true } });
  await page.route('**/api/ring/status', async route => {
    const response = await route.fetch();
    const body = await response.json();
    delete body.attempts;
    await route.fulfill({ response, json: body });
  });
  await page.goto(workspace.url);
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  await page.getByRole('button', { name: 'Resume practice', exact: true }).click();
  await expect(page.locator('#ring-answer')).toHaveValue('legacy draft');
});

test('an unreadable attempt store shows a recoverable error instead of an empty list', async ({ page, workspace }) => {
  await page.route('**/api/ring/status', route => route.fulfill({
    status: 200,
    contentType: 'application/json',
    body: JSON.stringify({ ok: false, error: 'Attempt storage is unreadable.' }),
  }));
  await page.goto(workspace.url);
  await expect(page.getByRole('alert')).toContainText('Attempt storage is unreadable.');
  await expect(page.getByRole('button', { name: 'Try again' })).toBeVisible();
});

test('starting a reused paused attempt restores its saved feedback', async ({ page, workspace }) => {
  await begin(page, workspace);
  const answer = page.locator('#ring-answer');
  await answer.fill(first.expectedOutput);
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Output matches');
  await clickAction(page, 'Save and leave');
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.getByRole('tab', { name: 'Banks' }).click();
  await page.getByRole('searchbox', { name: 'Search' }).fill('D01');
  await page.locator('.library-item[data-library-id="D01"]').getByRole('button', { name: 'Resume D01', exact: true }).click();
  await expect(page.locator('#ring-answer')).toHaveValue(first.expectedOutput);
  await expect(page.getByRole('main')).toContainText('Output matches');
});

test('a library row resumes its draft and opens a new variant beside it', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.locator('#ring-answer').fill('D01 draft stays');
  await clickAction(page, 'Save and leave');
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.getByRole('tab', { name: 'Banks' }).click();
  await page.getByRole('searchbox', { name: 'Search' }).fill('D01');
  const row = page.locator('.library-item[data-library-id="D01"]');
  await expect(row).toContainText('5 variants');
  await expect(row.getByRole('button', { name: 'Resume D01', exact: true })).toBeVisible();
  await expect(row.getByRole('button', { name: 'New variant for D01', exact: true })).toBeVisible();

  await row.getByRole('button', { name: 'New variant for D01', exact: true }).click();
  await expect(page.getByRole('heading', { name: second.title, exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Variant 2 of 5');
  await expect(page.locator('#ring-answer')).toHaveValue('');

  await page.getByRole('button', { name: 'Today', exact: true }).click();
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(2);
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  const draft = status.attempts.find(attempt => attempt.bankId === 'D01' && attempt.exercise.id === 'D01');
  expect(draft.answer).toBe('D01 draft stays');
});

test('a delayed older start cannot replace the newer selected attempt', async ({ page, workspace }) => {
  let release;
  let held = false;
  const gate = new Promise(resolve => { release = resolve; });
  await page.route('**/api/ring/start', async route => {
    const response = await route.fetch();
    if (route.request().postDataJSON().bankId === 'D02' && !held) {
      held = true;
      await gate;
    }
    await route.fulfill({ response });
  });
  try {
    await begin(page, workspace);
    await page.locator('#ring-answer').fill('D01 remains saved');
    await clickAction(page, 'Save and leave');
    await page.getByRole('button', { name: 'Library', exact: true }).click();
    await page.getByRole('tab', { name: 'Banks' }).click();
    const search = page.getByRole('searchbox', { name: 'Search' });
    await search.fill('D02');
    await page.locator('.library-item[data-library-id="D02"]').getByRole('button', { name: 'Start D02', exact: true }).click();
    await expect.poll(() => held).toBeTruthy();
    await search.fill('D03');
    await page.locator('.library-item[data-library-id="D03"]').getByRole('button', { name: 'Start D03', exact: true }).click();
    await expect(page.locator('#exercise-title')).toBeVisible();
    const newerTitle = await page.locator('#exercise-title').innerText();
    release();
    await expect(page.locator('#exercise-title')).toHaveText(newerTitle);
    expect(await page.locator('#ring-answer').inputValue()).toBe('');
  } finally { release(); }
});

test('coach ask names the selected attempt explicitly', async ({ page, workspace }) => {
  await begin(page, workspace);
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  const attemptId = status.attempt.id;
  let sentId = '';
  page.on('request', request => {
    if (request.url().endsWith('/api/assistant/ask')) sentId = request.postDataJSON().attemptId || '';
  });
  const question = await openCoach(page);
  await question.fill('Explain this task briefly.');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect.poll(() => sentId).toBe(attemptId);
  await expect(page.getByRole('complementary', { name: 'Coach', exact: true })).toContainText(/explain|task/i);
});

test('UX-03 recommendation reasons come from the backend and are omitted when absent', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await expect(page.getByRole('main')).toContainText('Next in your current stage');
  const bootstrap = await (await page.request.get(`${workspace.url}/api/bootstrap`)).json();
  expect(bootstrap.queue.top.reasonCategory).toBe('stage-anchor');
  expect(bootstrap.queue.top.reasonLabel).toBe('Next in your current stage');

  // An older backend that sends no reason must not get a count-based guess.
  await page.route('**/api/bootstrap', async route => {
    const response = await route.fetch();
    const body = await response.json();
    delete body.queue.top.reasonLabel;
    delete body.queue.top.reasonCategory;
    body.queue.next.forEach(item => { delete item.reasonLabel; delete item.reasonCategory; });
    await route.fulfill({ response, json: body });
  });
  await page.reload();
  await expect(page.getByRole('main')).toContainText('Output prediction');
  const main = await page.getByRole('main').innerText();
  expect(main).not.toContain('Next in your current stage');
  expect(main).not.toMatch(/priority\s*\d/i);
  expect(main).not.toMatch(/first exercise|next exercise/i);
});

test('UX-04 long source is reachable without a short nested code viewport', async ({ page, workspace }) => {
  await begin(page, workspace);
  const longSource = Array.from({ length: 90 }, (_, i) => `int value_${i + 1} = ${i + 1};  // line ${i + 1} of a long program`).join('\n');
  await page.evaluate((source) => { document.querySelector('.exercise-code code').textContent = source; }, longSource);

  const metrics = await page.evaluate(() => {
    const block = document.querySelector('.exercise-code');
    const style = getComputedStyle(block);
    return {
      maxHeight: style.maxHeight,
      overflowX: style.overflowX,
      clientHeight: block.clientHeight,
      scrollHeight: block.scrollHeight,
      pageOverflow: document.documentElement.scrollWidth <= window.innerWidth,
    };
  });
  // No fixed short cap, no nested vertical scroll pane, no page overflow.
  expect(metrics.maxHeight).toBe('none');
  expect(metrics.scrollHeight).toBeLessThanOrEqual(metrics.clientHeight + 2);
  expect(metrics.overflowX).toBe('auto');
  expect(metrics.pageOverflow).toBeTruthy();

  // The tail of the source and the answer field are both reachable.
  await page.locator('.exercise-code').evaluate(node => node.scrollIntoView({ block: 'end' }));
  await expect(page.getByRole('main')).toContainText('line 90 of a long program');
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();

  // A very long single line scrolls inside its own region instead of widening the page.
  await page.evaluate(() => { document.querySelector('.exercise-code code').textContent = 'x'.repeat(4000); });
  await noPageOverflow(page);
  const inner = await page.evaluate(() => {
    const block = document.querySelector('.exercise-code');
    return { scrollWidth: block.scrollWidth, clientWidth: block.clientWidth };
  });
  expect(inner.scrollWidth).toBeGreaterThan(inner.clientWidth);

  // Narrow layout keeps the same guarantee.
  await page.setViewportSize({ width: 390, height: 844 });
  await noPageOverflow(page);
  await clickAction(page, 'Coach');
  await noPageOverflow(page);
});

test('UX-05 output prediction keeps two columns above the container threshold and says Check answer', async ({ page, workspace }) => {
  await begin(page, workspace);
  await expect(page.getByRole('button', { name: 'Check answer', exact: true })).toBeVisible();
  // Three tracks: source, divider, answer. The panes keep the two-column shape.
  expect(await page.locator('.exercise-source').evaluate(node => getComputedStyle(node.parentElement).gridTemplateColumns.split(/\s+/).length)).toBe(3);
  const sideBySide = await page.evaluate(() => {
    const source = document.querySelector('.exercise-source').getBoundingClientRect();
    const answer = document.querySelector('.answer-field').getBoundingClientRect();
    return { sameRow: Math.abs(source.top - answer.top) < 40, sourceRight: source.right <= answer.left + 1, sourceWidth: source.width, answerWidth: answer.width };
  });
  expect(sideBySide.sameRow && sideBySide.sourceRight).toBeTruthy();
  // Each column keeps at least the container-query minimum (>= 320px).
  expect(sideBySide.sourceWidth).toBeGreaterThanOrEqual(320);
  expect(sideBySide.answerWidth).toBeGreaterThanOrEqual(320);
});

test('the column divider resizes the panes, persists the ratio, and adjusts by keyboard', async ({ page, workspace }) => {
  await begin(page, workspace);
  const divider = page.locator('#column-divider');
  await expect(divider).toBeVisible();
  await expect(divider).toHaveAttribute('aria-valuenow', '50');

  // Drag the handle left; the source pane narrows and the answer pane widens.
  const box = await divider.boundingBox();
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
  await page.mouse.down();
  await page.mouse.move(box.x - 200, box.y + box.height / 2, { steps: 8 });
  await page.mouse.up();
  const narrowed = await page.evaluate(() => ({
    now: document.getElementById('column-divider').getAttribute('aria-valuenow'),
    sourceWidth: document.querySelector('.exercise-source').getBoundingClientRect().width,
    answerWidth: document.querySelector('.answer-field').getBoundingClientRect().width,
  }));
  expect(Number(narrowed.now)).toBeLessThan(50);
  expect(narrowed.sourceWidth).toBeLessThan(narrowed.answerWidth);

  // The chosen ratio survives a reload.
  await page.reload();
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
  await expect(divider).toHaveAttribute('aria-valuenow', narrowed.now);

  // Keyboard moves in steps and Home resets to fifty-fifty.
  await divider.focus();
  await page.keyboard.press('ArrowRight');
  await expect(divider).not.toHaveAttribute('aria-valuenow', narrowed.now);
  await page.keyboard.press('Home');
  await expect(divider).toHaveAttribute('aria-valuenow', '50');
});

test('the column divider hides when the columns stack', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.setViewportSize({ width: 390, height: 844 });
  await expect(page.locator('#column-divider')).toBeHidden();
});

test('UX-05 code keeps a large editor, stacks when the container narrows, and says Check answer', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D04');
  await page.goto(workspace.url);
  await expect(page.getByRole('button', { name: 'Check answer', exact: true })).toBeVisible();
  await expect(page.getByLabel('Your code', { exact: true })).toBeVisible();
  expect(await page.getByLabel('Your code', { exact: true }).evaluate(node => node.offsetHeight)).toBeGreaterThanOrEqual(280);

  await page.setViewportSize({ width: 680, height: 800 });
  await noPageOverflow(page);
  const stacked = await page.evaluate(() => {
    const source = document.querySelector('.exercise-source')?.getBoundingClientRect();
    const answer = document.querySelector('.answer-field').getBoundingClientRect();
    return { stacked: !source || source.bottom <= answer.top + 1, answerWidth: answer.width };
  });
  expect(stacked.stacked).toBeTruthy();
  expect(stacked.answerWidth).toBeGreaterThan(280);
});

test('UX-05 explanation uses one comfortable column and says Review answer', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D03');
  await page.goto(workspace.url);
  await expect(page.getByRole('button', { name: 'Review answer', exact: true })).toBeVisible();
  expect(await page.locator('.exercise-layout').evaluate(node => node.classList.contains('exercise-layout--explain'))).toBeTruthy();
  const layout = await page.evaluate(() => {
    const source = document.querySelector('.exercise-code')?.getBoundingClientRect();
    const answer = document.querySelector('.answer-field').getBoundingClientRect();
    return { stacked: !source || source.bottom <= answer.top + 1, answerWidth: answer.width, contentWidth: document.querySelector('.exercise-layout').clientWidth };
  });
  expect(layout.stacked).toBeTruthy();
  expect(layout.answerWidth).toBeLessThanOrEqual(72 * 12);
  expect(layout.answerWidth).toBeLessThan(layout.contentWidth);
});

test('UX-06 typing after a check keeps the editor element, and the coach preserves work', async ({ page, workspace }) => {
  await begin(page, workspace);
  const answer = page.getByLabel('Your answer', { exact: true });
  await answer.fill('3\n5\n7\ninside\n24\n7');
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Output does not match');
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();

  // Mark the live element, then type. A rebuild would drop the marker.
  await answer.evaluate((node) => { node.dataset.probe = 'kept'; node.setSelectionRange(4, 4); });
  await answer.press('End');
  await answer.type('X');
  expect(await answer.evaluate(node => node.dataset.probe)).toBe('kept');
  expect(await page.locator('#ring-answer').count()).toBe(1);
  // Stale verdict, in place, with the check action restored as primary.
  await expect(page.getByRole('main')).toContainText('Answer edited since last check - check again before saving');
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).not.toBeVisible();
  await expect(page.getByRole('button', { name: 'Check answer', exact: true })).toBeVisible();
  expect(await answer.inputValue()).toContain('X');

  // Opening and closing the coach keeps the answer, focus target, and timer.
  const before = await page.locator('#ring-timer-value').innerText();
  await clickAction(page, 'Coach');
  await openCoach(page);
  expect(await answer.inputValue()).toContain('X');
  await expect(page.locator('#ring-timer-value')).not.toBeEmpty();
  const scrollOpen = await page.evaluate(() => window.scrollY);
  await clickAction(page, 'Close coach');
  await expect(page.locator('#rail-root')).not.toBeVisible();
  expect(await page.evaluate(() => document.activeElement?.textContent)).toBe('Coach');
  expect(await answer.inputValue()).toContain('X');
  // The exercise stays where it was, up to the height the wider column leaves.
  const after = await page.evaluate(() => {
    const max = document.documentElement.scrollHeight - window.innerHeight;
    return { y: window.scrollY, max: Math.max(0, max) };
  });
  expect(after.y).toBe(Math.min(scrollOpen, after.max));
  expect(await page.locator('#ring-timer-value').innerText()).toMatch(/^\d\d:\d\d$/);
  expect(before).toMatch(/^\d\d:\d\d$/);

  // With the drawer the page does not reflow, so the offset is kept exactly.
  await page.setViewportSize({ width: 1000, height: 800 });
  await page.evaluate(() => window.scrollTo(0, 260));
  const drawerStart = await page.evaluate(() => window.scrollY);
  expect(drawerStart).toBeGreaterThan(200);
  // Opened without Playwright scrolling the header control into view, so the
  // assertion measures the app's own focus handling.
  await page.evaluate(() => document.querySelector('.topbar__coach [data-action="toggle-rail"]').click());
  await expect(page.getByRole('dialog', { name: 'Coach', exact: true })).toBeVisible();
  expect(await page.evaluate(() => window.scrollY)).toBe(drawerStart);
  await page.keyboard.press('Escape');
  await expect(page.getByRole('dialog', { name: 'Coach', exact: true })).not.toBeVisible();
  expect(await page.evaluate(() => window.scrollY)).toBe(drawerStart);
  expect(await answer.inputValue()).toContain('X');
});

test('UX-06 a running code check stays discoverable with the coach closed', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D04');
  await page.goto(workspace.url);
  await expect(page.locator('#rail-root')).not.toBeVisible();
  await page.getByLabel('Your code', { exact: true }).fill('class Solution { public: std::vector<int> twoSum(std::vector<int>&, int) { return {}; } };');
  await clickAction(page, 'Check answer');
  // The check is described beside the feedback, never as the coach answering.
  await expect(page.getByRole('main')).toContainText('Checking code…');
  await expect(page.getByRole('main')).toContainText('Checking your code against the test suite…');
  await expect(page.getByRole('button', { name: 'Cancel check', exact: true })).toBeVisible();
  expect(await page.locator('#coach-status').innerText()).not.toContain('Answering');
  await clickAction(page, 'Cancel check');
  await expect(page.getByRole('button', { name: 'Cancel check', exact: true })).not.toBeVisible();
  await expect(page.getByRole('button', { name: 'Check answer', exact: true })).toBeVisible();
});

test('UX-07 the narrow coach is a modal drawer with a trapped focus and inert page', async ({ page, workspace }) => {
  await page.setViewportSize({ width: 1000, height: 800 });
  await begin(page, workspace);
  const toggle = page.getByRole('button', { name: 'Coach', exact: true });
  await expect(toggle).toHaveAttribute('aria-expanded', 'false');
  await toggle.click();
  const dialog = page.getByRole('dialog', { name: 'Coach', exact: true });
  await expect(dialog).toBeVisible();
  await expect(toggle).toHaveAttribute('aria-expanded', 'true');
  await expect(dialog).toHaveAttribute('aria-modal', 'true');
  expect(await page.locator('#view-root').evaluate(node => node.inert)).toBeTruthy();
  expect(await page.locator('.main-nav').evaluate(node => node.inert)).toBeTruthy();
  await expect(page.locator('#coach-backdrop')).toBeVisible();

  // Focus starts in the drawer and Tab cycles through the drawer and the header toggle.
  expect(await page.evaluate(() => document.activeElement?.id)).toBe('rail-input');
  let sawToggle = false;
  for (let i = 0; i < 12; i += 1) {
    await page.keyboard.press('Tab');
    if (await page.evaluate(() => document.activeElement?.textContent?.trim() === 'Coach')) { sawToggle = true; break; }
  }
  expect(sawToggle).toBeTruthy();
  await page.keyboard.press('Tab');
  expect(await page.locator('#rail-root').evaluate(node => node.contains(document.activeElement))).toBeTruthy();

  // Escape closes, removes inert first, and restores focus to the toggle.
  await page.keyboard.press('Escape');
  await expect(dialog).not.toBeVisible();
  await expect(toggle).toHaveAttribute('aria-expanded', 'false');
  expect(await page.evaluate(() => document.activeElement?.textContent?.trim())).toBe('Coach');
  expect(await page.locator('#view-root').evaluate(node => node.inert)).toBeFalsy();
  await expect(page.locator('#coach-backdrop')).not.toBeVisible();

  // Backdrop click closes as well, and the trapped header toggle is a second
  // way to close that works from the keyboard while the drawer covers it.
  await toggle.click();
  await expect(dialog).toBeVisible();
  await page.locator('#coach-backdrop').click({ position: { x: 20, y: 20 } });
  await expect(dialog).not.toBeVisible();
  await toggle.click();
  await expect(dialog).toBeVisible();
  for (let i = 0; i < 12; i += 1) {
    await page.keyboard.press('Tab');
    if (await page.evaluate(() => document.activeElement?.textContent?.trim() === 'Coach')) break;
  }
  expect(await page.evaluate(() => document.activeElement?.textContent?.trim())).toBe('Coach');
  await page.keyboard.press('Enter');
  await expect(dialog).not.toBeVisible();
  await expect(toggle).toHaveAttribute('aria-expanded', 'false');

  // Resizing across the breakpoint keeps the draft and changes the behavior.
  await toggle.click();
  await page.getByLabel('Ask the coach', { exact: true }).fill('draft kept across resize');
  await page.setViewportSize({ width: 1280, height: 800 });
  const panel = page.getByRole('complementary', { name: 'Coach', exact: true });
  await expect(panel).toBeVisible();
  await expect(panel).not.toHaveAttribute('aria-modal', 'true');
  expect(await page.locator('#view-root').evaluate(node => node.inert)).toBeFalsy();
  await expect(page.getByLabel('Ask the coach', { exact: true })).toHaveValue('draft kept across resize');
  await expect(toggle).toHaveAttribute('aria-expanded', 'true');
});

test('UX-08 the inline reveal confirmation changes neither answer nor assistance', async ({ page, workspace }) => {
  let helpRequests = 0;
  page.on('request', request => { if (request.url().endsWith('/api/ring/help')) helpRequests += 1; });
  await begin(page, workspace);
  const answer = page.getByLabel('Your answer', { exact: true });
  await answer.fill('my own attempt first');
  await openCoach(page);
  await clickAction(page, 'Show answer');
  await expect(await coachPanel(page)).toContainText('Showing the answer will record this attempt as assisted.');
  await page.waitForTimeout(300);
  expect(helpRequests).toBe(0);

  // Keep working dispatches nothing and leaves assistance untouched.
  await clickAction(page, 'Keep working');
  await page.waitForTimeout(200);
  expect(helpRequests).toBe(0);
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempt.answerRevealed).toBe(false);
  expect(status.attempt.assisted).toBe(false);
  await expect(answer).toHaveValue('my own attempt first');

  // Escape dismisses without dispatching either.
  await clickAction(page, 'Show answer');
  await expect(page.getByRole('button', { name: 'Keep working', exact: true })).toBeVisible();
  await page.keyboard.press('Escape');
  await page.waitForTimeout(200);
  expect(helpRequests).toBe(0);
  expect(await answer.inputValue()).toBe('my own attempt first');

  // Confirming does follow the recorded policy.
  await clickAction(page, 'Coach');
  await openCoach(page);
  await revealAnswer(page);
  await expect.poll(() => helpRequests).toBe(1);
  await expect(await coachPanel(page)).toContainText('Expected output');
  const after = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(after.attempt.answerRevealed).toBe(true);
});

test('UX-09 a delayed check cannot attach its verdict to a newer answer', async ({ page, workspace }) => {
  let release;
  let held = false;
  const gate = new Promise(resolve => { release = resolve; });
  await page.route('**/api/ring/check', async route => {
    const response = await route.fetch();
    held = true;
    await gate;
    await route.fulfill({ response });
  });
  try {
    await begin(page, workspace);
    const answer = page.getByLabel('Your answer', { exact: true });
    await answer.fill('3\n5\n7\ninside\n34\n7');
    await clickAction(page, 'Check answer');
    await expect.poll(() => held).toBeTruthy();
    await answer.fill('typing during the check wins');
    release();
    await expect(page.getByRole('main')).toContainText('Answer edited since last check - check again before saving');
    await expect(answer).toHaveValue('typing during the check wins');
    await expect(page.getByRole('button', { name: 'Save result', exact: true })).not.toBeVisible();
    expect(await page.locator('.feedback').innerText()).not.toContain('Output matches');
  } finally { release(); }
});

test('UX-10 a failed save stays inline, Retry save keeps the work, and navigation stays put', async ({ page, workspace }) => {
  let failSaves = true;
  await page.route('**/api/ring/save', async route => {
    if (!failSaves) return route.continue();
    await route.fulfill({ status: 200, contentType: 'application/json', body: JSON.stringify({ ok: false, error: 'The disk is busy.' }) });
  });
  await begin(page, workspace);
  const answer = page.getByLabel('Your answer', { exact: true });
  await answer.fill('work that must survive a failed save');
  await expect(page.getByRole('main')).toContainText('Could not save your draft', { timeout: 5000 });
  const retry = page.getByRole('button', { name: 'Retry save', exact: true });
  await expect(retry).toBeVisible();

  // A later render must not reset the failed indicator to Draft saved.
  await openCoach(page);
  await clickAction(page, 'Get a hint');
  await expect(page.getByRole('main')).toContainText('Could not save your draft');
  await expect(retry).toBeVisible();
  expect(await answer.inputValue()).toBe('work that must survive a failed save');

  // Repeated presses on Check answer must not submit duplicates while a save fails.
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Could not save your draft');

  // Failed navigation keeps the exercise in place instead of leaving it.
  await expect(page.getByRole('button', { name: 'Save and leave', exact: true })).toBeVisible();
  await clickAction(page, 'Save and leave');
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
  await expect(page.getByRole('button', { name: 'Start practice', exact: true })).not.toBeVisible();
  expect(await answer.inputValue()).toBe('work that must survive a failed save');

  // Retry save preserves the work and then navigation works.
  failSaves = false;
  await clickAction(page, 'Retry save');
  await expect(page.getByRole('main')).toContainText('Draft saved', { timeout: 5000 });
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempt.answer).toBe('work that must survive a failed save');
  await clickAction(page, 'Save and leave');
  await expect(page.getByRole('button', { name: 'Resume practice', exact: true })).toBeVisible();
});

test('UX-11 the output comparison matches server grading for whitespace and token differences', async ({ page, workspace }) => {
  await begin(page, workspace);
  const answer = page.getByLabel('Your answer', { exact: true });

  // Accepted whitespace differences are not a mismatch.
  await answer.fill('  3\n\n5\n7\n\tinside\n34   \n7  \n');
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Output matches');
  await expect(page.locator('.token-diff')).toHaveCount(0);
  await clickAction(page, 'Save and leave');
  await clickAction(page, 'Resume practice');

  // A meaning difference names the first differing token.
  await answer.fill('3\n5\n7\ninside\n24\n7');
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('First difference at token 4: expected "34", got "24"');
  await expect(page.getByRole('main')).toContainText('Your output');
  await expect(page.getByRole('main')).toContainText('Expected output');
  expect(await page.locator('.token-diff mark').count()).toBeGreaterThanOrEqual(2);
  // Raw multiline output is preserved for inspection.
  const actual = await page.locator('.output-region--actual .output-block').innerText();
  expect(actual.split('\n')).toHaveLength(6);
  const expected = await page.locator('.output-region--expected .output-block').innerText();
  expect(expected.split('\n')).toHaveLength(6);

  // An early stop is described in words, not as an empty quoted string.
  await answer.fill('3\n5');
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('First difference at token 2: expected "7", got no token');
});

test('UX-12 compilation and wrong-output feedback lead with the case reason and list every case', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D04');
  await page.goto(workspace.url);
  const code = page.getByLabel('Your code', { exact: true });
  // Wait for the draft write to settle so no layout shift races the click.
  const settled = async () => { await expect(page.locator('#draft-status')).toContainText('Draft saved', { timeout: 10000 }); };
  const check = async () => { await clickAction(page, 'Check answer'); };

  // Compilation failure: the first diagnostic line sits near the heading.
  await code.fill('class Solution { public: std::vector<int> twoSum(');
  await settled();
  await check();
  await expect(page.getByRole('main')).toContainText('Compilation failed', JUDGE_TRIP);
  await page.getByText('Compiler and test output', { exact: true }).click();
  await expect(page.locator('.entry-block').first()).toContainText('error:', JUDGE_TRIP);
  const compileView = await page.locator('#ring-feedback').innerText();
  // Never the raw report as the primary view.
  expect(compileView).not.toContain('{"compiled"');
  expect(compileView).not.toContain('failureKind');

  // Wrong output: the structured first mismatch plus the per-case list.
  const wrong = fs.readFileSync(path.join(repo, 'judge/problems/two-sum/solutions/wrong.cpp'), 'utf8');
  await code.fill(wrong);
  await settled();
  await check();
  await expect(page.getByRole('main')).toContainText('Test case 001 failed', JUDGE_TRIP);
  await expect(page.getByRole('main')).toContainText('Line 1: expected "0 1", got "0 2"');
  expect(await page.locator('.case-list').count()).toBeGreaterThanOrEqual(1);
  const caseText = await page.locator('#ring-feedback').innerText();
  for (const name of ['001', '002', '003']) expect(caseText).toContain(name);
  expect(caseText).toContain('mismatch');
});

test('UX-12 infrastructure failure offers Retry check and refuses a recorded result', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D04');
  await page.goto(workspace.url);
  const code = page.getByLabel('Your code', { exact: true });
  await code.fill('class Solution { public: std::vector<int> twoSum(std::vector<int>&, int) { return {0, 1}; } };');
  await expect(page.locator('#draft-status')).toContainText('Draft saved', { timeout: 10000 });

  const infra = { kind: 'error', summary: 'Could not run this check. Try again.', details: 'The judge could not start on this machine.', verified: false, outcome: 'fail', failureKind: 'infra' };
  await page.route('**/api/ring/check', async route => {
    await route.fulfill({ status: 200, contentType: 'application/json', body: JSON.stringify({ ok: true, feedback: infra }) });
  }, { times: 1 });
  let checks = 0;
  page.on('request', request => { if (request.url().endsWith('/api/ring/check')) checks += 1; });
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Could not run this check');
  await expect(page.getByRole('main')).toContainText('The judge could not run your code');
  await expect(page.getByRole('button', { name: 'Retry check', exact: true })).toBeVisible();
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).not.toBeVisible();
  await expect(page.getByRole('button', { name: 'Save and leave', exact: true })).toBeEnabled();
  expect(checks).toBe(1);

  // Retry check re-arms the check against the real judge.
  await clickAction(page, 'Retry check');
  await expect.poll(() => checks, JUDGE_TRIP).toBeGreaterThanOrEqual(2);
  await expect(page.getByRole('main')).toContainText('Some test cases need another look', JUDGE_TRIP);
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();
});

test('UX-12 a passing code check states the supplied case count and the sanitizers', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D04');
  await page.goto(workspace.url);
  const correct = fs.readFileSync(path.join(repo, 'judge/problems/two-sum/solutions/correct.cpp'), 'utf8');
  await page.getByLabel('Your code', { exact: true }).fill(correct);
  await expect(page.locator('#draft-status')).toContainText('Draft saved', { timeout: 10000 });
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Passed the supplied tests', JUDGE_TRIP);
  await expect(page.getByRole('main')).toContainText('Passed all 3 supplied test cases with AddressSanitizer and UndefinedBehaviorSanitizer.');
  await expect(page.getByRole('main')).toContainText('All 3 test cases passed.');
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();
});

test('UX-12 the remaining failure kinds are distinguishable from the report fields', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D04');
  await page.goto(workspace.url);
  const code = page.getByLabel('Your code', { exact: true });
  const base = 'class Solution { public: std::vector<int> twoSum(std::vector<int>&, int) { return {0, 1}; } };';
  await code.fill(base);
  let step = 0;

  const synthetic = async (feedback) => {
    step += 1;
    // Each synthetic report belongs to the answer it is checked against, so the
    // editor is nudged first (a check verdict is otherwise the primary action).
    await code.fill(`${base}\n// step ${step}`);
    await page.route('**/api/ring/check', async route => {
      await route.fulfill({ status: 200, contentType: 'application/json', body: JSON.stringify({ ok: true, feedback }) });
    }, { times: 1 });
    await clickAction(page, 'Check answer');
  };

  // A mismatch where the expected output ended before that line.
  await synthetic({
    kind: 'incorrect', summary: 'Some test cases need another look.', details: '', verified: true, outcome: 'fail',
    failureKind: 'wrong-output', failedTest: '004', passedCount: 2, totalCount: 4,
    mismatch: { line: 3, expectedLine: '', actualLine: '9 9', expectedPresent: false, actualPresent: true, note: '' },
    results: [{ test: '004', status: 'fail', reason: 'mismatch', ms: 2 }],
  });
  await expect(page.getByRole('main')).toContainText('Test case 004 failed');
  await expect(page.getByRole('main')).toContainText('Line 3: the expected output ended before that line, got "9 9"');

  // A mismatch where the submitted program printed too few lines.
  await synthetic({
    kind: 'incorrect', summary: 'Some test cases need another look.', details: '', verified: true, outcome: 'fail',
    failureKind: 'wrong-output', failedTest: '005', passedCount: 2, totalCount: 4,
    mismatch: { line: 4, expectedLine: '1 2', actualLine: '', expectedPresent: true, actualPresent: false, note: '' },
    results: [{ test: '005', status: 'fail', reason: 'mismatch', ms: 3 }],
  });
  await expect(page.getByRole('main')).toContainText('Line 4: expected "1 2", your program printed too few lines');

  // Runtime failure with the exit code, and never presented as a wrong answer.
  await synthetic({
    kind: 'incorrect', summary: 'Some test cases need another look.', details: '', verified: true, outcome: 'fail',
    failureKind: 'runtime', failedTest: '001', passedCount: 0, totalCount: 3, exitCode: 2,
    results: [{ test: '001', status: 'fail', reason: 'runtime', ms: 5 }],
  });
  await expect(page.getByRole('main')).toContainText('Test case 001 failed while running');
  await expect(page.getByRole('main')).toContainText('exit code 2');

  // Timeout with the configured limit.
  await synthetic({
    kind: 'incorrect', summary: 'Some test cases need another look.', details: '', verified: true, outcome: 'fail',
    failureKind: 'timeout', failedTest: '002', passedCount: 0, totalCount: 3, timeoutMs: 5000,
    results: [{ test: '002', status: 'timeout', reason: 'timeout', ms: 5000 }],
  });
  await expect(page.getByRole('main')).toContainText('Test case 002 timed out');
  await expect(page.getByRole('main')).toContainText('5000 ms');

  // Sanitizer report with the captured summary and full stderr in the disclosure.
  await synthetic({
    kind: 'incorrect', summary: 'Some test cases need another look.', verified: true, outcome: 'fail', failureKind: 'sanitizer', failedTest: '003', passedCount: 0, totalCount: 3,
    diagnostics: '==1==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x1\nmore detail',
    results: [{ test: '003', status: 'fail', reason: 'sanitizer', ms: 9 }],
  });
  await expect(page.getByRole('main')).toContainText('Sanitizer error on test case 003');
  await expect(page.getByRole('main')).toContainText('AddressSanitizer: heap-buffer-overflow');

  // Output limit stays a failed case, not an infrastructure error.
  await synthetic({
    kind: 'incorrect', summary: 'Some test cases need another look.', verified: true, outcome: 'fail', failureKind: 'output-limit', failedTest: '001', passedCount: 0, totalCount: 3,
    results: [{ test: '001', status: 'fail', reason: 'output-limit', ms: 12 }],
  });
  await expect(page.getByRole('main')).toContainText('printed more output than the checker captures');
  await expect(page.getByRole('button', { name: 'Retry check', exact: true })).not.toBeVisible();
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();
});

test('UX-10 navigation during an open attempt saves and pauses before replacing the view', async ({ page, workspace }) => {
  await begin(page, workspace);
  const answer = page.getByLabel('Your answer', { exact: true });
  await answer.fill('work that must survive navigation');
  await expect(page.locator('#draft-status')).toContainText('Draft saved', { timeout: 10000 });
  await clickAction(page, 'Roadmap');
  await expect(page.getByRole('heading', { name: 'Roadmap', exact: true })).toBeVisible();
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempt.answer).toBe('work that must survive navigation');
  expect(status.attempt.paused).toBe(true);
  await clickAction(page, 'Today');
  await expect(page.getByRole('button', { name: 'Resume practice', exact: true })).toBeVisible();
  await clickAction(page, 'Resume practice');
  await expect(page.getByLabel('Your answer', { exact: true })).toHaveValue('work that must survive navigation');
});

test('UX-13 self-review needs an explicit choice and is never machine verified', async ({ page, workspace }) => {
  await startBankRow(page, workspace, 'D03');
  await page.goto(workspace.url);
  await expect(page.getByRole('button', { name: 'Review answer', exact: true })).toBeVisible();
  await page.getByLabel('Your answer', { exact: true }).fill('Buffer bytes until the delimiter, then read the declared length and resume on EAGAIN.');
  await clickAction(page, 'Review answer');
  await expect(page.getByRole('main')).toContainText('Self-review');
  await expect(page.getByRole('main')).toContainText('A positive recv can contain a partial header');

  const outcome = page.getByLabel('How did it go?');
  await expect(outcome).toHaveValue('');
  await clickAction(page, 'Save result');
  await expect(page.locator('.toast')).toContainText('Choose how the self-review went');
  expect(await savedSessionFiles(workspace)).toHaveLength(0);

  await outcome.selectOption('partial');
  await clickAction(page, 'Save result');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Partly completed');
  await expect(page.getByRole('main')).toContainText('Recorded from your self-review');
  await expect(page.getByRole('main')).not.toContainText('Checked against the exercise output');
  const files = await savedSessionFiles(workspace);
  expect(files).toHaveLength(1);
  const record = JSON.parse(fs.readFileSync(path.join(workspace.root, 'Review sessions', files[0]), 'utf8'));
  expect(record.questions[0].result).toBe('partial');
});

test('UX-14 confirmation shows the four grounded facts and Try another variant starts fresh', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.getByLabel('Your answer', { exact: true }).fill(first.expectedOutput);
  await clickAction(page, 'Check answer');
  await clickAction(page, 'Save result');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
  const main = page.getByRole('main');
  await expect(main).toContainText('Completed');
  await expect(main).toContainText('Checked against the exercise output or test cases');
  await expect(main).toContainText('No help used');
  await expect(main).toContainText('Next review');
  expect(await main.innerText()).not.toMatch(/\d{4}-\d{2}-\d{2}/);
  expect(await page.locator('.button--primary').count()).toBe(1);
  await expect(page.getByRole('button', { name: 'Next exercise', exact: true })).toBeVisible();
  expect(await savedSessionFiles(workspace)).toHaveLength(1);

  // No automatic start: the completed attempt stays closed until an explicit click.
  await expect(page.getByLabel('#ring-answer')).toHaveCount(0);
  await clickAction(page, 'Try another variant');
  await expect(page.getByRole('heading', { name: second.title, exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Variant 2 of 5');
  await expect(page.getByLabel('Your answer', { exact: true })).toHaveValue('');
  expect(await savedSessionFiles(workspace)).toHaveLength(1);
  await expect(page.getByRole('main')).not.toContainText('Practice saved');
  await noPageOverflow(page);
});

test('UX-14 assistance is reported independently of the outcome', async ({ page, workspace }) => {
  await begin(page, workspace);
  await openCoach(page);
  await clickAction(page, 'Get a hint');
  await expect(page.locator('.rail__entry-body').last()).toContainText('RAII', { timeout: 20000 });
  await page.getByLabel('Your answer', { exact: true }).fill(first.expectedOutput);
  await clickAction(page, 'Check answer');
  await clickAction(page, 'Save result');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Completed');
  await expect(page.getByRole('main')).toContainText('Hints used (1)');
  await expect(page.getByRole('main')).not.toContainText('No help used');
  expect(reviewLog(workspace)).toContain('Attempt: guided');
});

test('UX-14 a revealed answer never reads as independent', async ({ page, workspace }) => {
  await begin(page, workspace);
  await openCoach(page);
  await revealAnswer(page);
  await expect(await coachPanel(page)).toContainText('Expected output');
  await page.getByLabel('Your answer', { exact: true }).fill(first.expectedOutput);
  await clickAction(page, 'Check answer');
  await clickAction(page, 'Save result');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Answer revealed');
  await expect(page.getByRole('main')).not.toContainText('No help used');
});

test('UX-15 History leads with stored titles, maps bank outcomes apart, and never invents evidence', async ({ page, workspace }) => {
  // A bank attempt, whose review-log entry links back to the session.
  await begin(page, workspace);
  await page.getByLabel('Your answer', { exact: true }).fill(first.expectedOutput);
  await clickAction(page, 'Check answer');
  await clickAction(page, 'Save result');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();

  // A legacy Custom review session saved through the older endpoint.
  const generated = await (await page.request.post(`${workspace.url}/api/generate-test`, {
    data: { modeType: 'preset', presetName: 'Light Review', selectedCategories: ['Arrays & Hashing'] },
  })).json();
  expect(generated.ok).toBeTruthy();
  const saved = await (await page.request.post(`${workspace.url}/api/save-session`, {
    data: { elapsedSeconds: 4, results: generated.questions.map(q => ({ slug: q.slug, result: 'solved clean' })) },
  })).json();
  expect(saved.ok).toBeTruthy();
  await page.reload();

  await clickAction(page, 'History');
  await expect(page.getByRole('heading', { name: 'History', exact: true })).toBeVisible();
  expect(await page.title()).toBe('History · dojo');
  const items = page.locator('.session-list__item');
  await expect(items).toHaveCount(2);
  const titles = await items.allInnerTexts();
  expect(titles.join(' ')).not.toContain('session1-');
  expect(titles.join(' ')).not.toContain('.json');

  // The bank attempt leads with its stored title and its own outcome label.
  const bankItem = page.locator('.session-list__item', { hasText: first.title });
  await bankItem.click();
  const main = page.getByRole('main');
  await expect(main).toContainText('Completed independently');
  await expect(main).toContainText('Retained evidence excerpt');
  await expect(main).toContainText('answer: 3 5 7 inside 34 7');
  await expect(main).toContainText('Recorded assistance: none');
});

test('UX-15 legacy sessions keep legacy labels and report missing evidence honestly', async ({ page, workspace }) => {
  const generated = await (await page.request.post(`${workspace.url}/api/generate-test`, {
    data: { modeType: 'preset', presetName: 'Light Review', selectedCategories: ['Arrays & Hashing'] },
  })).json();
  await page.request.post(`${workspace.url}/api/save-session`, {
    data: { elapsedSeconds: 4, results: generated.questions.map(q => ({ slug: q.slug, result: 'solved clean' })) },
  });
  await page.goto(workspace.url);
  await clickAction(page, 'History');
  const main = page.getByRole('main');
  await expect(main).toContainText('Solved clean');
  await expect(main).not.toContainText('Completed independently');
  await expect(main).toContainText('Detailed answer and review evidence was not retained with this session record.');
  await expect(main).not.toContainText('Retained evidence excerpt');
  await expect(main).not.toContainText('answer:');
  // Identifiers stay inside Technical details rather than the list.
  await expect(page.locator('.session-list')).not.toContainText('.json');
  await page.locator('.technical-details summary').click();
  await expect(main).toContainText('session1-');
});

test('UX-16 Roadmap shows the path, its gates, and recovers from a read failure', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await clickAction(page, 'Roadmap');
  const main = page.getByRole('main');
  await expect(page.getByRole('heading', { name: 'Roadmap', exact: true })).toBeVisible();
  await expect(main).toContainText('Starting point');
  await expect(main).toContainText('Anchors: D01-D05');
  await expect(main).toContainText('One honest baseline across C++, Linux, DSA, debugging, and project defense');
  await expect(main).toContainText("Stage 0's gate is not evaluated until C01.1 has a passing entry.");
  await expect(main).toContainText('Readiness needs review. Compare your recorded work with the requirements above.');
  // Every stage is a node on one path; only the current one is expanded.
  await expect(page.locator('.stage-node')).toHaveCount(10);
  await expect(page.locator('.stage-node--current')).toHaveCount(1);
  await expect(page.locator('.stage-node--current')).toContainText('Current stage');
  await expect(page.locator('.stage-node--current .anchor-row')).toHaveCount(5);
  await expect(main).toContainText('Stages are route order, not permission');
  const text = await main.innerText();
  expect(text).toContain('solid');
  expect(text).toContain('independent review');
  expect(text).not.toMatch(/streak/i);
  expect(text).not.toMatch(/on track|mastered|\d+\s*%/i);
  await expect(main).toContainText('Up next');
  await expect(main).toContainText('Later');
  await expect(main).not.toContainText('Locked');
  await expect(main).toContainText('Optional');
  await expect(main).toContainText('Deferred');
  await expect(main).not.toContainText('Completed');

  // A roadmap file that cannot be read offers a recoverable error instead.
  await page.route('**/api/bootstrap', async route => {
    const response = await route.fetch();
    const body = await response.json();
    body.roadmapMeta = { ok: false, error: 'practice/roadmap.md could not be read' };
    delete body.roadmap;
    await route.fulfill({ response, json: body });
  });
  await page.reload();
  await clickAction(page, 'Roadmap');
  await expect(page.getByRole('main')).toContainText('Could not load the roadmap');
  await expect(page.getByRole('button', { name: 'Try again', exact: true })).toBeVisible();
});

test('UX-18 Cmd/Ctrl+Enter checks only, ignores IME and repeats, and cannot double-submit', async ({ page, workspace }) => {
  let checks = 0;
  page.on('request', request => { if (request.url().endsWith('/api/ring/check')) checks += 1; });
  await page.goto(workspace.url);
  let reached = false;
  for (let i = 0; i < 20; i += 1) {
    await page.keyboard.press('Tab');
    if (await page.getByRole('button', { name: 'Start practice', exact: true }).evaluate(el => el === document.activeElement)) { reached = true; break; }
  }
  expect(reached).toBeTruthy();
  await page.keyboard.press('Enter');
  const answer = page.getByLabel('Your answer', { exact: true });
  await expect(answer).toBeVisible();
  await answer.focus();
  await page.keyboard.insertText(first.expectedOutput);

  // IME composition and held-key repeats must not start a check.
  await page.evaluate(() => {
    const node = document.getElementById('ring-answer');
    const composing = new KeyboardEvent('keydown', { key: 'Enter', metaKey: true, bubbles: true, cancelable: true });
    Object.defineProperty(composing, 'isComposing', { value: true });
    node.dispatchEvent(composing);
    node.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', metaKey: true, bubbles: true, cancelable: true, repeat: true }));
    node.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', ctrlKey: true, bubbles: true, cancelable: true, repeat: true }));
  });
  await page.waitForTimeout(400);
  expect(checks).toBe(0);

  // Cmd+Enter runs the check step only: never a result.
  await answer.focus();
  await page.keyboard.press('Meta+Enter');
  await expect(page.getByRole('main')).toContainText('Output matches');
  expect(checks).toBe(1);
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).toBeVisible();
  expect(await savedSessionFiles(workspace)).toHaveLength(0);

  // A second press cannot close or record the attempt.
  await answer.focus();
  await page.keyboard.press('Control+Enter');
  await expect.poll(() => checks).toBe(2);
  await page.waitForTimeout(400);
  await expect(page.getByRole('main')).not.toContainText('Practice saved');
  expect(await savedSessionFiles(workspace)).toHaveLength(0);

  // Finishing stays an explicit second action, reachable by keyboard.
  await clickAction(page, 'Save result');
  await expect(page.getByRole('heading', { name: 'Practice saved', exact: true })).toBeVisible();
  expect(await savedSessionFiles(workspace)).toHaveLength(1);
});

test('UX-18 rapid Cmd+Enter presses cannot double-submit a check', async ({ page, workspace }) => {
  let checks = 0;
  let release;
  const gate = new Promise(resolve => { release = resolve; });
  await page.route('**/api/ring/check', async route => {
    checks += 1;
    const response = await route.fetch();
    await gate;
    await route.fulfill({ response });
  });
  try {
    await begin(page, workspace);
    const answer = page.getByLabel('Your answer', { exact: true });
    await answer.fill(first.expectedOutput);
    await answer.focus();
    await page.keyboard.press('Meta+Enter');
    await page.keyboard.press('Meta+Enter');
    await page.keyboard.press('Control+Enter');
    await page.waitForTimeout(700);
    expect(checks).toBe(1);
    release();
    await expect(page.getByRole('main')).toContainText('Output matches');
    expect(checks).toBe(1);
  } finally { release(); }
});

test('UX-19 narrow widths, 200% zoom, and reduced motion hold up', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  for (const width of [390, 320]) {
    await page.setViewportSize({ width, height: 844 });
    await noPageOverflow(page);
    await expect(page.getByRole('button', { name: 'History', exact: true })).toBeVisible();
    const start = page.getByRole('button', { name: 'Start practice', exact: true });
    await expect(start).toBeVisible();
    const colors = await start.evaluate(node => ({ color: getComputedStyle(node).color, background: getComputedStyle(node).backgroundColor }));
    expect(contrastRatio(colors.color, colors.background)).toBeGreaterThanOrEqual(4.5);
    // Touch and pointer targets stay at least 44px tall.
    expect((await start.boundingBox()).height).toBeGreaterThanOrEqual(44);
    expect((await page.getByRole('button', { name: 'Today', exact: true }).boundingBox()).height).toBeGreaterThanOrEqual(44);
  }

  // Body copy on the primary surface meets 4.5:1.
  const copyColor = await page.locator('.today-summary').evaluate(node => getComputedStyle(node).color);
  const surface = await page.locator('.today-card').evaluate(node => getComputedStyle(node).backgroundColor);
  expect(contrastRatio(copyColor, surface)).toBeGreaterThanOrEqual(4.5);

  // Editable-field boundaries reach 3:1 in normal, hover, and focus states.
  await clickAction(page, 'Start practice');
  const answer = page.getByLabel('Your answer', { exact: true });
  await expect(answer).toBeVisible();
  const borderContrast = async () => {
    const colors = await answer.evaluate(node => {
      const style = getComputedStyle(node);
      return { border: style.borderTopColor, surface: style.backgroundColor };
    });
    return contrastRatio(colors.border, colors.surface);
  };
  expect(await borderContrast()).toBeGreaterThanOrEqual(3);
  await answer.hover();
  expect(await borderContrast()).toBeGreaterThanOrEqual(3);
  await answer.focus();
  expect(await borderContrast()).toBeGreaterThanOrEqual(3);

  // 200% zoom on a 1280px window is a 640px CSS viewport: reflow without overflow.
  await page.setViewportSize({ width: 640, height: 800 });
  await noPageOverflow(page);
  await expect(page.getByRole('button', { name: 'Coach', exact: true })).toBeVisible();
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
  await clickAction(page, 'Coach');
  await noPageOverflow(page);

  // Typography: code at 16px/1.6 (raised from 14.5px/1.55 in the October 2026
  // legibility pass), timers in tabular numerals, and no all-caps eyebrow labels.
  const code = await page.locator('.exercise-code').evaluate(node => {
    const style = getComputedStyle(node);
    return { size: parseFloat(style.fontSize), lineHeight: parseFloat(style.lineHeight) / parseFloat(style.fontSize) };
  });
  expect(code.size).toBe(16);
  expect(code.lineHeight).toBeCloseTo(1.6, 1);
  const timerStyle = await page.locator('#ring-timer-value').evaluate(node => getComputedStyle(node).fontVariantNumeric);
  expect(timerStyle).toContain('tabular-nums');
  const upper = await page.evaluate(() => Array.from(document.querySelectorAll('main *')).filter((node) => getComputedStyle(node).textTransform === 'uppercase').length);
  expect(upper).toBe(0);

  // Autosave states update in place without motion; only running work pulses.
  await page.getByLabel('Your answer', { exact: true }).fill('typing should never pulse');
  const saveMotion = await page.locator('#draft-status').evaluate(node => ({ animation: getComputedStyle(node).animationName, transform: getComputedStyle(node).transform }));
  expect(saveMotion.animation).toBe('none');
  expect(saveMotion.transform).toBe('none');

  // Reduced motion removes animations and transforms, not just transitions.
  const motion = await page.evaluate(() => {
    const button = document.querySelector('.button');
    const drawer = document.getElementById('rail-root');
    const buttonStyle = getComputedStyle(button);
    const drawerStyle = getComputedStyle(drawer);
    return {
      animations: [buttonStyle.animationName, drawerStyle.animationName],
      transitions: [buttonStyle.transitionDuration, drawerStyle.transitionDuration],
      transforms: [buttonStyle.transform, drawerStyle.transform, buttonStyle.translate],
    };
  });
  for (const duration of motion.transitions) expect(duration).toMatch(/^(0s)(,\s*0s)*$/);
  for (const animation of motion.animations) expect(animation).toBe('none');
  for (const transform of motion.transforms) expect(['none', '0px']).toContain(transform);
});

test('UX-22 Reset to starter replaces only the answer, clears the verdict, and survives autosave', async ({ page, workspace }) => {
  const starter = debugExercise.starter;
  await startBankRow(page, workspace, 'D02');
  await page.goto(workspace.url);
  const answer = page.getByLabel('Your code', { exact: true });
  await expect(answer).toHaveValue(starter);
  await expect(page.getByRole('button', { name: 'Reset to starter', exact: true })).not.toBeVisible();
  await answer.fill('// my own attempt\nint main() { return 0; }');
  await page.getByText('Add a note', { exact: true }).click();
  await page.getByLabel('What to remember', { exact: true }).fill('keep this note');
  await expect(page.getByRole('button', { name: 'Reset to starter', exact: true })).toBeVisible();
  await expect(page.locator('#draft-status')).toContainText('Draft saved', { timeout: 10000 });

  // The inline confirmation dispatches nothing until Restore is chosen.
  await clickAction(page, 'Reset to starter');
  await expect(page.getByRole('main')).toContainText('Restore starter template?');
  await clickAction(page, 'Keep my edits');
  await expect(page.getByRole('main')).not.toContainText('Restore starter template?');
  expect(await answer.inputValue()).toBe('// my own attempt\nint main() { return 0; }');

  // Start a check, then reset while it runs: that verdict cannot apply.
  await clickAction(page, 'Check answer');
  await expect(page.getByRole('main')).toContainText('Checking code…');
  await clickAction(page, 'Reset to starter');
  await clickAction(page, 'Restore');
  await expect(answer).toHaveValue(starter);
  // Notes and timer are untouched by the reset.
  await expect(page.getByLabel('What to remember', { exact: true })).toHaveValue('keep this note');
  await expect(page.locator('#ring-timer-value')).toHaveText(/^\d\d:\d\d$/);
  await expect(page.getByRole('main')).toContainText('Answer edited since last check - check again before saving', JUDGE_TRIP);
  await expect(page.getByRole('button', { name: 'Save result', exact: true })).not.toBeVisible();

  // A queued autosave cannot resurrect the discarded text.
  await page.waitForTimeout(1600);
  await expect(answer).toHaveValue(starter);
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempt.answer).toBe(starter);

  // Undo reset restores the discarded text until the next edit.
  await clickAction(page, 'Undo reset');
  await expect(answer).toHaveValue('// my own attempt\nint main() { return 0; }');
  await expect(page.getByRole('button', { name: 'Undo reset', exact: true })).not.toBeVisible();
  await answer.fill('// newest edit');
  await expect(page.getByRole('button', { name: 'Undo reset', exact: true })).not.toBeVisible();
});

test('exactly one visible "Answering" exists, panel open or closed', async ({ page, workspace }) => {
  await begin(page, workspace);
  const question = await openCoach(page);
  const cancel = page.getByRole('button', { name: 'Cancel response', exact: true });
  // innerText skips display:none content, which is exactly the user's view.
  const visibleCopies = () => page.evaluate(() => (document.body.innerText.match(/answering/gi) || []).length);

  // Hold the job "running" so this test measures copies, not the stub's 4 s clock.
  let hold = true;
  await page.route('**/api/assistant/job', async route => {
    const response = await route.fetch();
    const body = await response.json().catch(() => null);
    if (hold && body?.jobId && body.jobId === jobId) {
      await route.fulfill({ json: { ok: true, jobId: body.jobId, purpose: 'coach', state: 'running' } });
      return;
    }
    await route.fulfill({ response });
  });
  let jobId = '';

  try {
    await question.fill('__slow__ What does a reference bind to?');
    await page.getByRole('button', { name: 'Ask', exact: true }).click();
    await expect(cancel).toBeVisible();
    jobId = (await (await page.request.get(workspace.url + '/api/assistant/job')).json()).jobId;
    await expect(page.locator('#rail-transcript')).toContainText('Coach is answering');
    expect(await visibleCopies()).toBe(1);

    await page.getByRole('button', { name: 'Close coach', exact: true }).click();
    await expect(page.locator('#coach-status')).toContainText('Answering');
    expect(await visibleCopies()).toBe(1);

    await page.getByRole('button', { name: 'Coach', exact: true }).click();
    await expect(page.locator('#coach-status')).not.toContainText('Answering');
    await expect(page.locator('#rail-transcript')).toContainText('Coach is answering');
    expect(await visibleCopies()).toBe(1);
  } finally {
    hold = false;
  }

  await page.request.post(workspace.url + '/api/assistant/cancel', { data: { jobId } });
  await expect.poll(async () => visibleCopies()).toBe(0);
});

test('closing the coach leaves no fixed ghost with or without reduced motion', async ({ page, workspace }, testInfo) => {
  await page.setViewportSize({ width: 1000, height: 800 });
  for (const motion of ['reduce', 'no-preference']) {
    await page.emulateMedia({ reducedMotion: motion });
    await page.goto(workspace.url);
    await openCoach(page);
    await page.getByRole('button', { name: 'Close coach', exact: true }).click();
    await expect(page.locator('.rail--leaving')).toHaveCount(0);
    await page.waitForTimeout(400);
    expect(await page.locator('.rail--leaving').count()).toBe(0);
    await page.evaluate(() => window.scrollTo(0, 400));
    expect(await page.getByText('A little practice, done well.').count()).toBe(0);
    await page.screenshot({ path: testInfo.outputPath(`coach-closed-${motion}.png`) });
  }
});

test('checking an empty answer hints inline instead of flashing a toast', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.getByRole('button', { name: 'Check answer', exact: true }).click();
  const hint = page.locator('#answer-hint');
  await expect(hint).toBeVisible();
  await expect(hint).toHaveText('Write an answer before checking.');
  expect(await page.locator('.toast').count()).toBe(0);
  await page.getByLabel('Your answer', { exact: true }).fill('x');
  await expect(hint).toBeHidden();
});

test('exercise source is syntax highlighted and stays inert', async ({ page, workspace }, testInfo) => {
  await begin(page, workspace);
  const code = page.locator('.exercise-code');
  await expect(code).toContainText('#include');
  expect(await code.locator('.tok-pre').count()).toBeGreaterThanOrEqual(1);
  expect(await code.locator('.tok-kw').count()).toBeGreaterThanOrEqual(1);
  expect(await code.locator('.tok-type').count()).toBeGreaterThanOrEqual(4);
  expect(await code.locator('img, script').count()).toBe(0);
  await page.screenshot({ path: testInfo.outputPath('highlighted-source.png') });
});

// ---------------------------------------------------------------------------
// Workspace refinement 2: open practice, library, path, themes
// ---------------------------------------------------------------------------

test('skip link jumps past the navigation and the attempt title opens the workspace', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await expect(page.locator('.skip-link')).not.toBeInViewport();

  await page.keyboard.press('Tab');
  const skip = page.locator('.skip-link');
  await expect(skip).toBeFocused();
  const box = await skip.boundingBox();
  expect(box.y).toBeGreaterThanOrEqual(0);

  await page.keyboard.press('Enter');
  await expect(page.locator('#view-root')).toBeFocused();

  await page.getByRole('button', { name: 'Start practice', exact: true }).click();
  await page.getByLabel('Your answer', { exact: true }).fill('title click draft');
  await clickAction(page, 'Save and leave');
  await expect(page.getByRole('button', { name: 'Resume practice', exact: true })).toBeVisible();

  const title = await page.locator('.attempt-row__title').first().textContent();
  await page.getByRole('button', { name: `Open ${title}`, exact: true }).click();
  await expect(page.locator('.exercise-columns')).toBeVisible();
  await expect(page.locator('.attempt-row__title')).toHaveCount(0);
});

test('source pane shows a line-number gutter aligned with the code', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.waitForSelector('.exercise-code');

  const gutter = page.locator('.exercise-source__gutter');
  await expect(gutter).toBeVisible();
  const lines = await gutter.evaluate((node) => node.textContent.split('\n').length);
  const code = await page.locator('.exercise-code').evaluate((node) => node.textContent.split('\n').length);
  expect(lines).toBe(code);
  await expect(gutter).toHaveAttribute('aria-hidden', 'true');

  // The gutter is an element beside the code pane, so alignment is read from
  // the rendered rows, not the box tops.
  const metrics = await page.evaluate(() => {
    const first = document.querySelector('.exercise-source__gutter');
    const pane = document.querySelector('.exercise-code');
    const gutterStyle = getComputedStyle(first);
    const codeStyle = getComputedStyle(pane);
    const gutterRect = first.getBoundingClientRect();
    const codeRect = pane.getBoundingClientRect();
    return {
      fontMatches: gutterStyle.fontSize === codeStyle.fontSize
        && gutterStyle.lineHeight === codeStyle.lineHeight
        && gutterStyle.fontFamily === codeStyle.fontFamily,
      verticalOffset: Math.abs(gutterRect.top - codeRect.top)
        + Math.abs(gutterRect.height - codeRect.height),
    };
  });
  expect(metrics.fontMatches).toBe(true);
  expect(metrics.verticalOffset).toBeLessThanOrEqual(2);
});

test('workspace action row stays reachable above the fold on a tall answer', async ({ page, workspace }) => {
  await begin(page, workspace);
  await page.waitForSelector('.action-row');

  const row = page.locator('.exercise-layout .action-row');
  await expect(row).toHaveCSS('position', 'sticky');
  await page.getByLabel('Your answer', { exact: true }).fill('short answer');
  await page.locator('.exercise-code').scrollIntoViewIfNeeded();
  const box = await row.boundingBox();
  const viewport = page.viewportSize();
  expect(box.y).toBeLessThanOrEqual(viewport.height);
  expect(box.y + box.height).toBeGreaterThan(viewport.height - 200);
});

test('cards stay square while controls keep their radius', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.locator('.library-tab', { hasText: 'Timed review' }).click();
  await page.waitForSelector('.review-panel');

  const radii = await page.evaluate(() => {
    const radius = (selector) => {
      const el = document.querySelector(selector);
      return el ? getComputedStyle(el).borderTopLeftRadius : 'missing';
    };
    return {
      panel: radius('.review-panel'),
      innerCard: radius('.review-panel .card'),
      button: radius('.review-panel .button'),
      tab: radius('.library-tab'),
    };
  });
  expect(radii.panel).toBe('0px');
  expect(radii.innerCard).toBe('0px');
  expect(radii.button).toBe('6px');
  expect(radii.tab).toBe('6px');
});

test('OP-08 Today lists every open attempt, keeps one primary action, and never blocks the next exercise', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await clickAction(page, 'Start practice');
  await page.getByLabel('Your answer', { exact: true }).fill('first attempt draft');
  await clickAction(page, 'Save and leave');

  const started = await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D02', mode: 'practice' } })).json();
  expect(started.ok).toBe(true);
  await page.request.post(`${workspace.url}/api/ring/save`, { data: { attemptId: started.attempt.id, paused: true } });
  await page.reload();

  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(2);
  await expect(page.getByRole('main')).toContainText('In progress');
  // The focused attempt carries the single primary action on the screen.
  await expect(page.locator('.button--primary')).toHaveCount(1);
  await expect(page.locator('.attempt-row .button--primary')).toHaveCount(1);
  // Choosing another exercise is offered even while work is open.
  await expect(page.getByRole('button', { name: 'Start practice', exact: true })).toBeVisible();
  await expect(page.getByRole('button', { name: 'Browse the library', exact: true })).toBeVisible();

  // The inline discard confirmation states the cost before anything is removed.
  await page.locator('.attempt-row').first().getByRole('button', { name: /^Discard/ }).click();
  await expect(page.getByRole('main')).toContainText('Discard this attempt? No record is written.');
  await page.getByRole('button', { name: 'Keep it', exact: true }).click();
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempts).toHaveLength(2);

  // Confirming discards exactly one attempt and records nothing.
  const before = fs.readdirSync(path.join(workspace.root, 'Review sessions')).filter(name => /^session.*\.json$/.test(name)).length;
  await page.locator('.attempt-row').first().getByRole('button', { name: /^Discard/ }).click();
  await page.locator('.confirm-inline').getByRole('button', { name: 'Discard', exact: true }).click();
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  const after = fs.readdirSync(path.join(workspace.root, 'Review sessions')).filter(name => /^session.*\.json$/.test(name)).length;
  expect(after).toBe(before);
  expect(reviewLog(workspace)).not.toContain('attempt-id=');
});

test('OP-19 discarding an unrelated attempt keeps the running coach reply pending', async ({ page, workspace }) => {
  // Two paused attempts; the newest one is selected. A slow question asked from
  // Today belongs to that one, so discarding the other must not touch its poll.
  const older = (await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D01', mode: 'practice' } })).json()).attempt;
  await page.request.post(`${workspace.url}/api/ring/save`, { data: { attemptId: older.id, paused: true } });
  const newer = (await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D02', mode: 'practice' } })).json()).attempt;
  await page.request.post(`${workspace.url}/api/ring/save`, { data: { attemptId: newer.id, paused: true } });

  await page.goto(workspace.url);
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(2);
  const question = await openCoach(page);
  await question.fill('__slow__ What does a reference bind to?');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();
  await page.getByRole('button', { name: 'Close coach', exact: true }).click();
  await expect(page.locator('#coach-status')).toContainText('Answering');

  await page.locator(`.attempt-row[data-attempt-id="${older.id}"]`).getByRole('button', { name: /^Discard/ }).first().click();
  await page.locator('.confirm-inline').getByRole('button', { name: 'Discard', exact: true }).click();
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  // The unrelated job is neither cancelled nor detached: the marker survives
  // until the reply lands, and Ask comes back on its own.
  await expect(page.locator('#coach-status')).toContainText('Answering');
  await openCoach(page);
  await expect(page.getByRole('button', { name: 'Ask', exact: true })).toBeEnabled({ timeout: 10000 });
  await expect(page.locator('#rail-transcript')).toContainText('RAII ties cleanup', { timeout: 10000 });
});

test('OP-20 a refused discard leaves the running coach job and rail untouched', async ({ page, workspace }) => {
  const started = (await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D01', mode: 'practice' } })).json()).attempt;
  await page.request.post(`${workspace.url}/api/ring/save`, { data: { attemptId: started.id, paused: true } });

  await page.goto(workspace.url);
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  const question = await openCoach(page);
  await question.fill('__slow__ What does a reference bind to?');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();

  // A discard the server refuses changes nothing, so nothing in the page may be
  // abandoned for it.
  await page.route('**/api/ring/discard', route => route.fulfill({ json: { ok: false, error: 'there is no open attempt with that id' } }));
  await page.locator('.attempt-row').getByRole('button', { name: /^Discard/ }).first().click();
  await page.locator('.confirm-inline').getByRole('button', { name: 'Discard', exact: true }).click();
  await expect(page.locator('.toast')).toContainText('there is no open attempt with that id');
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  await expect(page.locator('#rail-transcript')).toContainText('Coach is answering');
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();

  // The poll survived the refusal: the reply still lands and Ask returns.
  await expect(page.locator('#rail-transcript')).toContainText('RAII ties cleanup', { timeout: 10000 });
  await expect(page.getByRole('button', { name: 'Ask', exact: true })).toBeEnabled();
});

test('OP-21 discarding the attempt that owns the reply clears the pending rail', async ({ page, workspace }) => {
  const started = (await (await page.request.post(`${workspace.url}/api/ring/start`, { data: { bankId: 'D01', mode: 'practice' } })).json()).attempt;
  await page.request.post(`${workspace.url}/api/ring/save`, { data: { attemptId: started.id, paused: true } });

  await page.goto(workspace.url);
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(1);
  const question = await openCoach(page);
  await question.fill('__slow__ What does a reference bind to?');
  await page.getByRole('button', { name: 'Ask', exact: true }).click();
  await expect(page.getByRole('button', { name: 'Cancel response', exact: true })).toBeVisible();
  await page.getByRole('button', { name: 'Close coach', exact: true }).click();
  await expect(page.locator('#coach-status')).toContainText('Answering');

  // The server cancels the job of a discarded attempt, so its reply can never
  // land. The page must leave the pending state instead of waiting forever.
  await page.locator('.attempt-row').getByRole('button', { name: /^Discard/ }).first().click();
  await page.locator('.confirm-inline').getByRole('button', { name: 'Discard', exact: true }).click();
  await expect(page.locator('#today-attempts .attempt-row')).toHaveCount(0);
  await expect(page.locator('#coach-status')).toBeHidden();
  await openCoach(page);
  await expect(page.getByRole('button', { name: 'Ask', exact: true })).toBeEnabled();

  // No late reply from the discarded attempt reaches the transcript.
  await expect.poll(async () => (await (await page.request.get(`${workspace.url}/api/assistant/job`)).json()).state, { timeout: 10000 }).not.toBe('running');
  await page.waitForTimeout(1200);
  await expect(page.locator('#rail-transcript')).not.toContainText('RAII ties cleanup');
  await expect(page.getByRole('button', { name: 'Ask', exact: true })).toBeEnabled();
});

test('OP-09 the library lists problems, banks, and lessons with honest counts', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  const main = page.getByRole('main');

  await expect(main).toContainText('150 problems');
  await expect(page.locator('#library-count')).toContainText('150 entries');
  await expect(page.locator('.library-item[data-library-kind="problem"]')).toHaveCount(150);
  await expect(main).toContainText('Two Sum');

  await page.fill('#library-search', 'two sum');
  await expect(page.locator('.library-item[data-library-kind="problem"]')).toHaveCount(1);
  await expect(page.locator('#library-count')).toContainText('1 entry');
  await page.fill('#library-search', 'zzz-no-such-problem');
  await expect(page.locator('#library-count')).toContainText('No matches');
  await expect(main).toContainText('No problems match this search.');
  await page.fill('#library-search', '');

  // Bank rows exceed the render cap, and the cap is stated.
  await page.getByRole('tab', { name: 'Banks' }).click();
  await expect(page.locator('#library-count')).toContainText('Showing the first 200');
  await page.selectOption('#library-status', 'deferred');
  await expect(page.locator('.library-item[data-library-kind="bank"]')).toHaveCount(30);
  await expect(main).toContainText('Opt-in practice. The default route does not select these.');
  await expect(page.locator('.status-chip--deferred').first()).toBeVisible();

  // Lessons carry their rungs and the matching bank status.
  await page.getByRole('tab', { name: 'Lessons' }).click();
  await expect(page.locator('.library-item[data-library-kind="lesson"]')).toHaveCount(12);
  await expect(main).toContainText('C01');
  await expect(main).toContainText('C01.1');

  // Any row can start practice directly from the library.
  await page.locator('.library-item[data-library-id="C01"]').getByRole('button', { name: 'Start C01' }).click();
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempt.bankId).toBe('C01');
});

test('OP-11 a later stage still starts practice from the roadmap path', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Roadmap', exact: true }).click();
  const stageTwo = page.locator('.stage-node[data-stage="2"]');
  await expect(stageTwo).toContainText('Later');
  await stageTwo.locator('summary').first().click();
  await stageTwo.getByRole('button', { name: /^Start L0/ }).first().click();
  await expect(page.getByLabel('Your answer', { exact: true })).toBeVisible();
  const status = await (await page.request.get(`${workspace.url}/api/ring/status`)).json();
  expect(status.attempt.bankId).toBe('L01');
});

test('OP-12 the theme follows the system, cycles, and persists', async ({ page, workspace }) => {
  await page.emulateMedia({ colorScheme: 'dark' });
  await page.goto(workspace.url);
  const toggle = page.getByRole('button', { name: /^Theme:/ });
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');
  await expect(toggle).toContainText('Theme: System');

  await toggle.click();
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'light');
  await expect(toggle).toContainText('Theme: Light');
  await page.reload();
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'light');
  await expect(toggle).toContainText('Theme: Light');

  await toggle.click();
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');
  await toggle.click();
  await expect(toggle).toContainText('Theme: System');
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');

  // While the choice is system, a preference change re-resolves immediately.
  await page.emulateMedia({ colorScheme: 'light' });
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'light');
});

test('OP-17 an explicit selection drives a timed review', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.fill('#library-search', 'two sum');
  await page.locator('.library-item[data-library-kind="problem"]').first().getByRole('button', { name: 'Add to review' }).click();
  await page.getByRole('tab', { name: 'Timed review' }).click();
  await expect(page.locator('#review-selected')).toContainText('Two Sum');
  await expect(page.getByRole('main')).toContainText('Your selection replaces difficulty and question count');
  await expect(page.locator('#difficultyFilter')).toBeDisabled();
  await expect(page.locator('#countPreset')).toBeDisabled();
  await page.getByRole('button', { name: 'Clear selection' }).click();
  await expect(page.locator('#difficultyFilter')).toBeEnabled();
  await page.getByRole('tab', { name: 'Problems' }).click();
  await page.fill('#library-search', 'two sum');
  await page.locator('.library-item[data-library-kind="problem"]').first().getByRole('button', { name: 'Add to review' }).click();
  await page.getByRole('tab', { name: 'Timed review' }).click();
  const generated = page.waitForResponse((response) =>
    response.url().includes('/api/generate-test') && response.request().method() === 'POST');
  await page.getByRole('button', { name: 'Start review test', exact: true }).click();
  const response = await generated;
  const sent = response.request().postDataJSON();
  const body = await response.json();
  // The explicit selection, not the random-by-category path, must drive it.
  expect(sent.slugs).toHaveLength(1);
  expect(sent.questionCount).toBe(1);
  expect(body.config.modeName).toBe('Coached');
  expect(body.config.questionCount).toBe(1);
  expect(body.config.difficultyFilter).toBe('Mixed');
  expect(body.questions.map((question) => question.slug)).toEqual(sent.slugs);
  await expect(page.getByRole('button', { name: 'End test', exact: true })).toBeVisible();
  await expect(page.getByRole('main')).toContainText('Two Sum');
});

test('library search and difficulty filters do not leak into another tab', async ({ page, workspace }) => {
  await page.goto(workspace.url);
  await page.getByRole('button', { name: 'Library', exact: true }).click();
  await page.getByRole('searchbox', { name: 'Search' }).fill('two sum');
  await page.getByLabel('Difficulty', { exact: true }).selectOption('Easy');
  await page.getByRole('tab', { name: 'Banks' }).click();
  await expect(page.getByRole('searchbox', { name: 'Search' })).toHaveValue('');
  await expect(page.getByLabel('Difficulty', { exact: true })).toHaveValue('All');
  await expect(page.locator('#library-count')).not.toContainText('No matches');
  await page.getByRole('tab', { name: 'Problems' }).click();
  await expect(page.getByRole('searchbox', { name: 'Search' })).toHaveValue('');
  await expect(page.getByLabel('Difficulty', { exact: true })).toHaveValue('All');
});

test('new navigation and library controls keep contrast and reflow in both themes', async ({ page, workspace }) => {
  for (const theme of ['light', 'dark']) {
    await page.goto(workspace.url);
    await page.evaluate(value => localStorage.setItem('dojo-theme', value), theme);
    await page.reload();
    await page.setViewportSize({ width: 320, height: 780 });
    await expect(page.locator('html')).toHaveAttribute('data-theme', theme);
    const checkContrast = async locator => locator.evaluate(element => {
      const luminance = rgb => {
        const c = rgb.match(/[\d.]+/g).slice(0, 3).map(Number).map(v => v / 255)
          .map(v => v <= .04045 ? v / 12.92 : ((v + .055) / 1.055) ** 2.4);
        return c[0] * .2126 + c[1] * .7152 + c[2] * .0722;
      };
      const fg = getComputedStyle(element).color;
      let node = element;
      let bg = 'rgba(0, 0, 0, 0)';
      while (node && (bg === 'rgba(0, 0, 0, 0)' || bg === 'transparent')) {
        bg = getComputedStyle(node).backgroundColor;
        if (bg === 'rgba(0, 0, 0, 0)' || bg === 'transparent') node = node.parentElement;
      }
      const a = luminance(fg), b = luminance(bg);
      return (Math.max(a, b) + .05) / (Math.min(a, b) + .05);
    });
    const today = page.getByRole('button', { name: 'Today', exact: true });
    expect(await checkContrast(today)).toBeGreaterThanOrEqual(4.5);
    await today.hover();
    expect(await checkContrast(today)).toBeGreaterThanOrEqual(4.5);
    await today.focus();
    expect(await checkContrast(today)).toBeGreaterThanOrEqual(4.5);
    await page.getByRole('button', { name: 'Library', exact: true }).click();
    const tab = page.getByRole('tab', { name: 'Banks' });
    await tab.click();
    expect(await checkContrast(tab)).toBeGreaterThanOrEqual(4.5);
    await tab.hover();
    expect(await checkContrast(tab)).toBeGreaterThanOrEqual(4.5);
    await tab.focus();
    expect(await checkContrast(tab)).toBeGreaterThanOrEqual(4.5);
    await expect(page.locator('#library-panel')).toHaveAttribute('aria-labelledby', 'library-tab-banks');
    await tab.press('ArrowLeft');
    await expect(page.getByRole('tab', { name: 'Problems' })).toHaveAttribute('aria-selected', 'true');
    expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBeTruthy();
  }
});

// A learner searches the library, chooses a problem, then returns to an
// exercise. Read computed control colours in each interactive state, not only
// palette tokens, so a dark-only hover rule in light mode cannot pass unnoticed.
for (const theme of ['light', 'dark']) {
  test(`${theme} controls retain contrast and every new view reflows`, async ({ page, workspace }, testInfo) => {
    await page.emulateMedia({ colorScheme: theme });
    await page.goto(workspace.url);
    await expect(page.locator('.app-shell')).toHaveAttribute('data-workspace-ready', 'true');
    await expect(page.locator('html')).toHaveAttribute('data-theme', theme);

    const assertControlContrast = async (control) => {
      const measure = () => control.evaluate(element => {
        const style = getComputedStyle(element);
        return { text: style.color, background: style.backgroundColor, border: style.borderTopColor, outline: style.outlineColor };
      });
      let colors = await measure();
      expect(contrastRatio(colors.text, colors.background)).toBeGreaterThanOrEqual(4.5);
      expect(contrastRatio(colors.border, colors.background)).toBeGreaterThanOrEqual(3);
      await control.hover();
      colors = await measure();
      expect(contrastRatio(colors.text, colors.background)).toBeGreaterThanOrEqual(4.5);
      expect(contrastRatio(colors.border, colors.background)).toBeGreaterThanOrEqual(3);
      await control.focus();
      colors = await measure();
      expect(contrastRatio(colors.text, colors.background)).toBeGreaterThanOrEqual(4.5);
      expect(contrastRatio(colors.border, colors.background)).toBeGreaterThanOrEqual(3);
    };

    await page.getByRole('button', { name: 'Library', exact: true }).click();
    await assertControlContrast(page.getByRole('searchbox', { name: 'Search', exact: true }));
    // The select rides the shared control-shell; the shell is the visible control.
    await assertControlContrast(page.locator('.control-shell:has(#library-difficulty)'));
    await assertControlContrast(page.locator('[data-library-id="two-integer-sum"]').getByRole('button', { name: 'Add to review', exact: true }));

    for (const width of [320, 390, 640]) {
      await page.setViewportSize({ width, height: 900 });
      await noPageOverflow(page);
      await page.getByRole('button', { name: 'Roadmap', exact: true }).click();
      await noPageOverflow(page);
      await page.getByRole('button', { name: 'Today', exact: true }).click();
      await noPageOverflow(page);
      await page.getByRole('button', { name: 'Library', exact: true }).click();
    }
    await page.screenshot({ path: testInfo.outputPath(`library-${theme}-reflow.png`) });
    await page.getByRole('button', { name: 'Today', exact: true }).click();
    await page.getByRole('button', { name: 'Start practice', exact: true }).click();
    await assertControlContrast(page.getByLabel('Your answer', { exact: true }));
    await noPageOverflow(page);
    await page.getByRole('button', { name: 'Coach', exact: true }).click();
    await assertControlContrast(page.getByLabel('Ask the coach', { exact: true }));
    await noPageOverflow(page);
    await page.screenshot({ path: testInfo.outputPath(`coach-${theme}-reflow.png`) });
  });
}
