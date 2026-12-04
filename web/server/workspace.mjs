import { spawn } from 'node:child_process';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const defaultExecutable = fileURLToPath(new URL('../../build/vm/st80', import.meta.url));
const maxPayloadBytes = 64 * 1024;
// JSON may encode each source byte as a six-character Unicode escape.
const maxRequestBytes = maxPayloadBytes * 6 + 1024;
const maxResultBytes = 1024 * 1024;
const maxFrameHeaderBytes = 24;
const maxSessions = 16;
const sessionIdPattern = /^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$/i;
const operationsByPath = new Map([
  ['/api/evaluate', 'evaluate'],
  ['/api/browser/classes', 'classes'],
  ['/api/browser/methods', 'methods'],
  ['/api/browser/compile', 'compile'],
]);

class RequestError extends Error {
  constructor(status, text) {
    super(text);
    this.status = status;
  }
}

class WorkspaceSession {
  #process;
  #pending;
  #idleTimer;
  #closed = false;
  #onClose;

  constructor(executable, onClose) {
    this.#onClose = onClose;
    this.#process = spawn(executable, ['--workspace'], { stdio: ['pipe', 'pipe', 'ignore'] });
    this.#process.once('error', () => {
      this.close(new RequestError(503,
        'Die VM konnte nicht starten. Baue st80 mit CMake in build/vm oder setze ST80_VM.'));
    });
    this.#process.once('close', () => this.close());
    this.#process.stdin.on('error', () => this.close());
    this.#process.stdout.on('error', () => this.close());
    this.#process.stdout.on('data', (chunk) => this.#readFrame(chunk));
  }

  send(operation, payload) {
    if (this.#pending) {
      throw new RequestError(409, 'In diesem Workspace läuft bereits eine Auswertung.');
    }

    clearTimeout(this.#idleTimer);
    // The length-only header continues to identify a Workspace evaluation.
    const command = operation === 'evaluate' ? '' : operation + ' ';
    const header = Buffer.from(`${command}${payload.length}\n`);
    return new Promise((resolveResult, reject) => {
      const timer = setTimeout(() => {
        this.close(new RequestError(504, 'Die Auswertung dauerte zu lange. Die VM-Sitzung wurde beendet.'));
      }, 10_000).unref();
      this.#pending = { resolveResult, reject, timer, header: '', chunks: [], received: 0 };
      this.#process.stdin.write(Buffer.concat([header, payload]));
    });
  }

  #readFrame(chunk) {
    const pending = this.#pending;
    if (!pending) {
      this.close();
      return;
    }

    if (pending.expected === undefined) {
      // The header can span several stdout chunks. Its length counts bytes of payload.
      const newline = chunk.indexOf(10);
      const headerEnd = newline < 0 ? chunk.length : newline;
      if (pending.header.length + headerEnd > maxFrameHeaderBytes) {
        this.close();
        return;
      }

      pending.header += chunk.subarray(0, headerEnd).toString('latin1');
      if (newline < 0) {
        return;
      }

      const header = /^(ok|error) ([0-9]+)$/.exec(pending.header);
      if (!header || Number(header[2]) > maxResultBytes) {
        this.close(new RequestError(502,
          'Die VM hat kein gültiges Workspace-Ergebnis geliefert. Baue st80 bei Bedarf neu.'));
        return;
      }

      pending.ok = header[1] === 'ok';
      pending.expected = Number(header[2]);
      chunk = chunk.subarray(newline + 1);
    }

    pending.received += chunk.length;
    if (pending.received > pending.expected) {
      this.close();
      return;
    }
    if (chunk.length > 0) {
      pending.chunks.push(chunk);
    }
    if (pending.received === pending.expected) {
      const text = Buffer.concat(pending.chunks, pending.received).toString('utf8');
      clearTimeout(pending.timer);
      this.#pending = undefined;
      this.#idleTimer = setTimeout(() => this.close(), 30 * 60_000).unref();
      pending.resolveResult({ ok: pending.ok, text });
    }
  }

  close(error = new RequestError(502, 'Die VM-Sitzung wurde beendet. Die nächste Auswertung startet eine neue.')) {
    if (this.#closed) {
      return;
    }
    this.#closed = true;
    clearTimeout(this.#idleTimer);
    if (this.#pending) {
      clearTimeout(this.#pending.timer);
      this.#pending.reject(error);
      this.#pending = undefined;
    }
    this.#process.kill();
    this.#onClose();
  }
}

function isLocalRequest(request) {
  const host = request.headers.host?.toLowerCase();
  const origin = request.headers.origin;
  const address = request.socket.remoteAddress;
  // Loopback requests can also come from pages served on unrelated origins.
  return /^(localhost|127\.0\.0\.1|\[::1\])(:[0-9]{1,5})?$/.test(host ?? '') &&
    (address === '127.0.0.1' || address === '::1' || address === '::ffff:127.0.0.1') &&
    (origin === undefined || origin === `http://${host}`);
}

async function readRequest(operation, request) {
  if (request.headers['content-type']?.split(';', 1)[0].trim().toLowerCase() !== 'application/json') {
    throw new RequestError(415, 'Die Auswertung erwartet eine JSON-Anfrage.');
  }

  const chunks = [];
  let length = 0;
  for await (const chunk of request.iterator({ destroyOnReturn: false })) {
    length += chunk.length;
    if (length > maxRequestBytes) {
      request.resume();
      throw new RequestError(413, 'Der Smalltalk-Quelltext ist zu lang.');
    }
    chunks.push(chunk);
  }

  let data;
  try {
    data = JSON.parse(Buffer.concat(chunks, length).toString('utf8'));
  } catch {
    throw new RequestError(400, 'Die Auswertungsanfrage enthält kein gültiges JSON.');
  }

  const hasSession = typeof data?.sessionId === 'string' && sessionIdPattern.test(data.sessionId);
  if (operation === 'evaluate') {
    if (!hasSession || typeof data.source !== 'string' || !data.source.trim()) {
      throw new RequestError(400, 'Die Auswertung braucht einen Workspace und Smalltalk-Quelltext.');
    }
  } else if (!hasSession) {
    throw new RequestError(400, 'Die Anfrage braucht eine Workspace-Sitzung.');
  }
  return data;
}

function isFrameField(value) {
  // Class names and selectors each occupy one line in a compile request.
  return typeof value === 'string' && value.length > 0 && !/[\0\r\n]/.test(value);
}

function encodePayload(text) {
  if (Buffer.byteLength(text) > maxPayloadBytes) {
    throw new RequestError(413, 'Der Smalltalk-Quelltext ist zu lang.');
  }
  return Buffer.from(text);
}

function requestPayload(operation, data) {
  if (operation === 'evaluate') {
    return encodePayload(data.source);
  }
  if (operation === 'classes') {
    return Buffer.alloc(0);
  }
  if (!isFrameField(data.className)) {
    throw new RequestError(400, 'Wähle eine Smalltalk-Klasse.');
  }
  if (operation === 'methods') {
    return encodePayload(data.className);
  }
  if (typeof data.source !== 'string' || !data.source.trim()) {
    throw new RequestError(400, 'Die Methode braucht Smalltalk-Quelltext.');
  }
  if ((data.side !== 'instance' && data.side !== 'class') || !isFrameField(data.selector)) {
    throw new RequestError(400, 'Wähle eine Methode auf der Instanz- oder Klassenseite.');
  }
  return encodePayload(`${data.className}\n${data.side}\n${data.selector}\n${data.source}`);
}

function browserResponse(operation, result) {
  if (!result.ok || operation === 'evaluate' || operation === 'compile') {
    return result;
  }

  const invalidResult = 'Die VM hat keine gültigen Class-Browser-Daten geliefert. Baue st80 bei Bedarf neu.';
  let data;
  try {
    data = JSON.parse(result.text);
  } catch {
    throw new RequestError(502, invalidResult);
  }
  if (operation === 'classes' && Array.isArray(data)) {
    return { ok: true, classes: data };
  }
  if (operation === 'methods' && Array.isArray(data?.instance) && Array.isArray(data.class)) {
    return { ok: true, instance: data.instance, class: data.class };
  }
  throw new RequestError(502, invalidResult);
}

function sendJson(response, status, value) {
  response.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Cache-Control': 'no-store',
  });
  response.end(JSON.stringify(value));
}

