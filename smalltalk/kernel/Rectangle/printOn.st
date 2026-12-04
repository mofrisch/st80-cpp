Rectangle>>printOn: stream
    origin printOn: stream.
    stream writeString: ' corner: '.
    corner printOn: stream.
    ^self
