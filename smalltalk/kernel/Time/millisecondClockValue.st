Time class>>millisecondClockValue
    | bytes |
    bytes := ByteArray new: 4.
    self millisecondClockInto: bytes.
    ^self decodeClockBytes: bytes
