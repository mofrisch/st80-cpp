Object>>doesNotUnderstand: aMessage
    | stream |
    stream := ByteWriteBuffer new.
    stream writeString: 'Message not understood: '.
    stream writeString: aMessage selector.
    ^self error: stream contents
