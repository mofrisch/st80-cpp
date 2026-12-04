Text>>printOn: stream
    stream writeString: 'Text for '.
    string printOn: stream.
    ^self
