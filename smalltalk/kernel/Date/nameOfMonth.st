Date class>>nameOfMonth: index
    (index = 1) ifTrue: [ ^#January ].
    (index = 2) ifTrue: [ ^#February ].
    (index = 3) ifTrue: [ ^#March ].
    (index = 4) ifTrue: [ ^#April ].
    (index = 5) ifTrue: [ ^#May ].
    (index = 6) ifTrue: [ ^#June ].
    (index = 7) ifTrue: [ ^#July ].
    (index = 8) ifTrue: [ ^#August ].
    (index = 9) ifTrue: [ ^#September ].
    (index = 10) ifTrue: [ ^#October ].
    (index = 11) ifTrue: [ ^#November ].
    (index = 12) ifTrue: [ ^#December ].
    ^self error: 'invalid month index'
