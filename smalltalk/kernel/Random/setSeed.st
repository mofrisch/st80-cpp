Random>>setSeed: initialSeed
    seed := initialSeed bitAnd: 65535.
    ^self
