RunArray class>>new: size withAll: value
    (size = 0) ifTrue: [ ^self new ].
    ^self runs: (Array with: size) values: (Array with: value)
