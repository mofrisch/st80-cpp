import { getSessionId } from './session';

const editor = document.querySelector<HTMLTextAreaElement>('#source')!;
const highlight = document.querySelector<HTMLElement>('#editor-highlight')!;
const gutter = document.querySelector<HTMLElement>('#editor-gutter')!;
const cursor = document.querySelector<HTMLElement>('#cursor-position')!;
const modifier = document.querySelector<HTMLElement>('#modifier')!;
const evaluate = document.querySelector<HTMLButtonElement>('#evaluate')!;
const evaluateLabel = document.querySelector<HTMLElement>('#evaluate-label')!;
const clear = document.querySelector<HTMLButtonElement>('#clear')!;
const results = document.querySelector<HTMLUListElement>('#results')!;
const emptyResult = document.querySelector<HTMLElement>('#result-empty')!;
const resultContent = document.querySelector<HTMLElement>('#result-content')!;
const resultTemplate = document.querySelector<HTMLTemplateElement>('#result-template')!;
const announcement = document.querySelector<HTMLElement>('#announce')!;

const sessionId = getSessionId();
const draftKey = 'st80.workspace.source';
const tokens = /(?<comment>"[^"]*(?:"|$))|(?<string>'(?:''|[^'])*(?:'|$))|(?<number>\b\d+(?:r[\da-zA-Z]+|\.\d+)?\b)|(?<keyword>#[A-Za-z_]\w*:?\b|\b(?:self|super|nil|true|false)\b|\b[A-Za-z_]\w*:|:=)/g;
let busy = false;

try {
  editor.value = sessionStorage.getItem(draftKey) ?? editor.value;
} catch {
  // The editor also works when browser storage is disabled.
}

if (navigator.userAgent.includes('Macintosh')) {
  modifier.textContent = '⌘';
}

function alignEditorLayers() {
  highlight.style.width = editor.clientWidth + 'px';
  highlight.style.height = editor.clientHeight + 'px';
  gutter.style.paddingBottom = 'calc(1.05rem + ' + (editor.offsetHeight - editor.clientHeight) + 'px)';
  highlight.scrollTop = gutter.scrollTop = editor.scrollTop;
  highlight.scrollLeft = editor.scrollLeft;
}

function refreshEditor() {
  const source = editor.value;
  const markup = document.createDocumentFragment();
  let offset = 0;
  for (const match of source.matchAll(tokens)) {
    const index = match.index!;
    const groups = match.groups!;
    const kind = Object.keys(groups).find((key) => groups[key] !== undefined);
    const token = document.createElement('span');
    token.className = 'token-' + kind;
    token.textContent = match[0];
    markup.append(source.slice(offset, index), token);
    offset = index + match[0].length;
  }
  markup.append(source.slice(offset));
  // Preserve the last empty line so both layers share the same scroll range.
  if (source.endsWith('\n')) {
    markup.append('\u200b');
  }
  highlight.replaceChildren(markup);
  const lineCount = source.split('\n').length;
  gutter.textContent = Array.from({ length: lineCount }, (_, index) => index + 1).join('\n');
  alignEditorLayers();
}

function sourceToEvaluate() {
  const { selectionStart, selectionEnd, value } = editor;
  return selectionStart === selectionEnd ? value : value.slice(selectionStart, selectionEnd);
}

function updateEditorState() {
  const { selectionStart, selectionEnd, selectionDirection, value } = editor;
  const position = selectionDirection === 'backward' ? selectionStart : selectionEnd;
  const lines = value.slice(0, position).split('\n');
  const column = Array.from(lines[lines.length - 1]).length + 1;
  const scope = selectionStart === selectionEnd ? '' : 'Auswahl · ';
  cursor.textContent = scope + 'Zeile ' + lines.length + ', Spalte ' + column;
  evaluate.setAttribute('aria-disabled', String(busy || sourceToEvaluate().trim() === ''));
}

function setBusy(next: boolean) {
  busy = next;
  evaluateLabel.textContent = busy ? 'Wird ausgewertet …' : 'Auswerten';
  results.setAttribute('aria-busy', String(busy));
  updateEditorState();
}

function showResult(source: string, ok: boolean, text: string) {
  const entry = resultTemplate.content.cloneNode(true) as DocumentFragment;
  const label = entry.querySelector<HTMLElement>('[data-result-label]')!;
  const value = entry.querySelector<HTMLElement>('[data-result-value]')!;
  label.textContent = ok ? 'Ergebnis' : 'Fehler';
  label.classList.toggle('error', !ok);
  label.hidden = !ok && text.startsWith('Fehler: ');
  value.classList.toggle('error', label.hidden);
  value.textContent = text;
  entry.querySelector<HTMLElement>('[data-result-source]')!.textContent = source;
  results.prepend(entry);
  emptyResult.hidden = true;
  clear.disabled = false;
  resultContent.scrollTop = 0;
  announcement.textContent = label.hidden ? text : label.textContent + '. ' + text;
}

async function evaluateSource() {
  const source = sourceToEvaluate();
  if (busy || source.trim() === '') {
    return;
  }

  setBusy(true);
  announcement.textContent = 'Wird ausgewertet.';
  try {
    const response = await fetch('/api/evaluate', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ sessionId, source }),
    });
    const result = await response.json();
    if (typeof result?.ok !== 'boolean' || typeof result.text !== 'string') {
      throw new Error('Invalid Workspace response');
    }
    showResult(source, response.ok && result.ok, result.text);
  } catch {
    showResult(source, false, 'Die lokale VM ist nicht erreichbar.');
  } finally {
    setBusy(false);
  }
}

evaluate.addEventListener('click', evaluateSource);
clear.addEventListener('click', () => {
  results.replaceChildren();
  emptyResult.hidden = false;
  clear.disabled = true;
  announcement.textContent = 'Ergebnisse geleert.';
  editor.focus();
});

editor.addEventListener('input', () => {
  refreshEditor();
  updateEditorState();
  try {
    sessionStorage.setItem(draftKey, editor.value);
  } catch {
    // Keep editing when the browser cannot save the draft.
  }
});
editor.addEventListener('select', updateEditorState);
editor.addEventListener('keyup', updateEditorState);
editor.addEventListener('pointerup', updateEditorState);
editor.addEventListener('scroll', alignEditorLayers);
document.addEventListener('keydown', (event) => {
  if (event.key === 'Enter' && (event.ctrlKey || event.metaKey) && !event.isComposing) {
    event.preventDefault();
    void evaluateSource();
  }
});

refreshEditor();
updateEditorState();
editor.parentElement!.classList.add('highlighting');
new ResizeObserver(alignEditorLayers).observe(editor);
