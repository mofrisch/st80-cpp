Character>>asUppercase
    (self isLowercase) ifTrue: [ ^Character value: self asciiValue - 32 ].
    ^self
