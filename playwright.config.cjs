const { defineConfig } = require('@playwright/test');

module.exports = defineConfig({
  testDir: './tests',
  testMatch: '*.spec.cjs',
  fullyParallel: false,
  workers: 1,
  retries: 0,
  forbidOnly: !!process.env.CI,
  timeout: 45000,
  reporter: 'list',
  use: {
    browserName: 'chromium',
    ...(process.env.DOJO_CHROME_EXECUTABLE ? { launchOptions: { executablePath: process.env.DOJO_CHROME_EXECUTABLE } } : {}),
    viewport: { width: 1280, height: 800 },
    trace: 'retain-on-failure',
    screenshot: 'only-on-failure',
    reducedMotion: 'reduce',
  },
});
