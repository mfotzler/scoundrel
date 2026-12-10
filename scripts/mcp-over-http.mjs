// The MCP subset a script needs, spoken over HTTP to romdev's bundled server.
//
// romdev exposes its tools (`build`, `disasm`, `frame`, …) through its MCP surface, so a
// build script starts the bundled server and speaks JSON-RPC to it: initialize once, keep
// the session id the server hands back, then call tools. Nothing is installed to do this —
// `node_modules/.bin/romdevtools` is a devDependency of this repository, and the compiler
// and emulator cores it runs are WASM.
//
// Four details are the whole difficulty, and all four are measured:
//
//   * The emulator host is keyed to the session named by `x-romdev-session`, sent on every
//     request along with one `Mcp-Session-Id`. Without it each request mints a fresh (empty)
//     host, which is how a `loadMedia` that reported success is followed by a call that says
//     "No ROM loaded". It is a header and not a tool argument: `disasm` refuses an unknown
//     `session` parameter.
//   * A response is either one JSON body or one `data:` line inside an event-stream body.
//     Both arrive; both are handled below.
//   * `node_modules/.bin/romdevtools` is a **shell wrapper** that execs `node …/romdevtools`.
//     `child.kill()` signals the wrapper only, so the server survives it: three servers were
//     listening on 7357/7359/7361 after three interrupted runs, and a script that ran against
//     a leaked port failed with `fetch failed`. So the child is started `detached` (its own
//     process group) and `stop()` signals the group.
//   * A server's stdout/stderr pipes stay open in its children, so a script whose request
//     loop is done can sit on a live handle forever: the CLI below is always ended with an
//     explicit `process.exit`, and every request carries `AbortSignal.timeout`, because a
//     build that stalls in CI has to fail with a line, not hang.

import { spawn } from 'node:child_process';

export class McpOverHttp {
  #child;
  #session;
  #id = 0;
  #server;
  #port;
  #startPort;
  #sessionName;
  #clientName;
  #timeoutMs;
  #log = [];

  /** @param {{server: string, port: number, session: string, client: string, timeoutMs?: number}} options */
  constructor(options) {
    this.#server = options.server;
    this.#port = options.port;
    this.#startPort = options.port;
    this.#sessionName = options.session;
    this.#clientName = options.client;
    this.#timeoutMs = options.timeoutMs ?? 600_000;
  }

