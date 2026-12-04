Class>>subclass: name instanceVariableNames: names
    | klass |
    ((name isKindOf: Symbol) not) ifTrue: [ ^self error: 'Klassenname muss ein Symbol sein' ].
    ((names isKindOf: String) not) ifTrue: [ ^self error: 'Instanzvariablennamen müssen ein String sein' ].
    (Smalltalk includesKey: name) ifTrue: [ ^self error: 'Globaler Name bereits vergeben' ].
    klass := self basicSubclass: name instanceVariableNames: names.
    Smalltalk at: name put: klass.
    ^klass
