BlockContext>>whileTrue: body
    [ true ] whileTrue: [
        (self value not) ifTrue: [ ^nil ].
        body value ]
