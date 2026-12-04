ArrayedCollection>>select: predicate
    | buffer result index size |
    buffer := OrderedCollection new.
    self do: [ :element | (predicate value: element) ifTrue: [ buffer add: element ] ].
    size := buffer size.
    result := self species new: size.
    index := 1.
    [ index <= size ] whileTrue: [
        result at: index put: (buffer at: index).
        index := index + 1 ].
    ^result
