LookupKey>>= anotherKey
    (self species == anotherKey species) ifTrue: [ ^key = anotherKey key ].
    ^false
