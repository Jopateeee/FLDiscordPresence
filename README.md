# FL Discord Presence

Plugin VST3 que mostra no Discord (Rich Presence) o nome do projeto, o tempo
trabalhado, o BPM e outras estatísticas do FL Studio — lidas direto do `.flp`.

![Status](https://img.shields.io/badge/plataforma-Windows-blue)
![Licença](https://img.shields.io/badge/licença-MIT-green)

## Instalação

**Opção simples:** baixe o instalador `.exe` na [página de Releases](../../releases)
deste repositório e rode com permissão de administrador.

**Compilando você mesmo:** veja o [LEIA-ME.md](LEIA-ME.md).

## Funcionalidades

- Nome do projeto (com autor, se preenchido), BPM, tempo total, canais,
  patterns, plugins, notas, clips e faixas — lidos do `.flp`, mesmo dentro de um `.zip`.
- Status: Produzindo, Ouvindo o projeto, Mixando ou AFK.
- Modo privado, para esconder o nome do projeto.
- 5 idiomas: inglês (padrão), português, espanhol, russo e japonês.
- Busca automática do arquivo do projeto, com opção manual.

## Como funciona

O FL Studio não entrega essas informações a um plugin VST diretamente. O
plugin lê o título da janela do FL e o conteúdo do próprio `.flp` (formato não
documentado oficialmente; ver `src/Flp.h`).

## Licença

MIT — veja [LICENSE](LICENSE).
