Integer>>newDigits: count withSign: sign
    (sign < 0) ifTrue: [ ^LargeNegativeInteger new: count ].
    ^LargePositiveInteger new: count
