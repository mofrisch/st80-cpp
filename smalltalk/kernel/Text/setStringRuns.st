Text>>setString: aString setRuns: aRunArray
    ((aString isKindOf: String) not) ifTrue: [ ^self error: 'Expected a String' ].
    ((aRunArray isKindOf: RunArray) not) ifTrue: [ ^self error: 'Expected a RunArray' ].
    (aString size ~= aRunArray size) ifTrue: [ ^self error: 'String and emphasis must have the same size' ].
    string := aString.
    runs := aRunArray.
    ^self
