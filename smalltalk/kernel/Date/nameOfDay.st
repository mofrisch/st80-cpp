Date class>>nameOfDay: index
    (index = 1) ifTrue: [ ^#Monday ].
    (index = 2) ifTrue: [ ^#Tuesday ].
    (index = 3) ifTrue: [ ^#Wednesday ].
    (index = 4) ifTrue: [ ^#Thursday ].
    (index = 5) ifTrue: [ ^#Friday ].
    (index = 6) ifTrue: [ ^#Saturday ].
    (index = 7) ifTrue: [ ^#Sunday ].
    ^self error: 'invalid weekday index'
