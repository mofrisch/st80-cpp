Character>>asLowercase
    (self isUppercase) ifTrue: [ ^Character value: self asciiValue + 32 ].
    ^self
