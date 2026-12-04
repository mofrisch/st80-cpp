TerminalOutput>>printResultOf: line
    | count value text lineFeed |
    count := line size.
    (count = 0) ifTrue: [ ^line ].
    value := line evaluate.
    text := value printString.
    self writeString: text.
    lineFeed := 10.
    ^self nextPutByte: lineFeed
