Class>>subclass: name instanceVariableNames: names
    | klass |
    ((name isKindOf: Symbol) not) ifTrue: [ ^self error: 'Class name must be a Symbol' ].
    ((names isKindOf: String) not) ifTrue: [ ^self error: 'Instance variable names must be a String' ].
    (Smalltalk includesKey: name) ifTrue: [ ^self error: 'The global name is already in use' ].
    klass := self basicSubclass: name instanceVariableNames: names.
    Smalltalk at: name put: klass.
    ^klass
