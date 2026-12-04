Date>>monthIndex
    | index first |
    index := 12.
    [ true ] whileTrue: [
        first := Date firstDayOfMonthIndex: index inYear: year.
        (first <= day) ifTrue: [ ^index ].
        index := index - 1 ]
