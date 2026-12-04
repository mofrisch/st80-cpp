Dictionary>>keysAndValuesDo: aBlock
    self associationsDo: [ :association | aBlock value: association key value: association value ].
    ^self
