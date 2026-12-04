Time class>>fromSeconds: secondCount
    | time wholeSeconds hours secondsInHour |
    wholeSeconds := secondCount truncated.
    hours := wholeSeconds // 3600.
    secondsInHour := wholeSeconds \\ 3600.
    time := self new.
    ^time hours: hours minutes: secondsInHour // 60 seconds: secondsInHour \\ 60
