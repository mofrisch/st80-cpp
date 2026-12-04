Time>>asSeconds
    | remainder |
    remainder := (minutes * 60) + seconds.
    (hours < 0) ifTrue: [ ^((hours + 1) * 3600) + (remainder - 3600) ].
    ^(hours * 3600) + remainder
