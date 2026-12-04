import { getSessionId } from './session';

type Side = 'instance' | 'class';
type ClassInfo = { name: string; superclass: string | null };
type MethodInfo = { selector: string; source: string | null };
type Methods = Record<Side, MethodInfo[]>;
type Choice = { name: string; depth?: number };
type BrowserOperation = 'classes' | 'methods' | 'compile';

const classList = document.querySelector<HTMLUListElement>('#class-options')!;
const methodList = document.querySelector<HTMLUListElement>('#method-options')!;
const classFilter = document.querySelector<HTMLInputElement>('#class-filter')!;
const classEmpty = document.querySelector<HTMLElement>('#classes-empty')!;
const methodEmpty = document.querySelector<HTMLElement>('#methods-empty')!;
const sourceEmpty = document.querySelector<HTMLElement>('#source-empty')!;
const classDetail = document.querySelector<HTMLElement>('#class-detail')!;
const className = document.querySelector<HTMLElement>('#class-name')!;
const superclass = document.querySelector<HTMLButtonElement>('#open-superclass')!;
const instanceSide = document.querySelector<HTMLButtonElement>('#instance-side')!;
const classSide = document.querySelector<HTMLButtonElement>('#class-side')!;
const methodName = document.querySelector<HTMLElement>('#method-name')!;
const editor = document.querySelector<HTMLTextAreaElement>('#method-source')!;
const refresh = document.querySelector<HTMLButtonElement>('#browser-refresh')!;
const save = document.querySelector<HTMLButtonElement>('#browser-save')!;
const status = document.querySelector<HTMLElement>('#browser-status')!;
const dirty = document.querySelector<HTMLElement>('#browser-dirty')!;
const sessionId = getSessionId();

let classes: ClassInfo[] = [];
let classTree: Choice[] = [];
let activeClass: ClassInfo | undefined;
let methods: Methods | undefined;
let activeSide: Side = 'instance';
let activeMethod: MethodInfo | undefined;
let originalSource = '';
let busy = false;

async function request<T extends object>(
  operation: BrowserOperation, options: Record<string, string> = {},
): Promise<T> {
  let response: Response | undefined;
  let result: (T & { ok?: boolean; text?: string }) | null;
  try {
    response = await fetch('/api/browser/' + operation, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ sessionId, ...options }),
    });
    result = await response.json();
  } catch {
    throw new Error(response?.status === 404
      ? 'Starte den lokalen Astro-Server neu, um den Class Browser zu laden.'
      : 'Die lokale VM ist nicht erreichbar.');
  }
  if (!response.ok || result?.ok !== true) {
    throw new Error(typeof result?.text === 'string' ? result.text : 'Die lokale VM ist nicht erreichbar.');
  }
  return result;
}

function showStatus(message: string, isError = false) {
  status.textContent = message;
  status.classList.toggle('error', isError);
}

function hasUnsavedSource() {
  return activeMethod?.source != null && editor.value !== originalSource;
}

function warnBeforeUnload(event: BeforeUnloadEvent) {
  event.preventDefault();
  event.returnValue = true;
}

function updateControls() {
  const changed = hasUnsavedSource();
  dirty.hidden = !changed;
  editor.readOnly = busy;
  save.disabled = busy || !changed || !editor.value.trim();
  save.textContent = busy && changed ? 'Speichert …' : 'Speichern';
  refresh.setAttribute('aria-disabled', String(busy));
  superclass.setAttribute('aria-disabled', String(busy));
  for (const button of [instanceSide, classSide]) {
    button.setAttribute('aria-disabled', String(busy || !methods));
  }
  for (const list of [classList, methodList]) {
    list.setAttribute('aria-busy', String(busy));
    for (const option of list.querySelectorAll('button')) {
      option.setAttribute('aria-disabled', String(busy));
    }
  }

  if (changed) {
    window.addEventListener('beforeunload', warnBeforeUnload);
  } else {
    window.removeEventListener('beforeunload', warnBeforeUnload);
  }
}

function canLeaveMethod() {
  return !hasUnsavedSource() || window.confirm('Ungespeicherte Änderungen verwerfen?');
}

