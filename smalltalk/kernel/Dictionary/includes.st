Dictionary>>includes: value
    | index association |
    index := 1.
    [ index <= tally ] whileTrue: [
        association := self basicAt: index.
        (association value = value) ifTrue: [ ^true ].
        index := index + 1 ].
    ^false
