# Workspace checks

Build the real Qt application and judge before running these tests.

```sh
cmake -S . -B build && cmake --build build -j 8
npm ci
npx playwright install chromium
npm test
```

`npm run test:api` checks real HTTP behavior, persistence, checking, mock-mode help rules, and nonblocking cancellation.
`npm run test:ui` checks the browser journey, keyboard navigation, contrast, narrow layout, and safe assistant rendering.
The timer test deliberately measures a short interval of real time across repeated autosaves.
The job tests cover consecutive replies, failure and retry, cancellation, and mock-mode requests with a forged Learn label.
Local execution endpoints must also reject unrelated website origins, rebinding hostnames, and form content types.
Each test starts its own offscreen Qt application on an automatically assigned port in a temporary repository fixture.
The fixture contains content but never copies actual session history.
Only the assistant subprocess is replaced with deterministic text, delay, and error responses.
Coding checks use the actual compiled judge.
No model quota is spent and no real practice results are written.

The browser suite retains traces and screenshots on failure under `test-results/`.
They are ignored by Git.
Use `npx playwright show-trace <path-to-trace.zip>` to inspect a failure.

On a Mac with an existing Chrome installation and no bundled Playwright browser, use:
    DOJO_CHROME_EXECUTABLE="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" npm run test:ui
The override is optional; normal Playwright Chromium remains the default. On 2026-11-28, all 76 HTTP tests and four targeted browser tests passed with this override. The subsequent full Chrome run passed all 75 browser tests in 2.5 minutes (2026-11-28).