  /**
   * Starts the server on the first free port from `port` upward, and retries `initialize`
   * until it answers. Never reuses a listener: a port can be held by a server an interrupted
   * run leaked, and a leaked host is exactly the thing that answers and then never finishes —
   * a `build` against one hung for 300 minutes here before it was killed. So an occupied port
   * is reported and skipped, and the new server owns a port nothing else is on.
   */
  async start() {
    for (let attempt = 0; attempt < 12 && this.#port < this.#startPort + 12; attempt += 1) {
      if (await answers(this.#port)) {
        console.log(
          `romdev: port ${this.#port} is already listening (a leaked server?) — using ${this.#port + 1}`,
        );
        this.#port += 1;
        continue;
      }
      break;
    }
    this.#child = spawn(this.#server, ['--port', String(this.#port)], {
      stdio: ['ignore', 'pipe', 'pipe'],
      detached: true,
    });
    // Drained and kept, so a chatty server never blocks on a full pipe and the last
    // lines are available when a call fails.
    this.#child.stdout.on('data', (chunk) => this.#note(chunk));
    this.#child.stderr.on('data', (chunk) => this.#note(chunk));
    for (let attempt = 0; attempt < 60; attempt += 1) {
      try {
        const ready = await this.#request('initialize', {
          protocolVersion: '2025-06-18',
          capabilities: {},
          clientInfo: { name: this.#clientName, version: '0' },
        });
        this.#session = ready.session;
        return ready;
      } catch {
        await new Promise((resolve) => setTimeout(resolve, 250));
      }
    }
    this.stop();
    throw new Error(
      `romdev server never answered on port ${this.#port}` +
        (this.#log.length > 0 ? `\n  ${this.#log.join('\n  ')}` : ''),
    );
  }

  /** Stops the server: the process group, because the binary is a shell wrapper. */
  stop() {
    if (this.#child === undefined) {
      return;
    }
    const child = this.#child;
    this.#child = undefined;
    for (const signal of ['SIGTERM', 'SIGKILL']) {
      try {
        process.kill(-child.pid, signal);
      } catch {
        try {
          child.kill(signal);
        } catch {
          /* already gone */
        }
      }
      if (signal === 'SIGTERM') {
        // SIGTERM goes to the group; give the server its exit, then escalate. The wait is
        // synchronous and short on purpose: `stop()` is the last thing a CLI does.
        const until = Date.now() + 500;
        while (Date.now() < until && this.#running(child)) {
          Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 25);
        }
      }
    }
  }

  #running(child) {
    try {
      process.kill(-child.pid, 0);
      return true;
    } catch {
      return false;
    }
  }

  /** One tool call. A tool's own failure arrives as `isError`, not as a JSON-RPC error. */
  async call(name, args) {
    const response = await this.#request('tools/call', { name, arguments: args });
    if (response.result?.isError === true) {
      throw new Error(`${name}: ${response.result.content?.[0]?.text ?? 'tool error'}`);
    }
    return response.result;
  }

  #note(chunk) {
    for (const line of String(chunk).split('\n')) {
      if (line.trim() !== '') {
        this.#log.push(line.trim());
      }
    }
    if (this.#log.length > 40) {
      this.#log.splice(0, this.#log.length - 40);
    }
  }

  async #request(method, params) {
    const id = this.#id;
    this.#id += 1;
    let reply;
    try {
      reply = await fetch(`http://127.0.0.1:${this.#port}/mcp`, {
        method: 'POST',
        headers: {
          'content-type': 'application/json',
          accept: 'application/json, text/event-stream',
          'x-romdev-session': this.#sessionName,
          ...(this.#session === undefined ? {} : { 'mcp-session-id': this.#session }),
        },
        body: JSON.stringify({ jsonrpc: '2.0', id, method, params }),
        signal: AbortSignal.timeout(this.#timeoutMs),
      });
    } catch (error) {
      const died = this.#child !== undefined && this.#child.exitCode !== null;
      throw new Error(
        `${method}: ${error.message} (port ${this.#port}${died ? `, server exited ${this.#child.exitCode}` : ''})` +
          (this.#log.length > 0 ? `\n  ${this.#log.slice(-6).join('\n  ')}` : ''),
      );
    }
    const text = await reply.text();
    const body = text.startsWith('{')
      ? text
      : text
          .split('\n')
          .find((line) => line.startsWith('data: '))
          ?.slice(6);
    if (body === undefined) {
      throw new Error(`no JSON-RPC body from ${method} (HTTP ${reply.status})`);
    }
    const parsed = JSON.parse(body);
    if (parsed.error !== undefined) {
      throw new Error(`${method}: ${parsed.error.message}`);
    }
    return {
      session: reply.headers.get('mcp-session-id') ?? this.#session,
      result: parsed.result,
    };
  }
}

/** Is something listening on this port? Any HTTP answer counts: a JSON-RPC "method not
 * found" for `ping` is a live server, a refused connection is not. */
const answers = async (port) => {
  try {
    const reply = await fetch(`http://127.0.0.1:${port}/mcp`, {
      method: 'POST',
      headers: {
        'content-type': 'application/json',
        accept: 'application/json, text/event-stream',
      },
      body: JSON.stringify({ jsonrpc: '2.0', id: 0, method: 'ping', params: {} }),
      signal: AbortSignal.timeout(1500),
    });
    await reply.text();
    return reply.status < 500;
  } catch {
    return false;
  }
};
