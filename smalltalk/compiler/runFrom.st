TerminalOutput>>runFrom: input
    | prompt buffer line |
    prompt := 'st80v0.1> '.
    [ true ] whileTrue: [
        self writeString: prompt.
        buffer := ByteWriteBuffer new.
        line := buffer readLineFrom: input.
        (line == nil) ifTrue: [ ^line ].
        self printResultOf: line ]
