Form>>isAllWhite
    | index count word |
    index := 0.
    count := bits size.
    [index < count] whileTrue: [
        index := index + 1.
        word := bits at: index.
        (word ~= 0) ifTrue: [ ^false ] ].
    ^true
