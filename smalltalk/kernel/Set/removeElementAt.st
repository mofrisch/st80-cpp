Set>>removeElementAt: index
    | removed |
    removed := self basicAt: index.
    self basicAt: index put: (self basicAt: tally).
    self basicAt: tally put: nil.
    tally := tally - 1.
    ^removed
