// Service worker for the Scoundrel frontend: network first so every deploy is
// instantly live, the cache behind every success so the dungeon keeps playing
// without a connection. Every path is relative: the app serves from a folder
// of the domain, and so does its offline copy.

const CACHE_VERSION = 'scoundrel-pages-v1';

const CORE = [
  'index.html',
  'styles.css',
  'rules.html',
  'manifest.webmanifest',
  'icons/icon.svg',
  'icons/icon-192.png',
  'icons/icon-512.png',
  'icons/icon-maskable-512.png',
  'dist/game/cards.js',
  'dist/game/deck.js',
  'dist/game/dungeon.js',
  'dist/game/game.js',
  'dist/game/index.js',
  'dist/game/player.js',
  'dist/ui/web/index.js',
  'dist/ui/web/display.js',
  'dist/ui/web/messages.js',
  'dist/ui/web/leaderboard.js',
  'dist/ui/web/save.js',
  'dist/ui/emulator/host.js',
  'dist/ui/emulator/pads.js',
  'emulators/manifest.json',
];

// The carts themselves are not here on purpose: a deploy without them would fail
// the install and take the whole offline copy with it. They are megabytes of
// Web Assembly the fetch handler caches the first time a player loads one.

self.addEventListener('install', (event) => {
  event.waitUntil(caches.open(CACHE_VERSION).then((cache) => cache.addAll(CORE)));
  self.skipWaiting();
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((names) =>
        Promise.all(
          names.filter((name) => name !== CACHE_VERSION).map((name) => caches.delete(name)),
        ),
      )
      .then(() => self.clients.claim()),
  );
});

const isSameOriginGet = (request) =>
  request.method === 'GET' &&
  new URL(request.url, self.location.href).origin === self.location.origin;

self.addEventListener('fetch', (event) => {
  if (!isSameOriginGet(event.request)) {
    return;
  }
  event.respondWith(
    fetch(event.request)
      .then((response) => {
        if (response.ok) {
          event.waitUntil(
            caches.open(CACHE_VERSION).then((cache) => cache.put(event.request, response.clone())),
          );
        }
        return response;
      })
      .catch(() =>
        caches
          .match(event.request)
          .then(
            (cached) =>
              cached ?? caches.match('index.html').then((shell) => shell ?? Response.error()),
          ),
      ),
  );
});
