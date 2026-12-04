Date class>>leapYear: yearNumber
    ((yearNumber \\ 4) = 0) ifTrue: [ ^self leapInFourthYear: yearNumber ].
    ^0
