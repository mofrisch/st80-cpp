Set>>appendElement: item
    (tally = self basicSize) ifTrue: [ ^self growAndAppend: item ].
    tally := tally + 1.
    ^self basicAt: tally put: item
