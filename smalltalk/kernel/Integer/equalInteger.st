Integer>>equalInteger: other
    ((self digitSign) ~= (other digitSign)) ifTrue: [ ^false ].
    ^(self digitCompare: other) = 0
