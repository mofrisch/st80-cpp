OrderedCollection>>removeIndex: index
    | slot removed next |
    slot := self checkIndex: index.
    removed := self basicAt: slot.
    [ slot < lastIndex ] whileTrue: [
        next := self basicAt: slot + 1.
        self basicAt: slot put: next.
        slot := slot + 1 ].
    self basicAt: lastIndex put: nil.
    lastIndex := lastIndex - 1.
    ^removed
