SequenceableCollection>>indexOf: target
    | index limit candidate found |
    index := 1.
    limit := self size.
    [ (index <= limit) ] whileTrue: [
        candidate := self at: index.
        found := target = candidate.
        (found) ifTrue: [ ^index ].
        index := index + 1 ].
    ^0
