Date class>>leapInFourthYear: yearNumber
    ((yearNumber \\ 400) = 0) ifTrue: [ ^1 ].
    ((yearNumber \\ 100) = 0) ifTrue: [ ^0 ].
    ^1
