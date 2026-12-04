SequenceableCollection>>includes: target
    | index |
    index := self indexOf: target.
    ^index > 0
