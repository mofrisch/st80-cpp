Set>>findIndex: target
    | index item |
    index := 1.
    [ index <= tally ] whileTrue: [
        item := self basicAt: index.
        (self element: item matches: target) ifTrue: [ ^index ].
        index := index + 1 ].
    ^0
