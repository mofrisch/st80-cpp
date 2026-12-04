Link class>>nextLink: aLink
    | link |
    link := self new.
    link nextLink: aLink.
    ^link
