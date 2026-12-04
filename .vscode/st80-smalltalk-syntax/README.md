# ST80 Bootstrap Smalltalk

This VS Code extension highlights method headers such as `SmallInteger>>= anInteger` and reuses the GNU Smalltalk TextMate grammar for the method bodies. Semantic tokens identify parameters and temporaries at their declarations and operand positions. The workspace settings emphasize numeric tokens and assign Smalltalk source files a separate language ID, so the GNU Smalltalk language server skips them.

From this directory, package and install the extension with the VS Code CLI.

```sh
npx --yes @vscode/vsce package --allow-missing-repository --skip-license --out /tmp/st80-smalltalk-syntax.vsix
code --install-extension /tmp/st80-smalltalk-syntax.vsix
```
