RunArray>>runLengthAt: index
    | run |
    run := self runIndexAt: index.
    ^(runs at: run) - (self runOffsetAt: index run: run)
