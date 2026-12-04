Behavior>>compile: source
    (source isKindOf: String) ifTrue: [ ^self basicCompile: source ].
    ^self error: 'Quelltext muss ein String sein'
