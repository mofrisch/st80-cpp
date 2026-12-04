SmallInteger>>highBit
    | value index |
    (self < 0) ifTrue: [ ^self error: 'highBit requires a nonnegative integer' ].
    index := 0.
    value := self.
    [ true ] whileTrue: [
        (value = 0) ifTrue: [ ^index ].
        index := index + 1.
        value := value bitShift: -1 ]
