SequenceableCollection>>copyFrom: first to: last
    | result source destination limit length element |
    length := last - first + 1.
    (length < 0) ifTrue: [ ^self error: 'Invalid collection range' ].
    result := self species new: length.
    source := first.
    destination := 1.
    limit := last.
    [ (source <= limit) ] whileTrue: [
        element := self at: source.
        result at: destination put: element.
        source := source + 1.
        destination := destination + 1 ].
    ^result
