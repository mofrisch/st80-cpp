Integer>>copyto: destination
    | index length |
    index := 1.
    length := self digitLength min: destination digitLength.
    [ true ] whileTrue: [
        (index > length) ifTrue: [ ^destination ].
        destination digitAt: index put: (self digitAt: index).
        index := index + 1 ]
