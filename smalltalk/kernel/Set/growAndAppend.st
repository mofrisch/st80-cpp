Set>>growAndAppend: item
    | replacement index |
    "Transfer the packed slots unchanged, including Dictionary associations."
    replacement := self species new: self basicSize * 2 + 1.
    index := 1.
    [ index <= tally ] whileTrue: [
        replacement appendElement: (self basicAt: index).
        index := index + 1 ].
    self become: replacement.
    ^self appendElement: item
