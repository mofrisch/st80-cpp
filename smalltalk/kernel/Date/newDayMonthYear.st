Date class>>newDay: monthDay month: monthName year: yearNumber
    | index ordinal |
    (yearNumber between: 0 and: 99) ifTrue: [ ^self newDay: monthDay month: monthName year: yearNumber + 1900 ].
    index := self indexOfMonth: monthName.
    ((monthDay between: 1 and: (self daysInMonthIndex: index forYear: yearNumber)) not)
        ifTrue: [ ^self error: 'invalid day of month' ].
    ordinal := (self firstDayOfMonthIndex: index inYear: yearNumber) + monthDay - 1.
    ^self new day: ordinal year: yearNumber
