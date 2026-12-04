Date class>>firstDayOfMonthIndex: month inYear: yearNumber
    | length result index |
    ((month between: 1 and: 12) not) ifTrue: [ ^self error: 'invalid month index' ].
    index := 1.
    result := 1.
    [ true ] whileTrue: [
        (index = month) ifTrue: [ ^result ].
        length := self daysInMonthIndex: index forYear: yearNumber.
        result := result + length.
        index := index + 1 ]
