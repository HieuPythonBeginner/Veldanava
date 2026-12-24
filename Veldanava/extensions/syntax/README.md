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
- Keywords: `Genesis`, `Sanction`, `Incorporate`, `Primordial_Regalia`, `Beginning_Eden`, `invoke`, `genus`, `composaggregate`
- Control flow: `verdict`, `otherwise`, `nextlaw`, `endure`, `traverse`, `deliverance`, `absolute_severance`, `cycle_shift`, `belong`
- Types: `origin_integer32`, `origin_integer64`, `origin_unsigned32`, `origin_unsigned64`, `astral_float32`, `astral_float64`, `judgment`, `inscription`, `rune`, `nihility`
- Comments: `//`
- Strings: single/double quotes + f-strings
- Numbers: integers and floats