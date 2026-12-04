Dictionary>>keys
    | keys index association |
    keys := Set new: tally.
    index := 1.
    [ index <= tally ] whileTrue: [
        association := self basicAt: index.
        keys add: association key.
        index := index + 1 ].
    ^keys
