Message>>printOn: stream
    stream writeString: 'a Message with selector: '.
    selector printOn: stream.
    stream writeString: ' and arguments: '.
    args printOn: stream.
    ^stream
