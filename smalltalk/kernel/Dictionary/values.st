Dictionary>>values
    | result index association |
    result := Array new: tally.
    index := 1.
    [ index <= tally ] whileTrue: [
        association := self basicAt: index.
        result at: index put: association value.
        index := index + 1 ].
    ^result
