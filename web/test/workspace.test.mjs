import assert from 'node:assert/strict';
import { randomUUID } from 'node:crypto';
import { once } from 'node:events';
import { createServer } from 'node:http';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { createWorkspaceBridge } from '../server/workspace.mjs';

const executable = process.env.ST80_VM
  || fileURLToPath(new URL('../../build/vm/st80', import.meta.url));

async function startWorkspace(t, vmExecutable = executable) {
  const bridge = createWorkspaceBridge({ executable: vmExecutable });
  const server = createServer((request, response) => {
    bridge.middleware(request, response, () => response.writeHead(404).end());
  });
  t.after(async () => {
    bridge.close();
    const closed = once(server, 'close');
    server.close();
    await closed;
  });
  await once(server.listen(0, '127.0.0.1'), 'listening');
  return `http://127.0.0.1:${server.address().port}`;
}

function post(origin, path, body, requestOrigin = origin) {
  return fetch(`${origin}${path}`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: requestOrigin },
    body: JSON.stringify(body),
  });
}

function requestEvaluation(origin, sessionId, source, requestOrigin = origin) {
  return post(origin, '/api/evaluate', { sessionId, source }, requestOrigin);
}

test('evaluates multiline source and preserves isolated Workspace heaps', async (t) => {
  const origin = await startWorkspace(t);
  const sessionId = randomUUID();
  const evaluate = async (source, session = sessionId) => {
    const response = await requestEvaluation(origin, session, source);
    assert.equal(response.status, 200);
    return response.json();
  };

  assert.deepEqual(await evaluate('| sum |\nsum := 3 * 4.\n2 + sum'), { ok: true, text: '14' });
  assert.deepEqual(await evaluate("'Grüße\nSmalltalk'"), { ok: true, text: "'Grüße\nSmalltalk'" });
  assert.deepEqual(await evaluate("Object subclass: #WorkspaceCounter instanceVariableNames: 'value'"),
    { ok: true, text: 'WorkspaceCounter' });
  assert.deepEqual(await evaluate("WorkspaceCounter compile: 'value: aNumber value := aNumber'"),
    { ok: true, text: 'value:' });
  assert.deepEqual(await evaluate("WorkspaceCounter compile: 'increment value := value + 1. ^value'"),
    { ok: true, text: 'increment' });
  assert.deepEqual(await evaluate('1 +'), { ok: false, text: 'Error: Invalid expression' });
  assert.deepEqual(await evaluate('42 unbekannt: 1'),
    { ok: false, text: 'Error: Message not understood: unbekannt:' });
  assert.deepEqual(await evaluate("42 error: 'Grüße\nSmalltalk'"),
    { ok: false, text: 'Error: Grüße\nSmalltalk' });
  const runtimeError = await evaluate('^self');
  assert.equal(runtimeError.ok, false);
  assert.match(runtimeError.text, /^Error: /);
  assert.deepEqual(await evaluate('WorkspaceCounter new value: 41; increment'), { ok: true, text: '42' });
  assert.deepEqual(await evaluate('Smalltalk includesKey: #WorkspaceCounter', randomUUID()),
    { ok: true, text: 'false' });
});

