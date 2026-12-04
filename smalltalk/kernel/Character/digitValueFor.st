Character class>>digitValue: anInteger
    ((anInteger between: 0 and: 35) not) ifTrue: [ ^self error: 'digit value must be from 0 to 35' ].
    (anInteger < 10) ifTrue: [ ^self value: anInteger + 48 ].
    ^self value: anInteger + 55
