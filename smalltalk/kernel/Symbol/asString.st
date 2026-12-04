Symbol>>asString
    | buffer |
    buffer := ByteWriteBuffer new.
    buffer writeString: self.
    ^buffer contents
