import { access, readFile } from 'node:fs/promises';
import { describe, expect, it } from 'vitest';

/** The web frontend's parts: the app shell in `web/` and the UI module in `src/ui/web`. */
const web = new URL('../web/', import.meta.url);
const page = new URL('index.html', web);
const rulesPage = new URL('rules.html', web);
const manifest = new URL('manifest.webmanifest', web);
const worker = new URL('sw.js', web);
const headersFile = new URL('_headers', web);
const cartsManifest = new URL('emulators/manifest.json', web);
const serveScript = new URL('../scripts/serve-web.mjs', import.meta.url);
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

  it('answers every button the menu shows', async () => {
    const [html, module] = [await read(page), await read(appModule)];
    const menu = html.slice(html.indexOf('<nav class="menu"'), html.indexOf('</nav>'));
    const ids = [...menu.matchAll(/id="([^"]+)"/g)].map((match) => match[1]);
    expect(ids.length).toBeGreaterThan(3);
    // A menu button with no handler looks like a feature the site has and does not.
    const camel = (id: string): string =>
      id.replace(/-([a-z])/g, (_, letter) => letter.toUpperCase());
    expect(ids.filter((id) => !module.includes(`dom.${camel(id)}.addEventListener`))).toEqual([]);
  });

  it('loads the stylesheet and the compiled UI module by relative paths', async () => {
    const html = await read(page);
    expect(html).toContain('<link rel="stylesheet" href="styles.css"');
    expect(html).toContain('<script type="module" src="dist/ui/web/index.js">');
  });

  it('ships no root paths, so the frontend drops into any folder on the server', async () => {
    for (const shell of [page, rulesPage, manifest, worker, cartsManifest]) {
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

describe('the console ports a browser plays', () => {
  it('offers exactly the carts a build measured and pinned', async () => {
    const site = JSON.parse(await read(cartsManifest)) as {
      carts: Array<{ port: string; rom: string; cartBytes?: number; cartSha256?: string }>;
      served: Array<{ port: string; file: string; url: string; bytes: number; sha256: string }>;
    };
    expect(site.served.length).toBeGreaterThan(0);
    // The page offers `served`, so that list is what has to be honest: it is exactly the
    // declared ports that a build measured and pinned, in the order they are declared.
    expect(site.served.map((entry) => entry.port)).toEqual(
      site.carts.filter((entry) => entry.cartSha256 !== undefined).map((entry) => entry.port),
    );
    for (const cart of site.carts) {
      const offered = site.served.find((entry) => entry.port === cart.port);
      if (cart.cartSha256 === undefined) {
        // A stub: a port authored here whose ROM comes from a toolchain this machine
        // does not have (the SNES container). It names the ROM it will be built from, and
        // offering it would make the menu promise bytes no build has ever measured.
        expect(cart.rom).toMatch(/^[a-z]+\/[a-z0-9]+\.(gb|gg|sfc)$/);
        expect(offered).toBeUndefined();
        continue;
      }
      expect(offered).toBeDefined();
      expect(offered?.bytes).toBe(cart.cartBytes);
      expect(offered?.sha256).toBe(cart.cartSha256);
      expect(cart.cartSha256).toMatch(/^[0-9a-f]{64}$/);
    }
  });

  it('names a cart by the path the deploy serves it at, not by a repository path', async () => {
    const site = JSON.parse(await read(cartsManifest)) as {
      served: Array<{ port: string; file: string; url: string }>;
    };
    for (const entry of site.served) {
      expect(entry.url).toBe(`emulators/${entry.port}.wasm`);
      expect(entry.file).toBe(`web/${entry.url}`);
    }
    // The menu builds its options from this file: a hard-coded port would offer
    // a cartridge this site was built without.
    expect(await read(appModule)).toContain("fetch('emulators/manifest.json')");
  });

  it('carries the cart list offline and a cart only once a player asks for one', async () => {
    const source = await read(worker);
    expect(source).toContain("'dist/ui/emulator/host.js',");
    expect(source).toContain("'emulators/manifest.json',");
    expect(source).not.toContain("'emulators/gb.wasm'");
  });

  it('sends cart bytes as WebAssembly, which is what lets a browser compile them', async () => {
    expect(await read(serveScript)).toContain("'.wasm': 'application/wasm'");
    // The deploy is GitHub Pages, not this script, so the same answer has to come from
    // the file Pages reads: a cart the server calls `application/octet-stream` cannot be
    // stream-compiled, and the page would only learn that in production.
    const headers = await read(headersFile);
    expect(headers).toContain('/emulators/*.wasm');
    expect(headers).toContain('Content-Type: application/wasm');
  });
});
