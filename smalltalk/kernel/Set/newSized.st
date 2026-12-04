Set class>>new: capacity
    ^(super new: (capacity max: 1)) setTally
