# Veldanava VIM Syntax

Syntax highlighting for Veldanava language in VIM/Neovim.

## Installation

### Manual
```bash
# Linux/macOS
mkdir -p ~/.vim/syntax ~/.vim/ftdetect
cp syntax/veldanava.vim ~/.vim/syntax/
cp ftdetect/veldanava.vim ~/.vim/ftdetect/
```

### Pathogen/Vundle
Add to your plugin manager config.

### Lazy.nvim (Neovim)
```lua
{
  dir = "/path/to/Veldanava/syntax",
  lazy = true,
  ft = "veldanava"
}
```

## Features
- Keywords: `genesis`, `Sanction`, `Incorporate`, `Primordial_Regalia`
- Control flow: `if`, `else`, `elif`, `while`, `for`, `break`, `continue`, `return`
- Types: `i32`, `i64`, `u32`, `u64`, `f32`, `f64`, `bool`, `string`, `char`, `void`
- Comments: `//`
- Strings: single/double quotes + f-strings
- Numbers: integers and floats