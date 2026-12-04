Object>>doesNotUnderstand: aMessage
    | stream |
    stream := ByteWriteBuffer new.
    stream writeString: 'Nachricht nicht verstanden: '.
    stream writeString: aMessage selector.
    ^self error: stream contents
