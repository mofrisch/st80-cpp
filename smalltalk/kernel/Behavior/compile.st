Behavior>>compile: source
    (source isKindOf: String) ifTrue: [ ^self basicCompile: source ].
    ^self error: 'Source code must be a String'
