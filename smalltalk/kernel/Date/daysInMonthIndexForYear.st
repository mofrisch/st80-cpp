Date class>>daysInMonthIndex: month forYear: yearNumber
    (month = 2) ifTrue: [ ^28 + (self leapYear: yearNumber) ].
    (month < 8) ifTrue: [ ^30 + (month \\ 2) ].
    ^31 - (month \\ 2)