export function createWorkspaceBridge({ executable = process.env.ST80_VM || defaultExecutable } = {}) {
  const vmExecutable = resolve(process.env.INIT_CWD || process.cwd(), executable);
  const sessions = new Map();
  let closed = false;

  async function handleRequest(operation, request, response) {
    try {
      if (!isLocalRequest(request)) {
        throw new RequestError(403, 'Die Workspace-Auswertung ist nur lokal verfügbar.');
      }
      if (request.method !== 'POST') {
        response.setHeader('Allow', 'POST');
        throw new RequestError(405, 'Die Auswertung erwartet eine POST-Anfrage.');
      }

      const data = await readRequest(operation, request);
      const sessionId = data.sessionId.toLowerCase();
      const payload = requestPayload(operation, data);
      if (closed) {
        throw new RequestError(503, 'Die Workspace-Auswertung wurde beendet.');
      }
      let session = sessions.get(sessionId);
      if (!session) {
        if (sessions.size >= maxSessions) {
          throw new RequestError(503, 'Es sind zu viele Smalltalk-Sitzungen geöffnet.');
        }
        session = new WorkspaceSession(vmExecutable, () => sessions.delete(sessionId));
        sessions.set(sessionId, session);
      }
      const result = browserResponse(operation, await session.send(operation, payload));
      if (!response.destroyed) {
        sendJson(response, 200, result);
      }
    } catch (error) {
      if (!response.destroyed) {
        const status = error instanceof RequestError ? error.status : 500;
        const text = error instanceof RequestError ? error.message : 'Die VM-Auswertung konnte nicht abgeschlossen werden.';
        sendJson(response, status, { ok: false, text });
      }
    }
  }

  return {
    middleware(request, response, next) {
      const operation = operationsByPath.get(request.url?.split('?', 1)[0]);
      if (operation !== undefined) {
        void handleRequest(operation, request, response);
      } else {
        next();
      }
    },
    close() {
      closed = true;
      for (const session of sessions.values()) {
        session.close();
      }
    },
  };
}