async function runRequest(message: string, operation: () => Promise<void>) {
  busy = true;
  showStatus(message);
  updateControls();
  try {
    await operation();
  } catch (error) {
    const reason = error instanceof Error ? error.message : 'Die lokale VM ist nicht erreichbar.';
    showStatus(reason, true);
  } finally {
    busy = false;
    updateControls();
  }
}

function buildClassTree(entries: ClassInfo[]): Choice[] {
  const names = new Set(entries.map(({ name }) => name));
  const children = new Map<string | null, ClassInfo[]>();
  const ordered = [...entries].sort((a, b) => a.name.localeCompare(b.name));
  for (const entry of ordered) {
    const parent = entry.superclass && names.has(entry.superclass) ? entry.superclass : null;
    const siblings = children.get(parent) ?? [];
    siblings.push(entry);
    children.set(parent, siblings);
  }

  const result: Choice[] = [];
  function appendBranches(parent: string | null, depth: number) {
    for (const entry of children.get(parent) ?? []) {
      result.push({ name: entry.name, depth });
      appendBranches(entry.name, depth + 1);
    }
  }
  appendBranches(null, 0);
  return result;
}

function markSelection(list: HTMLUListElement, selected: string | undefined) {
  const buttons = Array.from(list.querySelectorAll('button'));
  const focusable = buttons.find((button) => button.dataset.name === selected) ?? buttons[0];
  for (const button of buttons) {
    button.setAttribute('aria-selected', String(button.dataset.name === selected));
    button.tabIndex = button === focusable ? 0 : -1;
  }
}

function renderChoices(list: HTMLUListElement, entries: Choice[], selected: string | undefined) {
  const focused = list.contains(document.activeElement)
    ? (document.activeElement as HTMLButtonElement).dataset.name : undefined;
  const items = entries.map(({ name, depth }) => {
    const item = document.createElement('li');
    item.setAttribute('role', 'presentation');
    const option = document.createElement('button');
    option.type = 'button';
    option.className = 'browser-choice';
    option.setAttribute('role', 'option');
    option.setAttribute('aria-disabled', String(busy));
    option.dataset.name = name;
    option.textContent = option.title = name;
    option.style.setProperty('--class-depth', String(depth ?? 0));
    item.append(option);
    return item;
  });
  list.replaceChildren(...items);
  markSelection(list, selected);
  if (focused !== undefined) {
    const buttons = Array.from(list.querySelectorAll('button'));
    (buttons.find((button) => button.dataset.name === focused) ??
      buttons.find((button) => button.tabIndex === 0))?.focus();
  }
}

function renderClasses() {
  const query = classFilter.value.trim().toLowerCase();
  const entries = query
    ? classTree.filter(({ name }) => name.toLowerCase().includes(query)).map(({ name }) => ({ name }))
    : classTree;
  classEmpty.hidden = entries.length !== 0;
  classEmpty.textContent = query ? 'Keine passende Klasse.' : 'Keine Klassen verfügbar.';
  renderChoices(classList, entries, activeClass?.name);
}

function renderMethods() {
  classDetail.hidden = !activeClass;
  className.textContent = activeClass?.name ?? '';
  const parent = activeClass?.superclass;
  superclass.hidden = !parent;
  superclass.textContent = parent ? '↳ ' + parent : '';
  if (parent) {
    superclass.setAttribute('aria-label', 'Oberklasse ' + parent + ' öffnen');
  }
  instanceSide.setAttribute('aria-pressed', String(activeSide === 'instance'));
  classSide.setAttribute('aria-pressed', String(activeSide === 'class'));
  const entries = (methods?.[activeSide] ?? []).map(({ selector }) => ({ name: selector }));
  methodEmpty.hidden = entries.length !== 0;
  methodEmpty.textContent = methods ? 'Auf dieser Seite sind keine Methoden definiert.' : 'Wähle eine Klasse.';
  renderChoices(methodList, entries, activeMethod?.selector);
}

function showMethod(method: MethodInfo | undefined) {
  activeMethod = method;
  methodName.hidden = !method;
  const owner = activeClass ? activeClass.name + (activeSide === 'class' ? ' class' : '') : '';
  methodName.textContent = method ? owner + '>>' + method.selector : '';
  editor.hidden = method?.source == null;
  sourceEmpty.hidden = !editor.hidden;
  sourceEmpty.textContent = method ? 'Für diese Methode ist kein Quelltext hinterlegt.' : 'Wähle eine Methode.';
  editor.value = method?.source ?? '';
  originalSource = editor.value;
  markSelection(methodList, method?.selector);
  updateControls();
}

