Time class>>totalSeconds
    | bytes instant |
    bytes := ByteArray new: 4.
    self secondClockInto: bytes.
    instant := self decodeClockBytes: bytes.
    ^instant + (self localClockOffsetAt: instant)
