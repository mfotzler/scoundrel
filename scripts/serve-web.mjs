// Serves the web frontend: the app shell from web/ and the compiled modules
// from dist/, so the browser loads exactly what tsc emitted. No dependencies.

import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { extname, join, normalize } from 'node:path';
import { networkInterfaces } from 'node:os';

const root = fileURLToPath(new URL('..', import.meta.url));
const web = join(root, 'web');
const dist = join(root, 'dist');

const TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'application/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  // Without this the browser refuses to stream-compile the emulator carts.
  '.wasm': 'application/wasm',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
};

const host = process.env.HOST ?? '0.0.0.0';
const port = Number(process.env.PORT ?? 4173);

const resolveFile = (pathname) => {
  if (pathname.startsWith('/dist/')) {
    return join(dist, normalize(pathname.slice('/dist'.length)));
  }
  return join(web, normalize(pathname === '/' ? '/index.html' : pathname));
};

const serve = async (request, response) => {
  const { pathname } = new URL(request.url, 'http://localhost');
  const file = resolveFile(decodeURIComponent(pathname));
  const body = await readFile(file);
  response.setHeader('cache-control', 'no-cache');
  response.setHeader('content-type', TYPES[extname(file)] ?? 'application/octet-stream');
  response.end(body);
};

const server = createServer((request, response) => {
  serve(request, response).catch(() => {
    response.writeHead(404).end('Not found');
  });
});

server.listen(port, host, () => {
  const shown = new Set([`http://localhost:${port}/`]);
  for (const addresses of Object.values(networkInterfaces())) {
    for (const address of addresses ?? []) {
      if (address.family === 'IPv4' && !address.internal) {
        shown.add(`http://${address.address}:${port}/`);
      }
    }
  }
  console.log('Scoundrel web UI. The LAN urls play on a phone.');
  for (const url of shown) {
    console.log(`  ${url}`);
  }
});
