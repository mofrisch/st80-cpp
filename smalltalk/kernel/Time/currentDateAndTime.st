Time class>>dateAndTimeNow
    | instant date time |
    instant := self totalSeconds.
    date := Date fromDays: instant // 86400.
    time := self fromSeconds: instant \\ 86400.
    ^Array with: date with: time
