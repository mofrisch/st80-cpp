Date class>>newDay: dayCount year: referenceYear
    | number ordinal yearNumber length |
    number := dayCount truncated.
    yearNumber := referenceYear + ((number // 146097) * 400).
    ordinal := number \\ 146097.
    (ordinal = 0) ifTrue: [ ^self lastDayOfYear: yearNumber - 1 ].
    [ true ] whileTrue: [
        length := self daysInYear: yearNumber.
        (ordinal <= length) ifTrue: [ ^self new day: ordinal year: yearNumber ].
        ordinal := ordinal - length.
        yearNumber := yearNumber + 1 ]
