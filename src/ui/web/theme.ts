/**
 * Theme module: persists the light/dark theme choice in localStorage so the
 * player may pick the mode that suits their display — dark for phones, light
 * for e-ink readers. The choice is stored under a versioned key, like the
 * leaderboard's and the save's.
 */

const THEME_KEY = 'scoundrel.theme.v1';

type Theme = 'dark' | 'light';

/** Reads the stored theme, defaulting to dark when no theme is stored. */
export function readTheme(storage: Storage): Theme {
  const stored = storage.getItem(THEME_KEY);
  if (stored === null) {
    return 'dark';
  }
  // The stored theme is either 'dark' or 'light'; anything else defaults to dark.
  return stored === 'light' ? 'light' : 'dark';
}

/** Applies the theme by toggling the `.light` class on the document body. */
export function applyTheme(theme: Theme, body: HTMLElement): void {
  if (theme === 'light') {
    body.classList.add('light');
  } else {
    body.classList.remove('light');
  }
}

/** Flips the theme and persists the new choice. */
export function toggleTheme(storage: Storage, body: HTMLElement): Theme {
  const current = readTheme(storage);
  const next: Theme = current === 'dark' ? 'light' : 'dark';
  applyTheme(next, body);
  storage.setItem(THEME_KEY, next);
  return next;
}

/** The toggle's accessible name: the mode the tap switches to, for non-sighted players. */
export function themeLabel(theme: Theme): string {
  return theme === 'light' ? 'Switch to dark mode' : 'Switch to light mode';
}