test('rejects invalid requests without interfering with a local Workspace', async (t) => {
  const origin = await startWorkspace(t);
  const sessionId = randomUUID();
  const foreign = await requestEvaluation(origin, sessionId, '1 + 2', 'http://example.test');
  assert.equal(foreign.status, 403);
  assert.deepEqual(await foreign.json(), { ok: false, text: 'Only local requests are supported.' });

  const empty = await requestEvaluation(origin, sessionId, ' ');
  assert.equal(empty.status, 400);
  assert.deepEqual(await empty.json(), { ok: false, text: 'Evaluation requires a Workspace and Smalltalk source.' });

  const oversized = await requestEvaluation(origin, sessionId, 'ä'.repeat(32_769));
  assert.equal(oversized.status, 413);
  assert.deepEqual(await oversized.json(), { ok: false, text: 'The Smalltalk source is too long.' });

  const oversizedMethod = await post(origin, '/api/browser/compile', {
    sessionId, className: 'Object', side: 'instance', selector: 'yourself', source: 'ä'.repeat(32_769),
  });
  assert.equal(oversizedMethod.status, 413);
  assert.deepEqual(await oversizedMethod.json(), { ok: false, text: 'The Smalltalk source is too long.' });

  const accepted = await requestEvaluation(origin, sessionId, '1 + 2');
  assert.equal(accepted.status, 200);
  assert.deepEqual(await accepted.json(), { ok: true, text: '3' });

  const invalidMethod = await post(origin, '/api/browser/compile', {
    sessionId, className: 'Object', side: 'instance', selector: 'yourself\nother', source: 'yourself ^self',
  });
  assert.equal(invalidMethod.status, 400);
  assert.deepEqual(await invalidMethod.json(), { ok: false, text: 'Select a method on the instance or class side.' });
});

test('reports startup failures in English for each tool', async (t) => {
  const directory = fileURLToPath(new URL('../server/', import.meta.url));
  const origin = await startWorkspace(t, directory);
  const sessionId = randomUUID();
  const failure = { ok: false, text: 'Could not start the VM. Build st80 with CMake in build/vm or set ST80_VM.' };
  const browser = await post(origin, '/api/browser/classes', { sessionId });
  assert.equal(browser.status, 503);
  assert.deepEqual(await browser.json(), failure);

  const workspace = await requestEvaluation(origin, sessionId, '1 + 2');
  assert.equal(workspace.status, 503);
  assert.deepEqual(await workspace.json(), failure);
});

test('browses and replaces methods on the same live image as the Workspace', async (t) => {
  const origin = await startWorkspace(t);
  const sessionId = randomUUID();
  const call = async (path, fields, session = sessionId) => {
    const response = await post(origin, `/api/${path}`, { sessionId: session, ...fields });
    assert.equal(response.status, 200);
    return response.json();
  };
  const evaluate = (source) => call('evaluate', { source });
  const classes = () => call('browser/classes', {});
  const methods = (className) => call('browser/methods', { className });
  const compile = (side, source) =>
    call('browser/compile', { className: 'BrowserCounter', side, selector: 'answer', source });

  const initial = await classes();
  assert.equal(initial.ok, true);
  assert.deepEqual(initial.classes.find(({ name }) => name === 'Object'), { name: 'Object', superclass: null });
  assert.deepEqual(initial.classes.find(({ name }) => name === 'SmallInteger'),
    { name: 'SmallInteger', superclass: 'Integer' });
  assert.equal(initial.classes.some(({ name }) => name.endsWith(' class')), false);

  const kernel = await methods('SmallInteger');
  assert.equal(kernel.ok, true);
  assert.match(kernel.instance.find(({ selector }) => selector === '+').source, /^SmallInteger>>\+ anInteger\n/);
  assert.match(kernel.class.find(({ selector }) => selector === 'maxVal').source, /^SmallInteger class>>maxVal\n/);
  assert.equal(kernel.instance.some(({ selector }) => selector === 'yourself'), false);

  assert.deepEqual(await evaluate("Object subclass: #BrowserCounter instanceVariableNames: ''"),
    { ok: true, text: 'BrowserCounter' });
  assert.deepEqual(await evaluate("BrowserCounter compile: 'answer ^41'"), { ok: true, text: 'answer' });
  assert.deepEqual(await evaluate("BrowserCounter class compile: 'answer ^7'"), { ok: true, text: 'answer' });
  assert.deepEqual((await classes()).classes.find(({ name }) => name === 'BrowserCounter'),
    { name: 'BrowserCounter', superclass: 'Object' });
  assert.deepEqual(await methods('BrowserCounter'), {
    ok: true,
    instance: [{ selector: 'answer', source: 'answer ^41' }],
    class: [{ selector: 'answer', source: 'answer ^7' }],
  });

  const instanceSource = 'BrowserCounter>>answer\n    "Grüße"\n    ^42';
  const classSource = 'BrowserCounter class>>answer\n    ^8';
  assert.deepEqual(await compile('instance', instanceSource), { ok: true, text: instanceSource });
  assert.deepEqual(await compile('class', classSource), { ok: true, text: classSource });

  for (const source of ['answer ^', 'different ^99', 'BrowserCounter class>>answer ^0']) {
    const rejected = await compile('instance', source);
    assert.equal(rejected.ok, false);
    assert.match(rejected.text, /^Could not compile method: /);
  }
  assert.deepEqual(await evaluate('(1 to: 20000) do: [ :each | each + 1 ]. BrowserCounter new answer'),
    { ok: true, text: '42' });
  assert.deepEqual(await evaluate('BrowserCounter answer'), { ok: true, text: '8' });
  assert.deepEqual(await methods('BrowserCounter'), {
    ok: true,
    instance: [{ selector: 'answer', source: instanceSource }],
    class: [{ selector: 'answer', source: classSource }],
  });

  const isolated = await call('browser/classes', {}, randomUUID());
  assert.equal(isolated.classes.some(({ name }) => name === 'BrowserCounter'), false);
  assert.deepEqual(await methods('MissingBrowserClass'),
    { ok: false, text: 'The selected class is not available in this session.' });
});

