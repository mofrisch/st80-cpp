SmallInteger>>digitLength
    | value count |
    value := self negativeMagnitude.
    count := 1.
    [ true ] whileTrue: [
        (value > -256) ifTrue: [ ^count ].
        value := value quo: 256.
        count := count + 1 ]
