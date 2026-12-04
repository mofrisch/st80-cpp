Object>>printName: label article: article on: stream
    stream writeString: article.
    stream writeString: label.
    ^self
