Date class>>fromDays: dayCount
    | day year |
    day := dayCount truncated.
    year := 1901 + ((day // 146097) * 400).
    ^self newDay: (day \\ 146097) + 1 year: year
