Dictionary>>do: aBlock
    self associationsDo: [ :association | aBlock value: association value ].
    ^self
