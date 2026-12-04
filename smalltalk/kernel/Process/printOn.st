Process>>printOn: stream
    super printOn: stream.
    stream writeString: ' in '.
    stream writeString: suspendedContext printString.
    ^self
