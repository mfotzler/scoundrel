import { access, readFile } from 'node:fs/promises';
import { describe, expect, it } from 'vitest';

/** The web frontend's parts: the app shell in `web/` and the UI module in `src/ui/web`. */
const web = new URL('../web/', import.meta.url);
const page = new URL('index.html', web);
const rulesPage = new URL('rules.html', web);
const manifest = new URL('manifest.webmanifest', web);
const worker = new URL('sw.js', web);
const appModule = new URL('../src/ui/web/index.ts', import.meta.url);

const read = (url: URL): Promise<string> => readFile(url, 'utf8');

describe('the page and the UI module', () => {
  it('provides every element the UI module reaches for', async () => {
    const required = [...(await read(appModule)).matchAll(/require\('([^']+)'\)/g)].map(
      (match) => match[1],
    );
    const provided = new Set([...(await read(page)).matchAll(/id="([^"]+)"/g)].map((m) => m[1]));
    expect(required).toHaveLength(new Set(required).size);
    expect(required.filter((id) => !provided.has(id))).toEqual([]);
  });

  it('loads the stylesheet and the compiled UI module by relative paths', async () => {
    const html = await read(page);
    expect(html).toContain('<link rel="stylesheet" href="styles.css"');
    expect(html).toContain('<script type="module" src="dist/ui/web/index.js">');
  });

  it('ships no root paths, so the frontend drops into any folder on the server', async () => {
    for (const shell of [page, rulesPage, manifest, worker]) {
      expect(await read(shell)).not.toMatch(/["'`]\/[\w.]/);
    }
  });

  it('keeps the game and its rules one tap apart', async () => {
    expect(await read(appModule)).toContain("window.location.assign('rules.html')");
    expect(await read(rulesPage)).toContain('href="index.html"');
  });

  it('tells the player how a weapon wears out', async () => {
    expect(await read(rulesPage)).toContain('lower than the lowest monster');
  });

  it('fits a phone screen without pinching to zoom', async () => {
    const html = await read(page);
    expect(html).toContain('name="viewport"');
    expect(html).toContain('content="width=device-width, initial-scale=1');
    expect(html).not.toContain('user-scalable=no');
  });
});

describe('the installable app', () => {
  it('starts in its own folder and installs standalone', async () => {
    const app = JSON.parse(await read(manifest)) as Record<string, unknown>;
    expect(app['start_url']).toBe('./index.html');
    expect(app['scope']).toBe('./');
    expect(app['display']).toBe('standalone');
    expect(app['name']).toBe('Scoundrel');
  });

  it('ships icons that are real files', async () => {
    const app = JSON.parse(await read(manifest)) as { icons: Array<{ src: string }> };
    for (const icon of app.icons) {
      await expect(access(new URL(icon.src, web))).resolves.toBeUndefined();
    }
    expect(app.icons.length).toBeGreaterThan(3);
  });

  it('caches the app network first and plays from the cache offline', async () => {
    const source = await read(worker);
    expect(source).toContain("const CORE = [\n  'index.html',");
    expect(source).toContain("'dist/ui/web/index.js',");
    expect(source).toContain('fetch(event.request)');
    expect(source).toContain('match(event.request)');
  });
});
