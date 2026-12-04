String>>= other
    | count index |
    (self == other) ifTrue: [ ^true ].
    ((other isMemberOf: self class) not) ifTrue: [ ^false ].
    count := self size.
    (count ~= other size) ifTrue: [ ^false ].
    index := 1.
    [ index <= count ] whileTrue: [
        ((self byteAt: index) ~= (other byteAt: index)) ifTrue: [ ^false ].
        index := index + 1 ].
    ^true
