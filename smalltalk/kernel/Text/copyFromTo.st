Text>>copyFrom: first to: last
    | stop |
    stop := last min: self size.
    ^self class string: (string copyFrom: first to: stop) runs: (runs copyFrom: first to: stop)
