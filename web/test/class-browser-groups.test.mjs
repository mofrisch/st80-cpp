import assert from 'node:assert/strict';
import test from 'node:test';
import { classCategory, classTree, methodProtocol } from '../src/scripts/class-browser-groups.ts';

test('uses the nearest classified superclass for classes from the live catalog', () => {
  const classes = new Map([
    ['Object', { name: 'Object', superclass: null }],
    ['Magnitude', { name: 'Magnitude', superclass: 'Object' }],
    ['Number', { name: 'Number', superclass: 'Magnitude' }],
    ['RuntimeNumber', { name: 'RuntimeNumber', superclass: 'Number' }],
    ['Character', { name: 'Character', superclass: 'Magnitude' }],
    ['RuntimeClass', { name: 'RuntimeClass', superclass: 'Object' }],
  ]);
  assert.equal(classCategory(classes.get('Object'), classes), 'Kernel');
  assert.equal(classCategory(classes.get('RuntimeNumber'), classes), 'Numbers');
  assert.equal(classCategory(classes.get('Character'), classes), 'Text');
  assert.equal(classCategory(classes.get('RuntimeClass'), classes), 'Other');
  assert.equal(classCategory({ name: 'Orphan', superclass: 'Missing' }, classes), 'Other');
});

test('orders visible subclasses beneath their superclass with one level per link', () => {
  const entries = [
    { name: 'SmallInteger', superclass: 'Integer' },
    { name: 'Integer', superclass: 'Number' },
    { name: 'Object', superclass: null },
    { name: 'Number', superclass: 'Object' },
    { name: 'Float', superclass: 'Number' },
    { name: 'Behavior', superclass: 'Object' },
    { name: 'Independent', superclass: null },
  ];
  assert.deepEqual(classTree(entries), [
    { name: 'Independent', depth: 0 },
    { name: 'Object', depth: 0 },
    { name: 'Behavior', depth: 1 },
    { name: 'Number', depth: 1 },
    { name: 'Float', depth: 2 },
    { name: 'Integer', depth: 2 },
    { name: 'SmallInteger', depth: 3 },
  ]);
});

test('starts a branch at depth zero when its superclass is filtered out', () => {
  const entries = [
    { name: 'Object', superclass: null },
    { name: 'SmallInteger', superclass: 'Integer' },
    { name: 'RuntimeInteger', superclass: 'SmallInteger' },
  ];
  assert.deepEqual(classTree(entries), [
    { name: 'Object', depth: 0 },
    { name: 'SmallInteger', depth: 0 },
    { name: 'RuntimeInteger', depth: 1 },
  ]);
});

test('groups common method selectors and keeps unknown selectors visible', () => {
  assert.equal(methodProtocol('+', 'instance'), 'Arithmetic');
  assert.equal(methodProtocol('at:put:', 'instance'), 'Accessing');
  assert.equal(methodProtocol('equalInteger:', 'instance'), 'Comparing');
  assert.equal(methodProtocol('printString', 'instance'), 'Output');
  assert.equal(methodProtocol('new:withAll:', 'class'), 'Instance creation');
  assert.equal(methodProtocol('new:withAll:', 'instance'), 'Unclassified');
  assert.equal(methodProtocol('answer', 'instance'), 'Unclassified');
});
