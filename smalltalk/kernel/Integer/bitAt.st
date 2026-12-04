Integer>>bitAt: index
    (index < 1) ifTrue: [ ^self error: 'bit index must be positive' ].
    ^(self bitShift: 1 - index) bitAnd: 1
