Semaphore>>initSignals: initialSignals
    "Set the buffered signals independently of the waiting-process list."
    excessSignals := initialSignals.
    ^self
