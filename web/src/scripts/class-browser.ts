import { classCategory, classTree, methodProtocol, type ClassInfo, type Side } from './class-browser-groups';
import { getSessionId } from './session';

type MethodInfo = { selector: string; source: string | null };
type Methods = Record<Side, MethodInfo[]>;
type BrowserOperation = 'classes' | 'methods' | 'compile' | 'create-class';
type ListChoice = string | { name: string; depth: number };

const allClasses = 'All classes';
const allProtocols = 'All protocols';
const categoryList = document.querySelector<HTMLUListElement>('#category-options')!;
const classList = document.querySelector<HTMLUListElement>('#class-options')!;
const protocolList = document.querySelector<HTMLUListElement>('#protocol-options')!;
const methodList = document.querySelector<HTMLUListElement>('#method-options')!;
const classFilter = document.querySelector<HTMLInputElement>('#class-filter')!;
const categoriesEmpty = document.querySelector<HTMLElement>('#categories-empty')!;
const classEmpty = document.querySelector<HTMLElement>('#classes-empty')!;
const protocolsEmpty = document.querySelector<HTMLElement>('#protocols-empty')!;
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
const newClass = document.querySelector<HTMLButtonElement>('#browser-new-class')!;
const classContextMenu = document.querySelector<HTMLElement>('#class-context-menu')!;
const supportsClassContextMenu = typeof classContextMenu.showPopover === 'function';
const newSubclass = document.querySelector<HTMLButtonElement>('#class-context-subclass')!;
const newClassDialog = document.querySelector<HTMLDialogElement>('#new-class-dialog')!;
const newClassForm = document.querySelector<HTMLFormElement>('#new-class-form')!;
const newClassSuperclass = document.querySelector<HTMLSelectElement>('#new-class-superclass')!;
const newClassName = document.querySelector<HTMLInputElement>('#new-class-name')!;
const newClassVariables = document.querySelector<HTMLInputElement>('#new-class-variables')!;
const newClassCancel = document.querySelector<HTMLButtonElement>('#new-class-cancel')!;
const newClassCreate = document.querySelector<HTMLButtonElement>('#new-class-create')!;
const newClassError = document.querySelector<HTMLElement>('#new-class-error')!;
const status = document.querySelector<HTMLElement>('#browser-status')!;
const dirty = document.querySelector<HTMLElement>('#browser-dirty')!;
const sessionId = getSessionId();

let classes = new Map<string, ClassInfo>();
let activeCategory = allClasses;
let activeClass: ClassInfo | undefined;
let methods: Methods | undefined;
let activeSide: Side = 'instance';
let activeProtocol = allProtocols;
let activeMethod: MethodInfo | undefined;
let originalSource = '';
let busy = false;
let contextSuperclass: string | undefined;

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
      ? 'Restart the local Astro server to load the Class Browser.'
      : 'Unable to reach the local VM.');
  }
  if (!response.ok || result?.ok !== true) {
    throw new Error(typeof result?.text === 'string' ? result.text : 'Unable to reach the local VM.');
  }
  return result;
}

function showStatus(message: string, isError = false) {
  status.textContent = message;
  status.classList.toggle('error', isError);
}

