Date class>>dayOfWeek: aName
    | name index candidate |
    name := aName asString.
    index := 1.
    [ true ] whileTrue: [
        (index > 7) ifTrue: [ ^self error: 'unrecognized weekday name' ].
        candidate := (self nameOfDay: index) asString.
        (self weekdayName: candidate matches: name) ifTrue: [ ^index \\ 7 ].
        index := index + 1 ]
