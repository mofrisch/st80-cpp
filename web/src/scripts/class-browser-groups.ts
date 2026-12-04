export type ClassInfo = { name: string; superclass: string | null };
export type Side = 'instance' | 'class';

// The VM exposes the hierarchy and selectors. These categories are browser filters.
const categoryRoots = new Map([
  ['Behavior', 'Kernel'],
  ['Boolean', 'Kernel'],
  ['CompiledMethod', 'Kernel'],
  ['EvaluationError', 'Kernel'],
  ['InstructionStream', 'Kernel'],
  ['InvalidExpression', 'Kernel'],
  ['Message', 'Kernel'],
  ['UndefinedObject', 'Kernel'],
  ['Magnitude', 'Numbers'],
  ['Random', 'Numbers'],
  ['Collection', 'Collections'],
  ['LookupKey', 'Collections'],
  ['Character', 'Text'],
  ['RunArray', 'Text'],
  ['String', 'Text'],
  ['Text', 'Text'],
  ['File', 'Streams'],
  ['FileDirectory', 'Streams'],
  ['FilePage', 'Streams'],
  ['Stream', 'Streams'],
  ['BitBlt', 'Graphics'],
  ['Bitmap', 'Graphics'],
  ['DisplayObject', 'Graphics'],
  ['Point', 'Graphics'],
  ['Rectangle', 'Graphics'],
  ['Delay', 'Processes'],
  ['Link', 'Processes'],
  ['ProcessorScheduler', 'Processes'],
  ['Semaphore', 'Processes'],
  ['SharedQueue', 'Processes'],
]);

export function classCategory(entry: ClassInfo, classes: ReadonlyMap<string, ClassInfo>): string {
  if (entry.name === 'Object') {
    return 'Kernel';
  }

  const visited = new Set<string>();
  let name: string | null = entry.name;
  while (name && !visited.has(name)) {
    const category = categoryRoots.get(name);
    if (category) {
      return category;
    }
    visited.add(name);
    name = name === entry.name ? entry.superclass : classes.get(name)?.superclass ?? null;
  }
  return 'Other';
}

export function classTree(entries: readonly ClassInfo[]): { name: string; depth: number }[] {
  const visible = new Set(entries.map(({ name }) => name));
  const children = new Map<string | null, string[]>();
  const alphabetical = [...entries].sort((a, b) => a.name.localeCompare(b.name, 'en'));
  for (const { name, superclass } of alphabetical) {
    const parent = superclass !== null && visible.has(superclass) ? superclass : null;
    const siblings = children.get(parent) ?? [];
    siblings.push(name);
    children.set(parent, siblings);
  }

  const pending = (children.get(null) ?? []).map((name) => ({ name, depth: 0 })).reverse();
  const rows: { name: string; depth: number }[] = [];
  while (pending.length) {
    const row = pending.pop()!;
    rows.push(row);
    const subclasses = children.get(row.name) ?? [];
    // Push siblings in reverse so the traversal displays them alphabetically.
    for (let index = subclasses.length - 1; index >= 0; index--) {
      pending.push({ name: subclasses[index], depth: row.depth + 1 });
    }
  }
  return rows;
}

const arithmetic = new Set([
  '+', '-', '*', '/', '//', '\\\\', 'abs', 'ceiling', 'floor', 'gcd:', 'lcm:', 'negated',
  'quo:', 'reciprocal', 'rem:', 'roundTo:', 'rounded', 'squared', 'sqrt', 'truncated',
]);
const comparisons = new Set([
  '<', '<=', '=', '==', '>', '>=', '~=', '~~', 'between:and:', 'hash', 'max:', 'min:',
]);
const construction = new Set(['basicNew', 'new', 'on', 'with', 'withAll']);
const access = new Set([
  'at', 'basicAt', 'basicSize', 'class', 'contents', 'first', 'instVarAt', 'key',
  'last', 'name', 'next', 'position', 'selector', 'size', 'species', 'superclass',
  'value', 'x', 'y', 'yourself',
]);
const enumeration = new Set(['collect', 'detect', 'do', 'inject', 'reject', 'select']);
const control = new Set([
  '&', '|', 'and:', 'ifFalse:', 'ifFalse:ifTrue:', 'ifTrue:', 'ifTrue:ifFalse:', 'not',
  'or:', 'whileFalse:', 'whileTrue:',
]);

export function methodProtocol(selector: string, side: Side): string {
  const keywordEnd = selector.indexOf(':');
  const name = keywordEnd === -1 ? selector : selector.slice(0, keywordEnd);

  if (side === 'class' && (construction.has(name) || /^(?:from|new)[A-Z]/.test(name))) {
    return 'Instance creation';
  }
  if (arithmetic.has(selector) || /^bit[A-Z]/.test(name) ||
      /^(?:add|divide|multiply|subtract)(?:Digit|Fraction|Integer|Magnitude|Number)/.test(name)) {
    return 'Arithmetic';
  }
  if (comparisons.has(selector) || /^(?:equal|greaterThan|lessThan)[A-Z]/.test(name)) {
    return 'Comparing';
  }
  if (name.startsWith('print') || name.startsWith('display') || name.startsWith('storeOn')) {
    return 'Output';
  }
  if (/^(?:is|has|can|respondsTo)[A-Z]/.test(name) || name === 'includes' || name === 'respondsTo') {
    return 'Testing';
  }
  if (control.has(selector)) {
    return 'Control flow';
  }
  if (/^as[A-Z]/.test(name)) {
    return 'Converting';
  }
  if (enumeration.has(name)) {
    return 'Enumerating';
  }
  if (access.has(name)) {
    return 'Accessing';
  }
  return 'Unclassified';
}
