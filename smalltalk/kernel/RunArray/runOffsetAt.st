RunArray>>runOffsetAt: index run: targetRun
    | run remaining |
    run := 1.
    remaining := index.
    [ (run < targetRun) ] whileTrue: [
        remaining := remaining - (runs at: run).
        run := run + 1 ].
    ^remaining - 1