test('creates classes in the same live image as the Workspace', async (t) => {
  const origin = await startWorkspace(t);
  const sessionId = randomUUID();
  const definition = { superclassName: 'BrowserBase', className: 'BrowserCreated', instanceVariableNames: 'value' };
  const createClass = async (fields, status = 200) => {
    const response = await post(origin, '/api/browser/create-class', { sessionId, ...definition, ...fields });
    assert.equal(response.status, status);
    return response.json();
  };
  const evaluate = async (source) => {
    const response = await requestEvaluation(origin, sessionId, source);
    assert.equal(response.status, 200);
    return response.json();
  };

  assert.deepEqual(await createClass({ superclassName: 'Object', className: 'BrowserBase', instanceVariableNames: '' }),
    { ok: true, text: 'BrowserBase' });
  assert.deepEqual(await evaluate("BrowserBase class compile: 'printString ^42'"), { ok: true, text: 'printString' });
  assert.deepEqual(await createClass(), { ok: true, text: 'BrowserCreated' });

  assert.deepEqual(await createClass({ className: 'lowercase' }, 400),
    { ok: false, text: 'Enter a class name starting with a capital letter and using only letters and digits.' });
  assert.deepEqual(await createClass({ superclassName: 'BrowserBase class' }, 400),
    { ok: false, text: 'Select a Smalltalk superclass.' });
  assert.deepEqual(await createClass({ instanceVariableNames: ['value'] }, 400),
    { ok: false, text: 'Enter instance variable names as text.' });
  assert.deepEqual(await createClass({ className: 'InvalidSlots', instanceVariableNames: "value' next" }),
    { ok: false, text: 'Error: Invalid class definition: Invalid instance variable declaration' });
  assert.deepEqual(await createClass({ instanceVariableNames: '' }),
    { ok: false, text: 'Error: The global name is already in use' });

  const catalog = await post(origin, '/api/browser/classes', { sessionId });
  assert.equal(catalog.status, 200);
  const { classes } = await catalog.json();
  assert.deepEqual(classes.find(({ name }) => name === 'BrowserCreated'),
    { name: 'BrowserCreated', superclass: 'BrowserBase' });
  assert.equal(classes.some(({ name }) => name === 'InvalidSlots'), false);

  assert.deepEqual(await evaluate('Smalltalk includesKey: #BrowserCreated'), { ok: true, text: 'true' });
  assert.deepEqual(await evaluate("BrowserCreated compile: 'value: aNumber value := aNumber'"),
    { ok: true, text: 'value:' });
  assert.deepEqual(await evaluate("BrowserCreated compile: 'value ^value'"), { ok: true, text: 'value' });
  assert.deepEqual(await evaluate('BrowserCreated new value: 42; value'), { ok: true, text: '42' });
});