async function openClass(name: string) {
  const chosen = classes.find((entry) => entry.name === name);
  if (busy || !chosen || activeClass === chosen || !canLeaveMethod()) {
    return;
  }
  await runRequest('Methoden werden geladen …', async () => {
    methods = await request<Methods>('methods', { className: chosen.name });
    activeClass = chosen;
    showMethod(undefined);
    markSelection(classList, chosen.name);
    renderMethods();
    showStatus('');
  });
}

async function refreshBrowser() {
  if (busy || !canLeaveMethod()) {
    return;
  }
  await runRequest('Klassen werden geladen …', async () => {
    const result = await request<{ classes: ClassInfo[] }>('classes');
    const chosen = result.classes.find(({ name }) => name === (activeClass?.name ?? 'Object')) ?? result.classes[0];
    const nextMethods = chosen ? await request<Methods>('methods', { className: chosen.name }) : undefined;
    const matchingSelector = chosen?.name === activeClass?.name ? activeMethod?.selector : undefined;
    classes = result.classes;
    classTree = buildClassTree(classes);
    activeClass = chosen;
    methods = nextMethods;
    showMethod(nextMethods?.[activeSide].find(({ selector }) => selector === matchingSelector));
    renderClasses();
    renderMethods();
    showStatus('');
  });
  if (classes.length === 0) {
    renderClasses();
  }
}

function showSide(side: Side) {
  if (busy || !methods || side === activeSide || !canLeaveMethod()) {
    return;
  }
  activeSide = side;
  showMethod(undefined);
  renderMethods();
  showStatus('');
}

function chooseMethod(selector: string) {
  const chosen = methods?.[activeSide].find((method) => method.selector === selector);
  if (busy || !chosen || activeMethod === chosen || !canLeaveMethod()) {
    return;
  }
  showMethod(chosen);
  showStatus('');
}

async function saveMethod() {
  if (save.disabled || !activeMethod || !activeClass) {
    return;
  }
  const className = activeClass.name;
  const method = activeMethod;
  const source = editor.value;
  await runRequest('Methode wird kompiliert …', async () => {
    const result = await request<{ text: string }>('compile', {
      className, side: activeSide, selector: method.selector, source,
    });
    method.source = result.text;
    if (result.text !== editor.value) {
      editor.value = result.text;
    }
    originalSource = editor.value;
    showStatus('Methode gespeichert.');
  });
}

function bindChoices(list: HTMLUListElement, choose: (name: string) => void) {
  list.addEventListener('click', (event) => {
    const option = (event.target as Element).closest<HTMLButtonElement>('button[data-name]');
    if (option?.dataset.name) {
      choose(option.dataset.name);
    }
  });
  list.addEventListener('keydown', (event) => {
    const option = event.target as HTMLButtonElement;
    const buttons = Array.from(list.querySelectorAll('button'));
    const index = buttons.indexOf(option);
    const positions: Record<string, number> = {
      ArrowUp: index - 1, ArrowDown: index + 1, Home: 0, End: buttons.length - 1,
    };
    const next = buttons[positions[event.key]];
    if (!next) {
      return;
    }
    event.preventDefault();
    for (const button of buttons) {
      button.tabIndex = button === next ? 0 : -1;
    }
    next.focus();
  });
}

bindChoices(classList, openClass);
bindChoices(methodList, chooseMethod);
refresh.addEventListener('click', refreshBrowser);
save.addEventListener('click', saveMethod);
instanceSide.addEventListener('click', () => showSide('instance'));
classSide.addEventListener('click', () => showSide('class'));
superclass.addEventListener('click', () => {
  if (activeClass?.superclass) {
    void openClass(activeClass.superclass);
  }
});
classFilter.addEventListener('input', renderClasses);
editor.addEventListener('input', () => {
  showStatus('');
  updateControls();
});
editor.addEventListener('keydown', (event) => {
  if (event.key.toLowerCase() === 's' && (event.ctrlKey || event.metaKey) && !event.isComposing) {
    event.preventDefault();
    void saveMethod();
  }
});
window.addEventListener('pageshow', (event) => {
  if (event.persisted) {
    void refreshBrowser();
  }
});

void refreshBrowser();
