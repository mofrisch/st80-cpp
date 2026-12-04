Date class>>indexOfMonth: aName
    | name index candidate |
    name := aName asString.
    index := 1.
    [ true ] whileTrue: [
        (index > 12) ifTrue: [ ^self error: 'unrecognized month name' ].
        candidate := self nameOfMonth: index.
        (self monthName: candidate asString startsWith: name) ifTrue: [ ^index ].
        index := index + 1 ]
