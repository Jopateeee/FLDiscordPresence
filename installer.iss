; Script do Inno Setup (gratuito: https://jrsoftware.org/isdl.php).
; Gera um instalador que copia o plugin para a pasta de VST3 (ou outra, se você escolher).
; Abra este arquivo no Inno Setup Compiler e clique em "Compile".

#define MyAppName "FL Discord Presence"
#define MyAppVersion "1.0"
#define MyAppPublisher "MeusPlugins"
; Pasta onde o compilar.bat deixa o plugin pronto:
#define PluginFolder "D:\Extras\DiscordPresence\build\DiscordPresence_artefacts\Release\VST3"

[Setup]
; Gerado uma vez (Inno Setup: Tools > Generate GUID). Não precisa mexer.
AppId={{7C1F6C8C-6B0E-4B9E-9C9F-5B6E5D4C3A2B}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={commoncf}\VST3\FL Discord Presence.vst3
; Mostra a tela de escolha de pasta (o padrão já vem preenchido e é o recomendado).
DisableDirPage=no
DisableProgramGroupPage=yes
UsedUserAreasWarning=no
OutputDir=saida
OutputBaseFilename=FLDRP
Compression=lzma
SolidCompression=yes
ArchitecturesInstallIn64BitMode=x64compatible
; A pasta Common Files exige administrador.
PrivilegesRequired=admin
WizardStyle=modern
; Tenta fechar sozinho quem estiver usando o plugin antigo (normalmente o FL Studio).
CloseApplications=force
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl"

[Files]
; Copia a pasta inteira do .vst3, mantendo a estrutura interna.
Source: "{#PluginFolder}\FL Discord Presence.vst3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Code]
// Verifica se o FL está aberto; se estiver, pede para fechar antes de prosseguir
// (o CloseApplications acima resolve a maioria dos casos, isto é uma segunda garantia).
function FLIsRunning(): Boolean;
begin
  Result := FindWindowByClassName ('TFruityLoopsMainForm') <> 0;
end;

function InitializeSetup(): Boolean;
begin
  if not DirExists ('{#PluginFolder}\FL Discord Presence.vst3') then
  begin
    MsgBox ('Não encontrei o plugin compilado em:' + #13#10 + '{#PluginFolder}\FL Discord Presence.vst3'
            + #13#10#13#10 + 'Rode o compilar.bat primeiro (nessa mesma pasta do projeto).',
            mbError, MB_OK);
    Result := False;
    exit;
  end;

  Result := True;
  while FLIsRunning() do
  begin
    if MsgBox ('Feche o FL Studio antes de continuar (ele está usando o plugin antigo).' + #13#10#13#10
               + 'Clique em OK depois de fechar, ou em Cancelar para sair do instalador.',
               mbInformation, MB_OKCANCEL) = IDCANCEL then
    begin
      Result := False;
      exit;
    end;
  end;
end;
