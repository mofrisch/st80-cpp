Time>>= anotherTime
    ((anotherTime isKindOf: Time) not) ifTrue: [ ^false ].
    ^self asSeconds = anotherTime asSeconds
