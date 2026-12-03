import { readFile } from 'node:fs/promises';
import { describe, expect, it } from 'vitest';

/** The web frontend's parts: the app shell in `web/` and the UI module in `src/ui/web`. */
const web = new URL('../web/', import.meta.url);
const page = new URL('index.html', web);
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
    const html = await read(page);
    expect(html).not.toMatch(/(?:href|src)="\//);
  });

  it('fits a phone screen without pinching to zoom', async () => {
    const html = await read(page);
    expect(html).toContain('name="viewport"');
    expect(html).toContain('content="width=device-width, initial-scale=1');
    expect(html).not.toContain('user-scalable=no');
  });
});
