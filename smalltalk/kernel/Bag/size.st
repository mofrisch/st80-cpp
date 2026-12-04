Bag>>size
    | index total association |
    index := 1.
    total := 0.
    [ index <= contents size ] whileTrue: [
        association := contents basicAt: index.
        total := total + association value.
        index := index + 1 ].
    ^total
