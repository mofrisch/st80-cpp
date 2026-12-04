import assert from 'node:assert/strict';
import test from 'node:test';
import { classCategory, methodProtocol } from '../src/scripts/class-browser-groups.ts';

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

test('groups common method selectors and keeps unknown selectors visible', () => {
  assert.equal(methodProtocol('+', 'instance'), 'Arithmetic');
  assert.equal(methodProtocol('at:put:', 'instance'), 'Accessing');
  assert.equal(methodProtocol('equalInteger:', 'instance'), 'Comparing');
  assert.equal(methodProtocol('printString', 'instance'), 'Output');
  assert.equal(methodProtocol('new:withAll:', 'class'), 'Instance creation');
  assert.equal(methodProtocol('new:withAll:', 'instance'), 'Unclassified');
  assert.equal(methodProtocol('answer', 'instance'), 'Unclassified');
});
