Object>>printOn: stream
    | label vowels initial vowel article |
    label := self class name.
    vowels := 'AEIOUaeiou'.
    initial := label at: 1.
    vowel := vowels includes: initial.
    (vowel) ifTrue: [ ^self printName: label article: 'an ' on: stream ].
    article := 'a '.
    ^self printName: label article: article on: stream
