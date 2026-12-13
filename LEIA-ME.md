# FL Discord Presence (VST3, Windows)

## 1. Instalar o compilador (uma vez só)
Instale o **Visual Studio Community** (visualstudio.microsoft.com) e marque
**Desenvolvimento para desktop com C++**.

## 2. Criar o app no Discord (uma vez só)
1. Entre em discord.com/developers/applications e clique em **New Application**.
2. Dê o nome **FL Studio** (é o nome que aparece no seu perfil).
3. Copie o **Application ID**.
4. Opcional: em **Rich Presence > Art Assets**, envie uma imagem com o nome `fl`.

## 3. Compilar
1. Extraia o zip numa pasta curta, por exemplo `C:\dev\DiscordPresence`.
2. Dê dois cliques em `compilar.bat` (ele detecta o CMake do Visual Studio automaticamente via `vswhere.exe`). A primeira vez baixa o JUCE e demora alguns minutos.

## 4. Instalar no FL
1. Feche o FL. Copie **a pasta inteira** `FL Discord Presence.vst3` de
   `build\DiscordPresence_artefacts\Release\VST3` para
   `C:\Program Files\Common Files\VST3`.
2. No FL: **Options > Manage plugins > Find installed plugins**.
3. Coloque o **FL Discord Presence** num slot de efeito do Master (dica: salve no seu *Default Template* para carregar automaticamente nos próximos projetos).
4. Cole o Application ID, clique em **Salvar ID**.
5. No Discord, deixe ligado o compartilhamento de atividade nas configurações.

## Informações do projeto
- O plugin procura o `.flp`/`.zip` sozinho (nomes parecidos e título do projeto). Se errar,
  use **Escolher arquivo**; a pasta escolhida passa a entrar na busca.
- Marque na tela do plugin o que aparece no Discord.
- Canais, patterns, plugins, notas e clips atualizam quando você salva.

## Gerar um instalador .exe (opcional)
Para distribuir o plugin sem pedir que a pessoa copie a pasta manualmente:

1. Instale o **Inno Setup** (gratuito, já traz os 5 idiomas usados aqui): https://jrsoftware.org/isdl.php
2. O projeto precisa estar em `D:\Extras\DiscordPresence` (é o caminho já configurado no
   `installer.iss`; para usar outra pasta, abra o arquivo e troque a linha `PluginFolder`).
   Compile o plugin com `compilar.bat`, como de costume.
3. Abra `installer.iss` com o **Inno Setup Compiler** (clique direito > "Compile" também funciona).
4. O instalador sai em `saida\FLDRP.exe`.
5. Quem rodar esse `.exe` escolhe o idioma (inglês, português, espanhol, russo ou japonês), pode trocar
   a pasta de destino (o padrão já vem certo) e precisa de permissão de administrador. Se o FL Studio
   estiver aberto usando uma versão antiga do plugin, o instalador pede para fechá-lo.
6. Depois de instalado, o plugin já aparece pronto para o **Find installed plugins** do FL.

Para reaproveitar depois de uma atualização do plugin, só repita os passos 2 a 4; o `.iss` não muda.

## Idiomas e status
- O idioma começa em inglês; troque no canto superior direito.
- **Browser:** exibe em tempo real o nome e a extensão do sample ou preset selecionado/ouvido no Browser do FL (mesmo que as extensões estejam ocultas no Windows ou no FL).
- **Exportando:** mostra o progresso da renderização ao vivo (porcentagem da barra de tarefas ou compassos atual/total).
- **Mixando:** ativa quando o mouse está sobre o Mixer.
- **AFK:** ativa após 2 minutos sem mexer no FL e sem áudio tocando.
## Se não funcionar
- Nome não aparece: me mande o texto exato da barra de título do FL.
- Deixe o plugin **sem** a opção de rodar "bridged", senão ele não enxerga a janela do FL.
- Erro ao compilar: me mande as mensagens.
