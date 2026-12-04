BlockContext>>whileFalse: body
    [ true ] whileTrue: [
        (self value) ifTrue: [ ^nil ].
        body value ]
