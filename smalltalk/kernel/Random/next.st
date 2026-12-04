Random>>next
    "Use the Xerox generator's 16-bit state and keep its output strictly between zero and one."
    [ true ] whileTrue: [
        seed := (13849 + (27181 * seed)) bitAnd: 65535.
        (seed ~= 0) ifTrue: [ ^seed / 65536 ] ]