function showNewClassStatus(message: string, isError = false) {
  newClassError.textContent = message;
  newClassError.classList.toggle('error', isError);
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
  classFilter.readOnly = busy;
  save.disabled = busy || !changed || !editor.value.trim();
  save.textContent = busy && changed ? 'Saving…' : 'Save';
  newClass.disabled = busy || classes.size === 0;
  newClassSuperclass.disabled = newClassCancel.disabled = newClassCreate.disabled = busy;
  newClassName.readOnly = newClassVariables.readOnly = busy;
  refresh.setAttribute('aria-disabled', String(busy));
  superclass.setAttribute('aria-disabled', String(busy));
  for (const button of [instanceSide, classSide]) {
    button.setAttribute('aria-disabled', String(busy || !methods));
  }
  for (const list of [categoryList, classList, protocolList, methodList]) {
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
  return !hasUnsavedSource() || window.confirm('Discard unsaved changes?');
}

async function runRequest(message: string, operation: () => Promise<void>, reportStatus = showStatus) {
  busy = true;
  reportStatus(message);
  updateControls();
  try {
    await operation();
  } catch (error) {
    const reason = error instanceof Error ? error.message : 'Unable to reach the local VM.';
    reportStatus(reason, true);
  } finally {
    busy = false;
    updateControls();
  }
}

function classCategories() {
  return [...new Set([...classes.values()].map((entry) => classCategory(entry, classes)))]
    .sort((a, b) => a.localeCompare(b, 'en'));
}

function markSelection(list: HTMLUListElement, selected: string | undefined) {
  const buttons = Array.from(list.querySelectorAll('button'));
  const selectedButton = buttons.find((button) => button.dataset.name === selected);
  const focusable = selectedButton ?? buttons[0];
  for (const button of buttons) {
    button.setAttribute('aria-selected', String(button === selectedButton));
    button.tabIndex = button === focusable ? 0 : -1;
  }

  // Reveal the selected row without moving the editor or another list.
  const pane = list.closest('.browser-list-content');
  if (selectedButton && pane) {
    const row = selectedButton.getBoundingClientRect();
    const bounds = pane.getBoundingClientRect();
    if (row.top < bounds.top) {
      pane.scrollTop += row.top - bounds.top;
    } else if (row.bottom > bounds.bottom) {
      pane.scrollTop += row.bottom - bounds.bottom;
    }
  }
}

function renderChoices(list: HTMLUListElement, entries: readonly ListChoice[], selected: string | undefined) {
  const focused = list.contains(document.activeElement)
    ? (document.activeElement as HTMLButtonElement).dataset.name : undefined;
  const items = entries.map((entry) => {
    const { name, depth } = typeof entry === 'string' ? { name: entry, depth: 0 } : entry;
    const item = document.createElement('li');
    item.setAttribute('role', 'presentation');
    const option = document.createElement('button');
    option.type = 'button';
    option.className = 'browser-choice';
    option.setAttribute('role', 'option');
    option.setAttribute('aria-disabled', String(busy));
    if (list === classList && supportsClassContextMenu) {
      option.setAttribute('aria-haspopup', 'menu');
      option.setAttribute('aria-keyshortcuts', 'Shift+F10');
    }
    option.dataset.name = name;
    option.textContent = option.title = name;
    if (depth > 0) {
      option.style.setProperty('--class-depth', String(depth));
    }
    item.append(option);
    return item;
  });
  list.replaceChildren(...items);
  markSelection(list, selected);
  if (focused !== undefined) {
    const buttons = Array.from(list.querySelectorAll('button'));
    (buttons.find((button) => button.dataset.name === focused) ??
      buttons.find((button) => button.tabIndex === 0))?.focus();
  } else if (selected === undefined) {
    const pane = list.closest('.browser-list-content');
    if (pane) {
      pane.scrollTop = 0;
    }
  }
}

function renderCategories() {
  const entries = classCategories();
  categoriesEmpty.hidden = entries.length !== 0;
  categoriesEmpty.textContent = 'No categories available.';
  renderChoices(categoryList, entries.length ? [allClasses, ...entries] : [], activeCategory);
}

function renderClasses() {
  classContextMenu.hidePopover?.();
  const query = classFilter.value.trim().toLowerCase();
  const entries = [...classes.values()].filter((entry) => query
    ? entry.name.toLowerCase().includes(query)
    : activeCategory === allClasses || classCategory(entry, classes) === activeCategory);
  classEmpty.hidden = entries.length !== 0;
  classEmpty.textContent = query ? 'No matching classes.' : 'No classes available.';
  renderChoices(classList, classTree(entries), activeClass?.name);
}

function renderClassDetails() {
  classDetail.hidden = !activeClass;
  className.textContent = activeClass?.name ?? '';
  const parent = activeClass?.superclass;
  superclass.hidden = !parent;
  superclass.textContent = parent ? '↳ ' + parent : '';
  if (parent) {
    superclass.setAttribute('aria-label', 'Open superclass ' + parent);
  }
  instanceSide.setAttribute('aria-pressed', String(activeSide === 'instance'));
  classSide.setAttribute('aria-pressed', String(activeSide === 'class'));
}

function renderProtocols() {
  const entries = [...new Set((methods?.[activeSide] ?? [])
    .map(({ selector }) => methodProtocol(selector, activeSide)))]
    .sort((a, b) => a.localeCompare(b, 'en'));
  protocolsEmpty.hidden = entries.length !== 0;
  protocolsEmpty.textContent = methods ? 'No protocols on this side.' : 'Select a class.';
  renderChoices(protocolList, entries.length ? [allProtocols, ...entries] : [], activeProtocol);
}

function renderMethods() {
  const entries = (methods?.[activeSide] ?? [])
    .filter(({ selector }) => activeProtocol === allProtocols || methodProtocol(selector, activeSide) === activeProtocol)
    .map(({ selector }) => selector);
  methodEmpty.hidden = entries.length !== 0;
  methodEmpty.textContent = methods ? 'No methods defined on this side.' : 'Select a class.';
  renderChoices(methodList, entries, activeMethod?.selector);
}

function renderClassSelection() {
  renderClassDetails();
  renderProtocols();
  renderMethods();
}

function showMethod(method: MethodInfo | undefined) {
  activeMethod = method;
  methodName.hidden = !method;
  const owner = activeClass ? activeClass.name + (activeSide === 'class' ? ' class' : '') : '';
  methodName.textContent = method ? owner + '>>' + method.selector : '';
  editor.hidden = method?.source == null;
  sourceEmpty.hidden = !editor.hidden;
  sourceEmpty.textContent = method ? 'No source is available for this method.' : 'Select a method.';
  editor.value = method?.source ?? '';
  originalSource = editor.value;
  markSelection(methodList, method?.selector);
  updateControls();
}

function chooseCategory(category: string) {
  if (busy || (category === activeCategory && !classFilter.value)) {
    return;
  }
  const keepsClass = activeClass && (category === allClasses || category === classCategory(activeClass, classes));
  if (!keepsClass && !canLeaveMethod()) {
    return;
  }
  activeCategory = category;
  classFilter.value = '';
  if (!keepsClass) {
    activeClass = undefined;
    methods = undefined;
    activeProtocol = allProtocols;
    showMethod(undefined);
    renderClassSelection();
  }
  markSelection(categoryList, category);
  renderClasses();
  showStatus('');
}

function selectClass(chosen: ClassInfo, classMethods: Methods, clearFilter: boolean) {
  activeClass = chosen;
  methods = classMethods;
  if (activeCategory !== allClasses) {
    activeCategory = classCategory(chosen, classes);
  }
  if (clearFilter) {
    classFilter.value = '';
  }
  activeProtocol = allProtocols;
  showMethod(undefined);
  markSelection(categoryList, activeCategory);
  renderClasses();
  renderClassSelection();
}

async function openClass(name: string, clearFilter = false) {
  const chosen = classes.get(name);
  if (busy || !chosen || activeClass === chosen || !canLeaveMethod()) {
    return;
  }
  await runRequest('Loading methods…', async () => {
    const classMethods = await request<Methods>('methods', { className: chosen.name });
    selectClass(chosen, classMethods, clearFilter);
    showStatus('');
  });
}

function showClassContextMenu(event: MouseEvent | KeyboardEvent) {
  const keyboard = event instanceof KeyboardEvent;
  if (keyboard && event.key !== 'ContextMenu' && !(event.shiftKey && event.key === 'F10')) {
    return;
  }
  const option = (event.target as Element).closest<HTMLButtonElement>('button[data-name]');
  const name = option?.dataset.name;
  if (busy || !option || !name || !supportsClassContextMenu) {
    return;
  }
  event.preventDefault();
  classContextMenu.hidePopover();
  contextSuperclass = name;
  option.focus({ preventScroll: true });
  classContextMenu.showPopover();

  const row = option.getBoundingClientRect();
  const x = keyboard ? row.left : event.clientX;
  const y = keyboard ? row.bottom : event.clientY;
  const { width, height } = classContextMenu.getBoundingClientRect();
  const { clientWidth, clientHeight } = document.documentElement;
  const margin = 4;
  classContextMenu.style.left = `${Math.max(margin, Math.min(x, clientWidth - width - margin))}px`;
  classContextMenu.style.top = `${Math.max(margin, Math.min(y, clientHeight - height - margin))}px`;
  newSubclass.focus({ preventScroll: true });
}

function openNewClassDialog(superclassName = activeClass?.name) {
  if (busy || classes.size === 0 || newClassDialog.open) {
    return;
  }
  newClassForm.reset();
  const names = [...classes.keys()].sort((a, b) => a.localeCompare(b, 'en'));
  newClassSuperclass.replaceChildren(...names.map((name) => new Option(name, name)));
  newClassSuperclass.value = superclassName ?? (classes.has('Object') ? 'Object' : names[0]);
  showNewClassStatus('');
  newClassDialog.showModal();
}

async function createClass(event: SubmitEvent) {
  event.preventDefault();
  if (busy || !newClassDialog.open || !canLeaveMethod()) {
    return;
  }
  const name = newClassName.value;
  const superclassName = newClassSuperclass.value;
  const instanceVariableNames = newClassVariables.value;
  await runRequest('Creating class…', async () => {
    await request('create-class', { superclassName, className: name, instanceVariableNames });
    const created = { name, superclass: superclassName };
    classes.set(name, created);
    activeCategory = allClasses;
    activeSide = 'instance';
    selectClass(created, { instance: [], class: [] }, true);
    renderCategories();
    newClassDialog.close();
    showStatus(`Created ${name}.`);
  }, showNewClassStatus);
  if (!newClassDialog.open) {
    classList.querySelector<HTMLButtonElement>('[aria-selected="true"]')?.focus();
  }
}

async function refreshBrowser() {
  if (busy || !canLeaveMethod()) {
    return;
  }
  await runRequest('Loading classes…', async () => {
    const result = await request<{ classes: ClassInfo[] }>('classes');
    const firstLoad = classes.size === 0;
    const nextClasses = new Map(result.classes.map((entry) => [entry.name, entry]));
    const chosen = firstLoad
      ? nextClasses.get('Object') ?? result.classes[0]
      : activeClass && nextClasses.get(activeClass.name);
    const nextMethods = chosen ? await request<Methods>('methods', { className: chosen.name }) : undefined;
    let matchingSelector = firstLoad ? 'yourself' : undefined;
    if (chosen && chosen.name === activeClass?.name) {
      matchingSelector = activeMethod?.selector;
    }
    const chosenMethod = nextMethods?.[activeSide].find(({ selector }) => selector === matchingSelector);
    classes = nextClasses;
    if (chosen && (firstLoad || activeCategory !== allClasses)) {
      activeCategory = classCategory(chosen, classes);
    } else if (!classCategories().includes(activeCategory)) {
      activeCategory = allClasses;
    }
    if (firstLoad && chosenMethod) {
      activeProtocol = methodProtocol(chosenMethod.selector, activeSide);
    } else if (!nextMethods?.[activeSide].some(({ selector }) => methodProtocol(selector, activeSide) === activeProtocol)) {
      activeProtocol = allProtocols;
    }
    activeClass = chosen;
    methods = nextMethods;
    showMethod(chosenMethod);
    renderCategories();
    renderClasses();
    renderClassSelection();
    showStatus('');
  });
  if (classes.size === 0) {
    renderCategories();
    renderClasses();
  }
}

function showSide(side: Side) {
  if (busy || !methods || side === activeSide || !canLeaveMethod()) {
    return;
  }
  activeSide = side;
  activeProtocol = allProtocols;
  showMethod(undefined);
  renderClassSelection();
  showStatus('');
}

function chooseProtocol(protocol: string) {
  if (busy || protocol === activeProtocol) {
    return;
  }
  const keepsMethod = activeMethod &&
    (protocol === allProtocols || protocol === methodProtocol(activeMethod.selector, activeSide));
  if (!keepsMethod && !canLeaveMethod()) {
    return;
  }
  activeProtocol = protocol;
  if (!keepsMethod) {
    showMethod(undefined);
  }
  markSelection(protocolList, protocol);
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
  await runRequest('Compiling method…', async () => {
    const result = await request<{ text: string }>('compile', {
      className, side: activeSide, selector: method.selector, source,
    });
    method.source = result.text;
    if (result.text !== editor.value) {
      editor.value = result.text;
    }
    originalSource = editor.value;
    showStatus('Method saved.');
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

bindChoices(categoryList, chooseCategory);
bindChoices(classList, openClass);
bindChoices(protocolList, chooseProtocol);
bindChoices(methodList, chooseMethod);
refresh.addEventListener('click', refreshBrowser);
save.addEventListener('click', saveMethod);
newClass.addEventListener('click', () => openNewClassDialog());
classList.addEventListener('contextmenu', showClassContextMenu);
classList.addEventListener('keydown', showClassContextMenu);
classContextMenu.addEventListener('keydown', (event) => {
  if (event.key === 'Tab') {
    classContextMenu.hidePopover();
  }
});
newSubclass.addEventListener('click', () => {
  classContextMenu.hidePopover();
  openNewClassDialog(contextSuperclass);
});
newClassForm.addEventListener('submit', createClass);
newClassCancel.addEventListener('click', () => newClassDialog.close());
newClassDialog.addEventListener('cancel', (event) => {
  if (busy) {
    event.preventDefault();
  }
});
instanceSide.addEventListener('click', () => showSide('instance'));
classSide.addEventListener('click', () => showSide('class'));
superclass.addEventListener('click', () => {
  if (activeClass?.superclass) {
    void openClass(activeClass.superclass, true);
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
