Number>>sign
    (self < 0) ifTrue: [ ^-1 ].
    (self = 0) ifTrue: [ ^0 ].
    ^1
